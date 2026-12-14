#ifndef INSTANCES_H
#define INSTANCES_H

/*
 * Private area copies: the data side. A copy is one more Area of an existing
 * AreaIndexData plus one more Room for each chosen RoomIndexData, on the shared
 * prototypes and with the same vnums (docs/systems/INSTANCES_PLAN.md). Nothing
 * here is kept in plugin statics: everything hangs off Area and Room, so a
 * plugin reload keeps live copies. Opening and closing live in the updates
 * plugin (instancelife.h), which can reset rooms and extract characters.
 */

#include <set>
#include <vector>
#include "dlstring.h"

struct Area;
struct AreaIndexData;
struct RoomIndexData;
struct mob_index_data;
class Room;
class Character;

/** A live private copy by its id, or 0. */
Area * instance_find(int id);

/** True for a private copy that is open: not closing and not closed. */
bool instance_live(Area *area);

/** All live private copies, oldest first. */
void instance_list(std::vector<Area *> &copies);

/** Name of the player a copy was opened for. */
DLString instance_owner_name(Area *area);

/** The live copy this player owns, or 0. */
Area * instance_owned_by(const DLString &name);

/** True if this player is the owner of the copy or on its guest list. */
bool instance_is_guest(Area *area, const DLString &name);

/** Puts a player name on the guest list of a live copy. False if the copy is
 *  not live; true if the name is the owner's or already listed. */
bool instance_add_guest(Area *area, const DLString &name);

/** A player who stepped out of a private copy into a room outside it. */
struct InstanceLeave {
    Character *ch;
    long long charId;
    Area *copy;
};

/** char_from_room notes a player leaving a room of a copy. */
void instance_note_from(Character *ch);

/** char_to_room checks the note: a player who came from a copy into a room
 *  outside it is queued for onInstanceLeave. */
void instance_note_to(Character *ch);

/** Hands over the queued leaves and forgets every note: a char_from_room with
 *  no char_to_room in the same pulse was a quit or an extraction. */
void instance_take_leaves(std::vector<InstanceLeave> &leaves);

/** The public room a copy leads out to: its exit vnum, else the temple. */
Room * instance_exit_room(Area *area);

/** The entry rule. Character::can_see(Room *) asks it when either the room or
 *  the one who looks is inside a copy. */
bool instance_admits(const Character *ch, Room *room);

/** Mobs of this prototype standing in the rooms of one copy. */
int instance_count_mob(Area *area, mob_index_data *pMob);

/** Mobs of this prototype standing in any live copy of the area. */
int instance_count_mob_copies(AreaIndexData *areaIndex, mob_index_data *pMob);

/** How many live copies hold a room with this vnum. */
int instance_count_room(RoomIndexData *pRoom);

/**
 * Takes rooms out of every list a lookup, a random pick, an update loop or a
 * trigger dispatch walks, in one pass over roomInstances. The Room objects stay
 * allocated: Fenia wrappers, footprints and room affects may still hold the
 * pointers. Flags and dropped exits cover a pointer someone kept: nobody can
 * enter such a room and nothing leads out of it.
 */
void room_unlist(const std::set<Room *> &rooms);

/** Vampires asleep in a grave dug in one of the rooms. They are not in the
 *  room: undig puts each back into was_in_room. */
void digged_in(const std::set<Room *> &rooms, std::vector<Character *> &digged);

/** Digs every one of them out. Returns the first who is still in a grave or did
 *  not come back into one of the rooms, or 0 when all are out. */
Character * undig_into(const std::vector<Character *> &digged, const std::set<Room *> &rooms);

#endif
