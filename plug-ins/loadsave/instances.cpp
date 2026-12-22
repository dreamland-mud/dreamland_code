#include <algorithm>
#include <map>

#include "instances.h"
#include "character.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "room.h"
#include "area.h"

#include "loadsave.h"
#include "vnum.h"
#include "autoflags.h"
#include "merc.h"
#include "def.h"

Area * instance_find(int id)
{
    if (id <= 0)
        return 0;

    for (auto &area: areaInstances)
        if (area->id == id)
            return instance_live(area) ? area : 0;

    return 0;
}

bool instance_live(Area *area)
{
    return area && area->id != 0
        && !area->info.get("closing", false).asBool();
}

Area * instance_find_listed(int id)
{
    if (id <= 0)
        return 0;

    for (auto &area: areaInstances)
        if (area->id == id)
            return area;

    return 0;
}

const Json::Value & instance_option_value(Area *area, const char *key)
{
    static const Json::Value none;

    const Json::Value &info = area->info;
    if (!info.isObject( ))
        return none;

    const Json::Value &options = info["options"];
    if (!options.isObject( ))
        return none;

    return options[key];
}

DLString instance_option_string(Area *area, const char *key)
{
    const Json::Value &value = instance_option_value(area, key);
    return value.isString( ) ? DLString(value.asString( )) : DLString::emptyString;
}

bool instance_json_on(const Json::Value &value)
{
    if (value.isBool( ))
        return value.asBool( );
    if (value.isInt( ))
        return value.asInt( ) != 0;
    return false;
}

bool instance_option_on(Area *area, const char *key)
{
    return instance_json_on(instance_option_value(area, key));
}

int instance_option_int(Area *area, const char *key)
{
    const Json::Value &value = instance_option_value(area, key);
    return value.isInt( ) ? value.asInt( ) : 0;
}

Room * instance_stand_room(const Character *ch, Room *room)
{
    if (DIGGED(ch) && ch->was_in_room)
        return ch->was_in_room;

    return room;
}

bool instance_seals(const Character *ch, const Character *actor, Room *from, Room *to)
{
    if (ch->is_npc( ) || ch->is_immortal( ) || (actor && actor->is_immortal( )))
        return false;

    from = instance_stand_room(ch, from);

    if (!from || !to || !from->isInstanced( ) || to->area == from->area)
        return false;

    Area *copy = from->area;
    if (!instance_live(copy) || !instance_option_on(copy, "seal"))
        return false;

    return !copy->info.get("unsealed", false).asBool( );
}

void instance_list(std::vector<Area *> &copies)
{
    for (auto &area: areaInstances)
        if (instance_live(area))
            copies.push_back(area);
}

// Reads go through a const reference: operator[] on a mutable Json::Value adds the key.
DLString instance_owner_name(Area *area)
{
    const Json::Value &info = area->info;
    return info["owner"].get("name", "").asString();
}

Area * instance_owned_by(const DLString &name)
{
    for (auto &area: areaInstances)
        if (instance_live(area) && name == instance_owner_name(area))
            return area;

    return 0;
}

bool instance_is_guest(Area *area, const DLString &name)
{
    const Json::Value &info = area->info;

    if (name == instance_owner_name(area))
        return !info.get("ownerOut", false).asBool();

    const Json::Value &guests = info["guests"];
    if (guests.isArray())
        for (Json::Value::ArrayIndex i = 0; i < guests.size(); i++)
            if (name == guests[i].asString())
                return true;

    return false;
}

bool instance_add_guest(Area *area, const DLString &name)
{
    if (!instance_live(area))
        return false;

    if (name == instance_owner_name(area)) {
        area->info.removeMember("ownerOut");
        return true;
    }

    if (instance_is_guest(area, name))
        return true;

    Json::Value &guests = area->info["guests"];
    if (!guests.isArray( ))
        guests = Json::Value(Json::arrayValue);

    guests.append(name);
    return true;
}

bool instance_remove_guest(Area *area, const DLString &name)
{
    if (!instance_live(area))
        return false;

    if (name == instance_owner_name(area)) {
        area->info["ownerOut"] = true;
        return true;
    }

    Json::Value &guests = area->info["guests"];
    if (!guests.isArray( ))
        return true;

    Json::Value kept(Json::arrayValue);
    for (Json::Value::ArrayIndex i = 0; i < guests.size( ); i++)
        if (!guests[i].isString( ) || name != guests[i].asString( ))
            kept.append(guests[i]);

    guests = kept;
    return true;
}

// The copy each player left by char_from_room, until char_to_room or the next
// pulse. Moves come in from/to pairs within one call, so this holds a few
// entries at most. A plugin reload drops it: at worst one onInstanceLeave.
struct InstanceFrom {
    long long charId;
    Area *copy;
};
static std::map<Character *, InstanceFrom> instanceFrom;
static std::vector<InstanceLeave> instanceLeaves;

void instance_note_from(Character *ch)
{
    if (ch->is_npc( ) || !ch->in_room || !ch->in_room->isInstanced( ))
        return;

    InstanceFrom &from = instanceFrom[ch];
    from.charId = ch->getID( );
    from.copy = ch->in_room->area;
}

