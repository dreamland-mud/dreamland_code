/*
 * Player homes (OLC phase 5): plots inside the mansion suburbs and the facts
 * the player profile's fence reads.
 *
 * A home's rooms and objects carry {"mansion": {owner, plot, blueprint,
 * state}} in the prototype's props, all strings. plot is the vnum of the room
 * behind the street door. blueprint "legacy" marks a home built by hand before
 * phase 5: the player profile never touches those. state is owned, open or
 * held; a held home is frozen.
 */
#ifndef __OLCHOME_H__
#define __OLCHOME_H__

#include <set>
#include "jsoncpp/json/json.h"
#include "dlstring.h"

struct RoomIndexData;
struct obj_index_data;

// Rooms one plot may hold, object prototypes one plot may own (its key
// included), and object vnums it may take between boots, deleted ones too.
#define HOME_PLOT_ROOMS_MAX 5
#define HOME_PLOT_OBJS_MAX 20
#define HOME_PLOT_OBJ_VNUMS_MAX 40
// Resets one home room may hold.
#define HOME_ROOM_RESETS_MAX 30
// Extra descriptions one home room or object may hold.
#define HOME_EDS_MAX 10

// The area whose objects are the templates players copy (file name, no .xml).
#define HOME_CATALOG_FILE "build_catalog.are"

/** The "mansion" block of a prototype's props, or 0. */
const Json::Value *home_props(const Json::Value &props);

/** The plot of a phase 5 room or object the player profile may edit, 0 for
 *  anything else: no prop, a legacy home, a held one. */
int home_plot(const Json::Value &props);

/** The plot of a phase 5 stamp in any state (held too), 0 for no stamp or a
 *  legacy home. */
int home_any_plot(const Json::Value &props);

/** The owner name in a home prop, empty when there is none. */
DLString home_owner(const Json::Value &props);

/** The phase 5 plot whose rooms name this owner (case does not matter), held
 *  ones included, 0 if none. A legacy home does not count. */
int home_plot_of(const DLString &owner);

/** The rooms and the object prototypes of a plot, in any state. Deleted
 *  objects are left out unless asked for: they keep their vnum until the
 *  next boot. */
void home_plot_rooms(int plot, std::set<int> &rooms);
void home_plot_objs(int plot, std::set<int> &objs, bool withDeleted = false);

/** Write owner, plot, blueprint and state "owned" into the mansion block. */
void home_stamp(Json::Value &props, const DLString &owner, int plot, const DLString &blueprint);

/** The fields of a home room nobody chooses: flags mansion, no_vanish,
 *  nosummon, noquit; never safe; indoors only for sector inside; heal and mana
 *  100. True when something changed; the instance follows. */
bool home_room_derive(RoomIndexData *pRoom);

/** A sector a player may give a home room (its English name): inside, city,
 *  field, forest, hills, mountain. */
bool home_sector_allowed(const DLString &name);

/** An object prototype of the build catalog area. */
bool home_is_catalog(obj_index_data *pObj);

/** Why no street door may lead from this room, or an empty string: it must
 *  be in a mansion suburb and not a home room itself. */
DLString home_doorstep_refusal(RoomIndexData *pRoom);

#endif
