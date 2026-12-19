#include <algorithm>
#include <deque>
#include <map>
#include <set>

#include "instancelife.h"
#include "instances.h"
#include "update_areas.h"

#include "logstream.h"
#include "feniamanager.h"
#include "fenia_utils.h"
#include "multimessage.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "room.h"
#include "area.h"
#include "core/object.h"
#include "affect.h"

#include "dreamland.h"
#include "loadsave.h"
#include "save.h"
#include "fight_extract.h"
#include "move_utils.h"
#include "vnum.h"
#include "autoflags.h"
#include "merc.h"
#include "def.h"

static bool in_rooms(Room *room, const std::set<Room *> &rooms)
{
    return room != 0 && rooms.count(room) > 0;
}

const char * instance_refusal_name(InstanceRefusal refusal)
{
    switch (refusal) {
    case INSTANCE_CAP_TOTAL: return "total";
    case INSTANCE_CAP_OWNER: return "owner";
    case INSTANCE_BAD_ROOMS: return "rooms";
    case INSTANCE_RATE:      return "rate";
    default:                 return "";
    }
}

// Opening times of the copies each player opened, login copies not counted.
// Kept here, not on the player: a reload of this plugin forgets it, a quit
// does not.
static std::map<DLString, std::deque<time_t> > instanceOpens;

/** A string option as the script gave it, or "". */
static DLString instance_option(const Json::Value &options, const char *key)
{
    if (!options.isObject( ))
        return DLString::emptyString;

    const Json::Value &value = options[key];
    return value.isString( ) ? DLString(value.asString( )) : DLString::emptyString;
}

/** True when owner may open one more counted copy now. Drops stale times.
 *  Immortals and test characters (attribute inst_tester) are not capped. */
static bool instance_rate_ok(PCharacter *owner, bool counted)
{
    if (!counted || owner->is_immortal( ))
        return true;

    if (owner->getAttributes( ).isAvailable( "inst_tester" ))
        return true;

    std::map<DLString, std::deque<time_t> >::iterator o = instanceOpens.find(owner->getName( ));
    if (o == instanceOpens.end( ))
        return true;

    time_t now = dreamland->getCurrentTime( );
    std::deque<time_t> &times = o->second;
    while (!times.empty( ) && now - times.front( ) >= INSTANCE_RATE_WINDOW)
        times.pop_front( );

    if (times.empty( )) {
        instanceOpens.erase(o);
        return true;
    }

    return (int)times.size( ) < INSTANCE_RATE_MAX;
}