void instance_note_to(Character *ch)
{
    if (instanceFrom.empty( ) || ch->is_npc( ))
        return;

    std::map<Character *, InstanceFrom>::iterator f = instanceFrom.find(ch);
    if (f == instanceFrom.end( ))
        return;

    InstanceFrom from = f->second;
    instanceFrom.erase(f);

    // The same Character object reused for another one in the same pulse.
    if (from.charId != ch->getID( ))
        return;

    if (ch->in_room && ch->in_room->area == from.copy)
        return;

    // A close request marks the copy "closing" and lifts the seal at once:
    // from then on whoever comes out was put out by the close.
    const Json::Value &info = from.copy->info;
    InstanceLeave leave;
    leave.ch = ch;
    leave.charId = from.charId;
    leave.copy = from.copy;
    leave.why = info.get("closing", false).asBool( ) ? DLString(info.get("closeReason", "imm").asString( )) : DLString("move");
    instanceLeaves.push_back(leave);
}

void instance_take_leaves(std::vector<InstanceLeave> &leaves)
{
    instanceFrom.clear( );
    leaves.swap(instanceLeaves);
    instanceLeaves.clear( );
}

Room * instance_exit_room(Area *area)
{
    Room *room = get_room_instance(area->info.get("exit", 0).asInt());

    if (!room)
        room = get_room_instance(ROOM_VNUM_TEMPLE);

    return room;
}

bool instance_admits(const Character *ch, Room *room)
{
    Room *here = ch->in_room;

    // What a copy's resets made stays in the copy. A charmed mob follows its
    // master like any pet; a mob a script made has reset_room 0 and may leave.
    if (!room->isInstanced( ))
        return !(here && here->isInstanced( )
                 && ch->is_npc( ) && ch->getNPC( )->reset_room != 0
                 && !IS_CHARMED(ch));

    Area *copy = room->area;

    if (!instance_live(copy))
        return false;

    if (here && here->area == copy)
        return true;

    // A pet, a charmed mob or a follower comes in with its master.
    const Character *who = ch;
    if (ch->is_npc( ) && ch->master)
        who = ch->master;

    if (who->is_immortal( ))
        return true;

    if (who != ch && who->in_room && who->in_room->area == copy)
        return true;

    if (who->is_npc( ))
        return false;

    return instance_is_guest(copy, who->getPC( )->getName( ));
}

int instance_count_mob(Area *area, mob_index_data *pMob)
{
    int count = 0;

    for (auto &r: area->rooms)
        for (Character *rch = r.second->people; rch; rch = rch->next_in_room)
            if (rch->is_npc( ) && rch->getNPC( )->pIndexData == pMob)
                count++;

    return count;
}

int instance_count_mob_copies(AreaIndexData *areaIndex, mob_index_data *pMob)
{
    int count = 0;

    for (auto &copy: areaIndex->instances)
        count += instance_count_mob(copy, pMob);

    return count;
}

int instance_count_room(RoomIndexData *pRoom)
{
    int count = 0;

    for (auto &copy: pRoom->areaIndex->instances)
        if (copy->rooms.count(pRoom->vnum))
            count++;

    return count;
}

void room_unlist(const std::set<Room *> &rooms)
{
    if (rooms.empty( ))
        return;

    roomInstances.erase(
        std::remove_if(roomInstances.begin( ), roomInstances.end( ),
                       [&rooms](Room *r) { return rooms.count(r) > 0; }),
        roomInstances.end( ));

    for (unsigned int i = 0; i < roomInstances.size( ); i++)
        roomInstances[i]->position = i;

    for (Room *room: rooms) {
        if (room->area) {
            map<int, Room *>::iterator r = room->area->rooms.find(room->vnum);
            if (r != room->area->rooms.end( ) && r->second == room)
                room->area->rooms.erase(r);
        }

        room->position = -1;
        roomAffected.erase(room);

        SET_BIT(room->room_flags, ROOM_IMP_ONLY|ROOM_NO_QUEST|ROOM_NO_MOB|ROOM_NO_VANISH|ROOM_NOWHERE);
        for (int door = 0; door < DIR_SOMEWHERE; door++)
            room->exit[door] = 0;
        room->extra_exits.clear( );

        // A public room created later under this vnum relinks the vnum's Fenia
        // wrapper to itself; the ghost must not dispatch through it too.
        room->wrapper = 0;
    }
}

void digged_in(const std::set<Room *> &rooms, std::vector<Character *> &digged)
{
    for (Character *wch = char_list; wch; wch = wch->next)
        if (DIGGED(wch) && wch->was_in_room && rooms.count(wch->was_in_room))
            digged.push_back(wch);
}

Character * undig_into(const std::vector<Character *> &digged, const std::set<Room *> &rooms)
{
    for (Character *wch: digged) {
        undig(wch);

        if (DIGGED(wch) || !wch->in_room || !rooms.count(wch->in_room))
            return wch;
    }

    return 0;
}
