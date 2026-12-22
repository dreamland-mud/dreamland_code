#ifndef INSTANCELIFE_H
#define INSTANCELIFE_H

/*
 * Private area copies: opening and closing (docs/systems/INSTANCES_PLAN.md,
 * section 3.4). The data side and the entry rule are in loadsave/instances.h.
 */

#include <vector>
#include "jsoncpp/json/value.h"
#include "dlstring.h"

struct Area;
struct AreaIndexData;
class PCharacter;

/** Most private copies alive at once. */
#define INSTANCE_MAX_TOTAL 30

/** A copy nobody played in for this many area ticks in a row closes. */
#define INSTANCE_EMPTY_TICKS 2

/** Most copies a mortal opens in INSTANCE_RATE_WINDOW seconds, login copies
 *  (mode "login") not counted. Kept in memory for the life of this plugin. */
#define INSTANCE_RATE_MAX 6
#define INSTANCE_RATE_WINDOW 3600

/** Why instance_create opened nothing. */
enum InstanceRefusal {
    INSTANCE_OK = 0,
    INSTANCE_CAP_TOTAL,     // INSTANCE_MAX_TOTAL copies are open
    INSTANCE_CAP_OWNER,     // the owner already has a live copy
    INSTANCE_BAD_ROOMS,     // a vnum is not a room of this area, or no rooms at all
    INSTANCE_RATE,          // the owner opened INSTANCE_RATE_MAX copies within the hour
};

/** Short name of a refusal for scripts: "", "total", "owner", "rooms", "rate". */
const char * instance_refusal_name(InstanceRefusal refusal);

/**
 * Opens a private copy of the given rooms of an area for owner, all its rooms
 * when vnums is empty. Exits to rooms outside the set lead to the public world.
 * The copy is reset at once and nobody is moved into it. options may carry
 * "exit", the public room vnum the copy leads out to (default: the room owner
 * stands in); "mode", where "login" keeps the copy out of the rate limit;
 * "respawn": "dungeon" resets the copy even while somebody is inside,
 * "none" never resets it after the opening, anything else keeps the area's
 * own rules; "replace": the owner's live copy, if any, closes ("replaced")
 * once this one is open, instead of a refusal. The rest is read where it
 * acts: "seal", "corpses", "keepKeyDoors", "resetMinutes" (see .instanceOpen).
 * Returns the copy, or 0 with refusal set.
 */
Area * instance_create(AreaIndexData *areaIndex, const std::vector<int> &vnums,
                       PCharacter *owner, const Json::Value &options, InstanceRefusal &refusal);

/**
 * Closes a copy now. First onInstanceClose(id, area file, owner name, reason)
 * fires, the copy already closing. Then players go to its exit room, their
 * pets and charmed mobs to them, player corpses to the exit room. Every other
 * mob and every floor item is destroyed. The Area and Room shells stay
 * allocated. Only at a safe point: never from a trigger, never inside a loop
 * over areaInstances, roomInstances or the copy's own people. Scripts use
 * instance_close_request.
 */
void instance_close(Area *area, const DLString &reason);

/**
 * Marks a live copy closing and queues it: it admits nobody from now on, and
 * instance_close_pending closes it at the start of the next pulse. Safe from
 * any trigger, the copy's own included. reason goes to onInstanceClose:
 * "imm", "replaced" (its owner opened another copy) or a script's own word.
 * False if the copy was not live.
 */
bool instance_close_request(Area *area, const DLString &reason);

/** Closes the queued copies. Runs first thing in update_handler. */
void instance_close_pending();

/** Fires onInstanceLeave(ch, id, area file, why) for every player who stepped
 *  out of a copy since the last pulse, is still in the world and is not back
 *  inside the same copy. why is "move" (a step, death, a transfer) or the
 *  close reason that put the player out. Runs in update_handler right after
 *  instance_close_pending, outside every move. */
void instance_leave_pending();

/** True when a copy opened with resetMinutes is due a reset: that many
 *  minutes of wall clock since the last one, whoever is inside. Stamps the
 *  new reset time when it answers true. False for every other area. */
bool instance_reset_due(Area *area);

/** True when a copy opened with respawn "none" must skip a reset that is not
 *  forced. */
bool instance_skips_resets(Area *area);

/** Room shells of closed copies still allocated since the boot. */
int instance_shell_count();

/** Closes every copy nobody held for INSTANCE_EMPTY_TICKS area ticks in a
 *  row, and any closing copy a plugin reload dropped from the queue. Runs at
 *  the end of area_update, after its loop. */
void instance_sweep_empty();

#endif
