/* $Id$
 *
 * ruffina, 2004
 */
#include <sstream>

#include "logstream.h"

#include "pcharacter.h"
#include "object.h"
#include "room.h"
#include "clanreference.h"

#include "fread_utils.h"
#include "dreamland.h"
#include "act.h"
#include "save.h"
#include "loadsave.h"
#include "merc.h"

#include "vnum.h"
#include "def.h"
#include "l10n.h"
#include "fenia_utils.h"

CLAN(flowers);

// Single rule for whether a limited item instance is included in its proto count:
// unstamped items and items that were still alive at boot are counted, items that
// expired before boot are not. Boot counting, drop-file loading, ground decay and
// expiry purge must all agree on it, or the count leaks and resets stop.
bool limit_is_counted( time_t ts )
{
    return ts <= 0 || ts > dreamland->getBootTime( );
}

// Decide whether to update item count for this item prototype.
void limit_count_on_boot( OBJ_INDEX_DATA *pObjIndex, time_t ts, const DLString &playerName )
{
    int vnum = pObjIndex->vnum;

    // Sanity check.
    if (pObjIndex->limit < 0)
        return;

    // Limited item but not marked - show warning.
    if (ts <= 0) {
        LogStream::sendWarning( ) << "No timestamp on limited item " << vnum << " for player profile " << playerName << endl;
        pObjIndex->count++;
        return;
    }

    // Still has time to live.
    if (limit_is_counted( ts )) {
        LogStream::sendNotice( ) << "Limited item " << vnum 
            << " still has " << (ts - dreamland->getBootTime( )) / Date::SECOND_IN_DAY 
            << " days in player profile " << playerName << endl;
        pObjIndex->count++;
        return;
    }

    // Item expired: do not increase obj count, new instances will be created.
    LogStream::sendNotice( ) << "Limited item " << vnum << " expired in player profile " << playerName << endl;
    return;
}

// Return true if item is in its original reset place. Old items without reset_room etc fields
// are going to be destroyed, but only once.
static bool item_is_home(Object *obj)
{
    // Parked out of play (a dungeon run box, a parked pet's gear): the
    // 'limitHold' property on the item or any container holding it pauses
    // ground decay. Real expiry (limit_purge) still applies.
    for (Object *o = obj; o; o = o->in_obj)
        if (!o->getProperty("limitHold").empty())
            return true;

    // Don't touch items no one can touch, e.g. roaming portal.
    if (!IS_SET(obj->wear_flags, ITEM_TAKE))
        return true;

    // Don't decay auction items.
    if (obj == auction->item)
    return true;

    if (obj->in_room) {
        if (obj->reset_room == obj->in_room->vnum)
            return true;

        return false;
    }

    if (obj->in_obj) {
        if (obj->reset_obj == obj->in_obj->getID())
            return true;

        // Deal with the timer once the corpse is decayed or item removed.
        if (obj->in_obj->item_type == ITEM_CORPSE_PC 
                || obj->in_obj->item_type == ITEM_CORPSE_NPC)
            return true;

        return false;
    }

    if (obj->carried_by && obj->carried_by->is_npc())
        return obj->reset_mob == obj->carried_by->getID();


    return false;
}

// Set up timestamp when a limited items gets into PC hands for the first time.
void limit_timestamp( Object *obj, Character *ch )
{
    if (obj->pIndexData->limit < 0)
        return;

    if (obj->timestamp > 0) 
        return;
    
    if (ch && ch->is_npc() && !IS_CHARMED(ch))
        return;

    // Two weeks from now.
    obj->timestamp = dreamland->getCurrentTime( ) + 2 * Date::SECOND_IN_WEEK; 
    LogStream::sendNotice( ) << "Limited item " << obj->pIndexData->vnum << " (" << obj->getID( ) << ") "
                             << "timestamped " << obj->timestamp << endl;
}