Area * instance_create(AreaIndexData *areaIndex, const std::vector<int> &vnums,
                       PCharacter *owner, const Json::Value &options, InstanceRefusal &refusal)
{
    // With "replace" the owner's live copy closes once this one is open, so
    // it does not count against the cap.
    Area *replaced = instance_owned_by(owner->getName( ));
    bool replace = options.isObject( ) && instance_json_on(options["replace"]);
    if (replaced && !replace) {
        refusal = INSTANCE_CAP_OWNER;
        return 0;
    }

    std::vector<Area *> live;
    instance_list(live);

    if (live.size( ) - (replaced ? 1 : 0) >= INSTANCE_MAX_TOTAL) {
        refusal = INSTANCE_CAP_TOTAL;
        return 0;
    }

    bool counted = instance_option(options, "mode") != "login";
    if (!instance_rate_ok(owner, counted)) {
        refusal = INSTANCE_RATE;
        return 0;
    }

    std::set<int> chosen;
    if (vnums.empty( ))
        for (auto &r: areaIndex->roomIndexes)
            chosen.insert(r.first);

    for (int vnum: vnums) {
        if (!areaIndex->roomIndexes.count(vnum)) {
            refusal = INSTANCE_BAD_ROOMS;
            return 0;
        }
        chosen.insert(vnum);
    }

    if (chosen.empty( )) {
        refusal = INSTANCE_BAD_ROOMS;
        return 0;
    }

    // Options come from a script: read them type-checked, a Json::LogicError
    // thrown here would end the process.
    int exitVnum = 0;
    if (options.isObject( ) && options.get("exit", 0).isInt( ))
        exitVnum = options.get("exit", 0).asInt( );
    if (exitVnum <= 0 || !get_room_instance(exitVnum))
        exitVnum = owner->in_room && !owner->in_room->isInstanced( ) ? owner->in_room->vnum : ROOM_VNUM_TEMPLE;

    Area *copy = areaIndex->createInstance( );

    copy->info = Json::Value(Json::objectValue);
    copy->info["owner"]["name"] = owner->getName( );
    // A string: player ids are above 2^32 and Fenia's JSON numbers are int.
    copy->info["owner"]["id"] = DLString(owner->getID( ));
    copy->info["guests"] = Json::Value(Json::arrayValue);
    copy->info["exit"] = exitVnum;
    copy->info["created"] = (Json::Int64)dreamland->getCurrentTime( );
    copy->info["options"] = options.isObject( ) ? options : Json::Value(Json::objectValue);
    copy->info["emptyTicks"] = 0;
    copy->info["lastReset"] = (Json::Int64)dreamland->getCurrentTime( );

    if (instance_option(options, "respawn") == "dungeon")
        SET_BIT(copy->area_flag, AREA_DUNGEON);

    for (int vnum: chosen)
        areaIndex->roomIndexes[vnum]->create(copy);

    // All rooms exist now: exits to the set stay inside, the rest lead out.
    // Door lock levels are worked out once at boot: take the public room's.
    for (auto &r: copy->rooms) {
        Room *room = r.second;
        Room *pub = room->pIndexData->room;
        bool hasExit = false;

        for (int door = 0; door < DIR_SOMEWHERE; door++)
            if (room->exit[door]) {
                room->exit[door]->resolve(room);
                if (room->exit[door]->u1.to_room)
                    hasExit = true;
                if (pub && pub->exit[door])
                    room->exit[door]->level = pub->exit[door]->level;
            }

        bool pairExtra = pub && pub->extra_exits.size( ) == room->extra_exits.size( );
        ExtraExitList::iterator pubExtra;
        if (pairExtra)
            pubExtra = pub->extra_exits.begin( );

        for (auto &peexit: room->extra_exits) {
            peexit->resolve(room);
            if (peexit->u1.to_room)
                hasExit = true;
            if (pairExtra)
                peexit->level = (*pubExtra++)->level;
        }

        // Boot marks a room nothing leads out of the same way.
        if (!hasExit)
            SET_BIT(room->room_flags, ROOM_NO_MOB);

        // A wrapper of its own, so the public room's triggers dispatch here.
        if (FeniaManager::wrapperManager)
            FeniaManager::wrapperManager->getWrapper(room);
    }

    reset_area(copy, FRESET_ALWAYS);
    copy->age = 0;

    if (counted && !owner->is_immortal( ))
        instanceOpens[owner->getName( )].push_back(dreamland->getCurrentTime( ));

    if (replaced)
        instance_close_request(replaced, "replaced");

    if (copy->id == 1)
        LogStream::sendNotice( ) << "instance: sizeof(Room) is " << sizeof(Room) << endl;

    LogStream::sendNotice( ) << "instance " << copy->id << ": " << areaIndex->area_file->file_name
                             << ", " << copy->rooms.size( ) << " rooms, for " << owner->getName( )
                             << ", exit " << exitVnum << endl;

    refusal = INSTANCE_OK;
    return copy;
}

/** Out of the copy for good. A trigger may veto the transfer: then by force. */
static void instance_evict(Character *ch, Room *to, const std::set<Room *> &rooms)
{
    MultiMessage selfLeave(
        "Everything around you fades like a dream, and you find yourself elsewhere.",
        "Всё вокруг тает, словно сон, и ты оказываешься в другом месте.",
        "Усе довкола тане, наче сон, і ти опиняєшся деінде.");
    MultiMessage roomEnter(
        "%1$^C1 appears out of thin air.",
        "%1$^C1 появляется из ниоткуда.",
        "%1$^C1 з'являється нізвідки.");

    if (ch->is_npc( ))
        transfer_char(ch, 0, to);
    else
        transfer_char(ch, 0, to, MultiMessage( ), selfLeave, roomEnter);

    if (in_rooms(ch->in_room, rooms)) {
        char_from_room(ch);
        char_to_room(ch, to);
    }
}

