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

/** Why instance_create opened nothing. */
enum InstanceRefusal {
    INSTANCE_OK = 0,
    INSTANCE_CAP_TOTAL,     // INSTANCE_MAX_TOTAL copies are open
    INSTANCE_CAP_OWNER,     // the owner already has a live copy
    INSTANCE_BAD_ROOMS,     // a vnum is not a room of this area, or no rooms at all
};

/**
 * Opens a private copy of the given rooms of an area for owner, all its rooms
 * when vnums is empty. Exits to rooms outside the set lead to the public world.
 * The copy is reset at once and nobody is moved into it. options may carry
 * "exit", the public room vnum the copy leads out to; it defaults to the room
 * owner stands in. Returns the copy, or 0 with refusal set.
 */
Area * instance_create(AreaIndexData *areaIndex, const std::vector<int> &vnums,
                       PCharacter *owner, const Json::Value &options, InstanceRefusal &refusal);

/**
 * Closes a live copy: players go to its exit room, their pets and charmed
 * mobs to them, player corpses to the exit room. Every other mob and every
 * floor item is destroyed. The Area and Room shells stay allocated. Never call
 * it from inside a loop over areaInstances or over the copy's own people.
 */
void instance_close(Area *area);

/** Closes every copy that stayed empty for INSTANCE_EMPTY_TICKS area ticks.
 *  Runs at the end of area_update, after its loop. */
void instance_sweep_empty();

#endif