// Speed up decay unless carried by PC in a non-safe room. 
void limit_ground_decay(Object *obj)
{
    if (obj->pIndexData->limit < 0)
        return;

    // Don't touch items in their reset places or inside corpses.
    if (item_is_home(obj))
        return;

    // Check limited items  without a timer.
    // Example: spec_fido mob destroys a coprse, limited item falls on the ground.
    // Example: object becomes a limit after OLC changes.
    if (obj->timestamp <= 0) {
        limit_timestamp(obj, 0);
        save_items_at_holder(obj);
        return;
    }

    Character *ch = obj->carried_by;
    // Decay must not push a counted item past boot time, or limit_purge
    // extracts it as uncounted and the proto count never drops.
    bool fCounted = limit_is_counted( obj->timestamp );

    // Speed up decay on the ground: every minute removes 1 day from timer.
    if (obj->in_room) {
        obj->in_room->echo(POS_RESTING, _("Лежа на земле, %1$O1 неумолимо истонча%1$nется|ются."), obj);
        obj->timestamp -= Date::SECOND_IN_DAY;
    }

    // Should not happen
    else if (obj->in_obj || !ch) {
        obj->timestamp -= Date::SECOND_IN_DAY;
    }

    // Speed up decay for NPCs or in rooms that are always safe. A room made safe
    // for a while by an affect (the shelter spell) does not count.
    else if (ch->is_npc() || IS_SET(ch->in_room->pIndexData->room_flags, ROOM_SAFE)) {
        obj->timestamp -= Date::SECOND_IN_DAY;
        ch->pecho(_("%^O1 в твоих руках неумолимо истонча%1$nется|ются."), obj);
        ch->pecho(_("Лимитные вещи созданы для войны, и в {hh86безопасной комнате{x им находиться нельзя."));
        ch->recho(_("%^O1 в руках %C2 неумолимо истонча%1$nется|ются."), obj, ch);
    }

    // Speed up decay for flowers: they can hold limited item for several hours only.
    else if (ch->getClan() == clan_flowers) {
        obj->timestamp -= Date::SECOND_IN_HOUR;
    }

    // Legit user.
    else {
        return;
    }

    if (fCounted && obj->timestamp <= dreamland->getBootTime( ))
        obj->timestamp = dreamland->getBootTime( ) + 1;

    save_items_at_holder(obj);
}

// Periodically destroy expired limited items.
bool limit_purge( Object *obj )
{
    // Not a limited item.
    if (obj->pIndexData->limit < 0)
        return false;

    // Limited item but not marked (yet).
    if (obj->timestamp <= 0) 
        return false;

    // Still has time to live.
    if (obj->timestamp > dreamland->getCurrentTime( ))
        return false;

    // Don't destory item while on auction.
    if (obj == auction->item)
        return false;

    // The holder learns what they lost even if they cannot see the item
    // (blind, dark room, invisible object); everyone else gets the usual
    // visibility-checked line.
    Character *holder = obj->getCarrier( );
    if (holder)
        holder->pecho( _("%1$#^O1 рассыпа%1$#nется|ются трухой!"), obj );

    if (obj->getRoom( ))
        for (Character *rch = obj->getRoom( )->people; rch; rch = rch->next_in_room)
            if (rch != holder && rch->position >= POS_RESTING)
                rch->pecho( _("%1$^O1 рассыпа%1$nется|ются трухой!"), obj );

    DLString where;
    if (obj->carried_by)
        where = obj->carried_by->getID();
    else if (obj->in_room)
        where =  "room #" + DLString(obj->in_room->vnum);
    else
        where = "none";

    // If this item was already expired during boot time, its count was not increased.
    bool fCount = limit_is_counted( obj->timestamp );

    // Socketed gems outlive their setting, same as in obj_update: Fenia hands
    // them to wherever the item was (global/onObjDecay/stones).
    if (!obj->getProperty("stones").empty())
        gprog("onObjDecay", "O", obj);

    LogStream::sendNotice( ) << "Limited item " << obj->pIndexData->vnum 
        << " (" << obj->getID( ) << ") extracted for " << where 
        << ", " << (fCount ? "count":"nocount") << endl;
    extract_obj_1( obj, fCount );

    // After the extract: the grant saves the pfile, the item must be gone by then.
    if (holder) {
        achievement( holder, "dust_to_dust" );
        if (!holder->is_npc( ) && holder->getClan( ) == clan_flowers)
            achievement( holder, "not_for_flowers" );
    }
    return true;
}


void limit_purge( )
{
    Object *obj, *obj_next;

    for (obj = object_list; obj != 0; obj = obj_next) {
        obj_next = obj->next;
        limit_ground_decay(obj);
        limit_purge(obj);
    }
}