void instance_close(Area *copy, const DLString &reason)
{
    if (!copy || copy->id == 0 || copy->info.isMember("closed"))
        return;

    // From here on the copy admits nobody, and a trigger fired by the
    // evictions below cannot start a second close of it.
    copy->info["closing"] = true;
    copy->info["closed"] = (Json::Int64)dreamland->getCurrentTime( );
    copy->info["closeReason"] = reason;

    // Everyone is still inside: a quest can fail its step or say goodbye. A
    // throw is logged by gprog and the close goes on.
    DLString file = copy->pIndexData->area_file->file_name;
    DLString owner = instance_owner_name(copy);
    gprog("onInstanceClose", "isss", copy->id, file.c_str( ), owner.c_str( ), reason.c_str( ));

    std::set<Room *> rooms;
    for (auto &r: copy->rooms)
        rooms.insert(r.second);

    Room *exitRoom = instance_exit_room(copy);
    int players = 0, corpses = 0, mobs = 0, items = 0;

    std::vector<Character *> digged;
    digged_in(rooms, digged);
    undig_into(digged, rooms);

    for (Room *room: rooms) {
        std::vector<Character *> inside;
        for (Character *rch = room->people; rch; rch = rch->next_in_room)
            if (!rch->is_npc( ))
                inside.push_back(rch);

        for (Character *rch: inside)
            if (rch->in_room == room) {
                instance_evict(rch, exitRoom, rooms);
                players++;
            }
    }

    // Pets and charmed mobs of players go to their master, wherever he is now.
    for (Room *room: rooms) {
        std::vector<Character *> pets;
        for (Character *rch = room->people; rch; rch = rch->next_in_room)
            if (rch->is_npc( ) && IS_CHARMED(rch) && !rch->master->is_npc( ))
                pets.push_back(rch);

        for (Character *rch: pets)
            if (rch->in_room == room) {
                Room *to = rch->master->in_room;
                if (!to || in_rooms(to, rooms))
                    to = exitRoom;
                instance_evict(rch, to, rooms);
            }
    }

    // A player corpse is the one thing on the floor that outlives the copy,
    // unless the copy was opened with corpses "stay" (gear-less runs).
    bool corpsesStay = instance_option_string(copy, "corpses") == "stay";
    for (Room *room: rooms) {
        if (corpsesStay)
            break;

        Object *obj_next;
        for (Object *obj = room->contents; obj; obj = obj_next) {
            obj_next = obj->next_content;
            if (obj->item_type == ITEM_CORPSE_PC) {
                obj_from_room(obj);
                obj_to_room(obj, exitRoom);
                corpses++;
            }
        }
    }

    if (corpses > 0)
        save_items(exitRoom);

    {
        NoItemSaves noSaves;

        for (Room *room: rooms) {
            std::vector<Character *> npcs;
            for (Character *rch = room->people; rch; rch = rch->next_in_room)
                if (rch->is_npc( ))
                    npcs.push_back(rch);

            for (Character *rch: npcs)
                if (rch->in_room == room && !rch->extracted) {
                    extract_char(rch);
                    mobs++;
                }

            Object *obj_next;
            for (Object *obj = room->contents; obj; obj = obj_next) {
                obj_next = obj->next_content;
                extract_obj(obj);
                items++;
            }
        }
    }

    for (Room *room: rooms) {
        for (auto &paf: room->affected.clone( ))
            room->affectRemove(paf);

        room->history.clear( );
        room->extractWrapper(true);
    }

    room_unlist(rooms);

    // Shells stay allocated until the next boot. The tally sits on the
    // public area, so a reload of this plugin keeps it.
    Json::Value &pubInfo = copy->pIndexData->area->info;
    pubInfo["shells"] = pubInfo.get("shells", 0).asInt( ) + (int)rooms.size( );

    areaInstances.erase(std::remove(areaInstances.begin( ), areaInstances.end( ), copy),
                        areaInstances.end( ));
    copy->pIndexData->instances.remove(copy);

    LogStream::sendNotice( ) << "instance " << copy->id << ": closed, " << players << " players and "
                             << corpses << " corpses out to " << exitRoom->vnum << ", "
                             << mobs << " mobs and " << items << " items destroyed" << endl;
}

/** Somebody still holds the copy: a mortal, an immortal, a vampire asleep
 *  in a grave dug in one of its rooms, or a player who quit in the middle
 *  of a run and may still log back in (.instanceHold). */
