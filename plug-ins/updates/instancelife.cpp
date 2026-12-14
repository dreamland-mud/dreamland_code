#include <algorithm>
#include <set>

#include "instancelife.h"
#include "instances.h"
#include "update_areas.h"

#include "logstream.h"
#include "feniamanager.h"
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

Area * instance_create(AreaIndexData *areaIndex, const std::vector<int> &vnums,
                       PCharacter *owner, const Json::Value &options, InstanceRefusal &refusal)
{
    std::vector<Area *> live;
    instance_list(live);

    if (live.size( ) >= INSTANCE_MAX_TOTAL) {
        refusal = INSTANCE_CAP_TOTAL;
        return 0;
    }

    if (instance_owned_by(owner->getName( ))) {
        refusal = INSTANCE_CAP_OWNER;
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

void instance_close(Area *copy)
{
    if (!copy || copy->id == 0 || copy->info.isMember("closed"))
        return;

    // From here on the copy admits nobody, and a trigger fired by the
    // evictions below cannot start a second close of it.
    copy->info["closing"] = true;
    copy->info["closed"] = (Json::Int64)dreamland->getCurrentTime( );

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

    // A player corpse is the one thing on the floor that outlives the copy.
    for (Room *room: rooms) {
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

/** Somebody still holds the copy: a mortal, an immortal, or a vampire asleep
 *  in a grave dug in one of its rooms. */
static bool instance_occupied(Area *copy)
{
    if (copy->nplayer > 0)
        return true;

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

    // Close requests a reload of this plugin dropped from the queue: the
    // copy is still listed but already closing.
    for (auto &area: areaInstances)
        if (area->id != 0 && !instance_live(area))
            doomed.push_back(area);

    for (Area *copy: doomed)
        instance_close(copy);
}

// Copies a script asked to close, waiting for the next pulse.
static std::vector<Area *> closeQueue;

bool instance_close_request(Area *copy)
{
    if (!instance_live(copy))
        return false;

    copy->info["closing"] = true;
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
        instance_close(copy);
}
