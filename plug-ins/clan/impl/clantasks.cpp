#include <set>
#include "clantasks.h"
#include "clanrecords.h"
#include "dlscheduler.h"
#include "descriptor.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "dreamland.h"
#include "logstream.h"
#include "date.h"
#include "object.h"
#include "merc.h"
#include "clanreference.h"
#include "clantypes.h"
#include "l10n.h"

CLAN(artificer);

/** How often online clan members get their tenure banked and ranks checked. */
static const int TENURE_PERIOD = 5 * 60;

void ClanTenureTask::run( )
{
    for (Descriptor *d = descriptor_list; d; d = d->next) {
        if (d->connected != CON_PLAYING || !d->character)
            continue;

        PCharacter *pc = d->character->getPC( );
        if (!pc)
            continue;

        clan_bank_tenure( pc );
        clan_promote_tenure( pc );
    }
}

int ClanTenureTask::getPriority( ) const
{
    return SCDP_AUTO + 20;
}

void ClanTenureTask::after( )
{
    DLScheduler::getThis( )->putTaskInSecond( TENURE_PERIOD, Pointer( this ) );
}

void ClanDecayTask::run( )
{
    time_t now = dreamland->getCurrentTime( );
    int count = 0;

    for (auto &p: PCharacterManager::getPCM( ))
        if (clan_decay( p.second, now )) {
            PCharacterManager::saveMemory( p.second );
            count++;
        }

    if (count > 0)
        LogStream::sendNotice( ) << "Clan decay: " << count << " long-offline players lost tenure ranks." << endl;
}

int ClanDecayTask::getPriority( ) const
{
    // After PlayerLoadTask (SCDP_BOOT + 10) has filled the player list at boot.
    return SCDP_AUTO + 21;
}

void ClanDecayTask::after( )
{
    DLScheduler::getThis( )->putTaskInSecond( Date::SECOND_IN_DAY, Pointer( this ) );
}

/** What a minute without the relic takes off a crafted item's timer: an hour. */
static const int RELIC_DECAY_TICKS = 60;
/** How often a member hears that crafted things wear thin: every ten runs (minutes). */
static const int RELIC_NOTICE_RUNS = 10;
/** An item that drops under this gets its own last warning: ten minutes left at this rate. */
static const int RELIC_WARN_TICKS = 10 * RELIC_DECAY_TICKS;

/** Inside a corpse: a dead member's gear waits for its owner, as limited items do. */
static bool relic_in_corpse( Object *obj )
{
    for (Object *c = obj->in_obj; c; c = c->in_obj)
        if (c->item_type == ITEM_CORPSE_PC || c->item_type == ITEM_CORPSE_NPC)
            return true;

    return false;
}

void ArtificerRelicDecayTask::run( )
{
    static int runs = 0;

    ClanData *data = clan_artificer->getData( );
    if (!data || data->hasItem( )) {
        runs = 0;
        return;
    }

    bool notice = (++runs % RELIC_NOTICE_RUNS) == 0;
    std::set<Character *> told;

    for (Object *obj = object_list; obj; obj = obj->next) {
        // At 1 the next object update crumbles it the usual way.
        if (obj->timer <= 1)
            continue;

        if (obj->getProperty( "craft_made" ).empty( ))
            continue;

        Character *ch = obj->getCarrier( );

        // Nobody holds it: on the floor, or in a container there, it thins out
        // like a limited item, whoever made it.
        if (!ch) {
            if (!obj->getRoom( ) || relic_in_corpse( obj ))
                continue;

            obj->timer = max( 1, obj->timer - RELIC_DECAY_TICKS );

            if (notice && obj->in_room)
                obj->in_room->echo( POS_RESTING, _("Лежа на земле, %1$O1 неумолимо истонча%1$nется|ются."), obj );
            continue;
        }

        if (ch->is_npc( ) || ch->is_immortal( ) || ch->getClan( ) != clan_artificer)
            continue;

        int was = obj->timer;
        obj->timer = max( 1, obj->timer - RELIC_DECAY_TICKS );

        if (was > RELIC_WARN_TICKS && obj->timer <= RELIC_WARN_TICKS) {
            ch->pecho( _("{R%1$^O1 истонча%1$nется|ются так, что вот-вот рассып%1$nлется|лются в прах.{x"), obj );
            told.insert( ch );
        }
        else if (notice && told.insert( ch ).second)
            ch->pecho( _("{rВещи работы мастеров в твоих руках истончаются: святыни Артели нет на алтаре.{x") );
    }
}

int ArtificerRelicDecayTask::getPriority( ) const
{
    return SCDP_ROUND + 91;
}

void ArtificerRelicDecayTask::after( )
{
    DLScheduler::getThis( )->putTaskInSecond( Date::SECOND_IN_MINUTE, Pointer( this ) );
}

void ClanLoginListener::run( int oldState, int newState, Descriptor *d )
{
    if (newState != CON_PLAYING || !d->character)
        return;

    if (PCharacter *pc = d->character->getPC( ))
        clan_login( pc );
}