static bool instance_occupied(Area *copy)
{
    if (copy->nplayer > 0)
        return true;

    if (copy->info.isMember("holds")) {
        const Json::Value &holds = copy->info["holds"];
        Json::Int64 now = (Json::Int64)dreamland->getCurrentTime( );

        if (holds.isObject( ))
            for (auto h = holds.begin( ); h != holds.end( ); ++h)
                if (h->isIntegral( ) && h->asInt64( ) > now)
                    return true;
    }

    std::set<Room *> rooms;
    for (auto &r: copy->rooms) {
        rooms.insert(r.second);

        for (Character *rch = r.second->people; rch; rch = rch->next_in_room)
            if (!rch->is_npc( ))
                return true;
    }

    std::vector<Character *> digged;
    digged_in(rooms, digged);
    return !digged.empty( );
}

void instance_sweep_empty()
{
    std::vector<Area *> live, doomed;
    instance_list(live);

    for (Area *copy: live) {
        if (instance_occupied(copy)) {
            copy->info["emptyTicks"] = 0;
            continue;
        }

        int ticks = copy->info.get("emptyTicks", 0).asInt( ) + 1;
        copy->info["emptyTicks"] = ticks;

        if (ticks >= INSTANCE_EMPTY_TICKS)
            doomed.push_back(copy);
    }

    for (Area *copy: doomed)
        instance_close(copy, "empty");

    // Close requests a reload of this plugin dropped from the queue: the
    // copy is still listed but already closing.
    std::vector<Area *> dropped;
    for (auto &area: areaInstances)
        if (area->id != 0 && !instance_live(area))
            dropped.push_back(area);

    for (Area *copy: dropped)
        instance_close(copy, copy->info.get("closeReason", "imm").asString( ));
}

// Copies a script asked to close, waiting for the next pulse.
static std::vector<Area *> closeQueue;

bool instance_close_request(Area *copy, const DLString &reason)
{
    if (!instance_live(copy))
        return false;

    copy->info["closing"] = true;
    copy->info["closeReason"] = reason;
    closeQueue.push_back(copy);
    return true;
}

int instance_shell_count()
{
    int n = 0;
    for (auto &areaIndex: areaIndexes)
        if (areaIndex->area)
            n += areaIndex->area->info.get("shells", 0).asInt( );
    return n;
}

void instance_close_pending()
{
    if (closeQueue.empty( ))
        return;

    std::vector<Area *> due;
    due.swap(closeQueue);

    for (Area *copy: due)
        instance_close(copy, copy->info.get("closeReason", "imm").asString( ));
}

void instance_leave_pending()
{
    std::vector<InstanceLeave> leaves;
    instance_take_leaves(leaves);

    for (auto &leave: leaves) {
        // Gone since the move (quit, death and extraction): no trigger.
        Character *ch = 0;
        for (Character *wch = char_list; wch; wch = wch->next)
            if (wch == leave.ch) {
                ch = wch;
                break;
            }

        if (!ch || ch->extracted || ch->getID( ) != leave.charId || !ch->in_room)
            continue;

        // Put back inside the same copy since: never left it for good.
        if (ch->in_room->area == leave.copy)
            continue;

        // A vampire who dug a grave in the copy is still in it: undig puts
        // him back, and a close digs him out and puts him out for real.
        if (DIGGED(ch) && ch->was_in_room && ch->was_in_room->area == leave.copy)
            continue;

        // The shell is never freed, so its file name is still there after a close.
        DLString file = leave.copy->pIndexData->area_file->file_name;
        gprog("onInstanceLeave", "Ciss", ch, leave.copy->id, file.c_str( ), leave.why.c_str( ));
    }
}

bool instance_reset_due(Area *area)
{
    int minutes = instance_option_int(area, "resetMinutes");
    if (area->id == 0 || minutes <= 0)
        return false;

    time_t now = dreamland->getCurrentTime( );
    const Json::Value &info = area->info;
    const Json::Value &stamp = info["lastReset"];
    time_t last = stamp.isIntegral( ) ? (time_t)stamp.asInt64( ) : 0;
    if (now - last < minutes * 60)
        return false;

    area->info["lastReset"] = (Json::Int64)now;
    return true;
}

bool instance_skips_resets(Area *area)
{
    if (area->id == 0)
        return false;

    return instance_option_string(area, "respawn") == "none";
}
