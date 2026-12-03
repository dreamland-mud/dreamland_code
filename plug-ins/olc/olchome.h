/*
 * Player homes (OLC phase 5): plots inside the mansion suburbs and the facts
 * the player profile's fence reads.
 *
 * A home's rooms and objects carry {"mansion": {owner, plot, blueprint,
 * state}} in the prototype's props, all strings. plot is the vnum of the room
 * behind the street door. blueprint "legacy" marks a home built by hand before
 * phase 5: it never counts as anybody's built home and the engine never
 * rewrites its owner field (a comma list of names, Fenia follows renames),
 * but the player profile may change it like a built one, minus new rooms.
 * state is owned, open or held; a held home is frozen.
 *
 * A plot has a kind (OLC P7, plotKinds): a home stamps props.mansion, a
 * public build by a player (contributor step 1) props.commons. No home
 * reader (home_plot_of, the account rule, transfer, keys, the delete
 * follower) sees a commons stamp; the fence, the caps, home get, the
 * archive and the catalog's use tag read the kind. A commons stamp holds
 * owner (the builder), plot, blueprint, state, and once approved approver
 * and approvedAt. state draft or returned: the builder changes it as a
 * home; pending: frozen while the gods read it; public: the game's, the
 * fence answers "not yours" for good. Until approval its rooms derive as a
 * home's (home_room_derive), then as a public place (commons_room_public).
 */
#ifndef __OLCHOME_H__
#define __OLCHOME_H__

#include <set>
#include <list>
#include <utility>
#include "jsoncpp/json/json.h"
#include "dlstring.h"
#include "plugin.h"
#include "schedulertaskroundplugin.h"
#include "eventbus.h"

class PCMemoryInterface;

struct RoomIndexData;
struct obj_index_data;
struct AreaIndexData;

// Rooms one plot may hold, object prototypes one plot may own (its key
// included), and object vnums it may take between boots, deleted ones too.
#define HOME_PLOT_ROOMS_MAX 5
#define HOME_PLOT_OBJS_MAX 20
#define HOME_PLOT_OBJ_VNUMS_MAX 40
// Resets one home room may hold.
#define HOME_ROOM_RESETS_MAX 30
// Extra descriptions one home room or object may hold.
#define HOME_EDS_MAX 10

// The same for a public build: no key, no container, no mob.
#define COMMONS_PLOT_ROOMS_MAX 3
#define COMMONS_PLOT_OBJS_MAX 10
#define COMMONS_PLOT_OBJ_VNUMS_MAX 20

// The area whose objects are the templates players copy (file name, no .xml).
#define HOME_CATALOG_FILE "build_catalog.are"

/** One kind of plot: the word the API and the catalog's use tag say, the
 *  props block its stamp lives in, the engine's ceilings (objs counts a
 *  home's key) and the states the player profile may change. */
struct PlotKind {
    const char *name;
    const char *key;
    int rooms, objs, objVnums;
    const char *editable;
};

extern const PlotKind plotKindHome, plotKindCommons;

/** Every kind, 0 last. */
extern const PlotKind *const plotKinds[];

/** The kind by its word, 0 for none. */
const PlotKind *plot_kind(const DLString &name);

/** The kind whose stamp props carry (a block with a numeric plot), 0 for
 *  none. A prototype carries one kind at most. */
const PlotKind *plot_kind_of(const Json::Value &props);

/** The block of this kind in props, or 0. */
const Json::Value *plot_props(const Json::Value &props, const PlotKind &kind);

/** The plot of any kind's stamp in any state, a legacy home's too, 0 for
 *  none: what the archive, home get and the plot counts take. */
int plot_stamp(const Json::Value &props);

/** The plot the player profile may change: a home in state owned or open
 *  (home_edit_plot), a commons build in state draft or returned. 0 for any
 *  other stamp or none. */
int plot_edit(const Json::Value &props);

/** The owner field of any kind's stamp, empty for none. */
DLString plot_owner_field(const Json::Value &props);

/** The state of any kind's stamp, empty for none. */
DLString plot_state(const Json::Value &props);

/** The rooms and object prototypes stamped for a plot, of any kind and
 *  state. Deleted objects only when asked for: they keep their vnum until
 *  the next boot. */
void plot_rooms(int plot, std::set<int> &rooms);
void plot_objs(int plot, std::set<int> &objs, bool withDeleted = false);

/** Write owner, plot, blueprint and state into the kind's block. */
void plot_stamp_write(Json::Value &props, const PlotKind &kind, const DLString &owner, int plot,
                      const DLString &blueprint, const DLString &state);

/** The "mansion" block of a prototype's props, or 0. */
const Json::Value *home_props(const Json::Value &props);

/** The plot of a phase 5 room or object in state owned or open, 0 for
 *  anything else: no prop, a legacy home, a held one. */
int home_plot(const Json::Value &props);

/** The plot of a room or object the player profile may edit: any stamp,
 *  a legacy home's too, in state owned or open. 0 for no stamp or a held
 *  home. */
int home_edit_plot(const Json::Value &props);

/** True when name is one of the names in an owner field: one name for a
 *  built home, a comma list for a legacy one. Case does not matter. */
bool home_owner_is(const DLString &field, const DLString &name);

/** The plot of a phase 5 stamp in any state (held too), 0 for no stamp or a
 *  legacy home. */
int home_any_plot(const Json::Value &props);

/** The owner name in a home prop, empty when there is none. */
DLString home_owner(const Json::Value &props);

/** The phase 5 plot whose rooms name this owner (case does not matter), held
 *  ones included, 0 if none. A legacy home does not count. */
int home_plot_of(const DLString &owner);

/** The plot of any stamp, a legacy home's too, 0 for none: what the archive
 *  takes. */
int home_stamp_plot(const Json::Value &props);

/** The rooms and the object prototypes of a built home, in any state.
 *  Deleted objects are left out unless asked for. A legacy home and other
 *  kinds: plot_rooms, plot_objs. */
void home_plot_rooms(int plot, std::set<int> &rooms);
void home_plot_objs(int plot, std::set<int> &objs, bool withDeleted = false);

/** The fields of a home room nobody chooses: flags mansion, no_vanish,
 *  nosummon, noquit; never safe; indoors only for sector inside; heal and mana
 *  100. True when something changed; the instance follows. A commons build
 *  derives the same until the gods approve it. */
bool home_room_derive(RoomIndexData *pRoom);

/** The same for a room of an approved public build: mansion, nosummon and
 *  noquit off (anybody walks in, a mob too is kept out by no_mob), no_mob
 *  on, never safe, indoors by sector, heal and mana 100. */
bool commons_room_public(RoomIndexData *pRoom);

/** A sector a player may give a home room (its English name): inside, city,
 *  field, forest, hills, mountain. */
bool home_sector_allowed(const DLString &name);

/** An object prototype of the build catalog area. */
bool home_is_catalog(obj_index_data *pObj);

/** Write fields (strings) into the commons block of these rooms and object
 *  prototypes, and of an object editor's open copy of one ('done' commits
 *  its whole copy, props included). Each is journaled under actor, profile
 *  and source, its area saved at once. */
void commons_restamp(const std::set<int> &rooms, const std::set<int> &objs, const Json::Value &fields,
                     const DLString &actor, const DLString &profile, const DLString &source, const DLString &what);

/** Why no street door may lead from this room, or an empty string: it must
 *  be in a mansion suburb and neither a home room nor a room of a public
 *  build (any state: a returned or rejected build must strand no home). */
DLString home_doorstep_refusal(RoomIndexData *pRoom);

/** Every phase 5 plot whose rooms name this owner (case does not matter),
 *  held ones included. A legacy home does not count. */
void home_plots_of(const DLString &owner, std::set<int> &plots);

/** The plots pass from one owner to another: the owner in every room and
 *  object prototype of each plot is rewritten, and in any object editor open
 *  on one. The state is kept, but revive makes a held plot owned again. An
 *  empty to freezes them instead: state held, no owner, so the fence and the
 *  street door answer to nobody, and heldFrom (from), heldBorn (born, the
 *  character's creation time) and heldAcct (account, empty for none) say
 *  whose it was, for the archive to give it back. An owner again drops them.
 *  Each prototype is journaled under actor, profile and source, and its area
 *  saved at once. */
void home_transfer(const std::set<int> &plots, const DLString &from, const DLString &to, bool revive,
                   const DLString &actor, const DLString &profile, const DLString &source,
                   long born = 0, const DLString &account = DLString::emptyString);

/** Save these areas now, not at the next autosave. A failed save stays
 *  marked changed, so the minute autosave tries again; false then, and the
 *  file names that failed go to failed. */
bool home_save_areas(const std::set<AreaIndexData *> &areas, DLString *failed = 0);

/** The key right (mkey) to every door key of these plots, for the character
 *  named owner. Nothing when there is no such character. */
void home_grant_keys(const std::set<int> &plots, const DLString &owner);

/** Every character of account (an id, empty = none) with the plot of the
 *  home it owns, 0 for none. */
void home_account_plots(const DLString &account, std::list<std::pair<PCMemoryInterface *, int> > &chars);

/** One home per account: why owner may not take a home, or empty. A home of
 *  owner or of any character of its account refuses, except one on plot
 *  exceptPlot (0 = none), the plot a transfer hands over. Every refusal holds
 *  "already has a home", which the AI worker reads. */
DLString home_account_refusal(const DLString &owner, int exceptPlot);

/** The character of account who inherits a home whose owner was deleted: the
 *  oldest (created first, an unknown date counting as oldest, then by name)
 *  that owns no home yet. Empty when there is none. */
DLString home_heir(const DLString &account);

/*
 * Archived homes (olcops.cpp 'home archive' and 'home restore'). An archive
 * lives in homes-archive/<plot>/ under the db directory: rooms.xml (the plot's
 * rooms as the area saver writes them), objects/<room vnum> (floor items in
 * the drop format) and meta.json. Its room and object vnums and its street
 * door stay reserved until it is restored, listed in homes-archive/
 * reserved.json: Fenia keys room and object wrappers by vnum and saved items
 * name their prototype by vnum, so a reused vnum would hand the old home's
 * state to whatever took it, and a new door there would block the way back.
 */
struct HomeReservation {
    std::set<int> rooms, objs;
    int street;
    int door;

    HomeReservation() : street(0), door(-1) { }
};

/** homes-archive under the db directory, and one plot's archive in it. */
DLString home_archive_root();
DLString home_archive_dir(int plot);

/** The plot whose archive holds this room vnum, object vnum or street door
 *  (room plus direction), 0 when none does. */
int home_reserved_room(int vnum);
int home_reserved_obj(int vnum);
int home_reserved_door(int room, int door);

/** Why a create may not take this vnum (an OLC_NDX_* type), or an empty
 *  string: "reserved by archived home <plot>". */
DLString home_reserved_refusal(int ndx_type, int vnum);

/** Add or drop a plot's reservation; reserved.json is rewritten and synced to
 *  disk first. False, and nothing changed, when that write fails. */
bool home_reserve(int plot, const HomeReservation &r);
bool home_unreserve(int plot);

/** Read reserved.json against the archives on disk: one the index lost is
 *  reserved again from its meta.json, an entry with no archive is let go. */
void home_reserved_load();

/** What an archive holds, from its meta.json (roomVnums, objVnums, street,
 *  dir) or a reserved.json entry (rooms, objs, street, dir). */
void home_reservation_parse(const Json::Value &j, HomeReservation &r);

/** A whole file as it is on disk, false when it can't be read. */
bool home_read_file(const DLString &path, DLString &text);

/** An archive's meta.json as stored (strings KOI8), false when there is none
 *  or it does not parse. */
bool home_archive_meta(int plot, Json::Value &meta);

/** meta.json of an archive written (strings KOI8) the durable way. */
bool home_archive_meta_write(int plot, const Json::Value &meta);

/** Every plot with an archive in homes-archive. False when the directory is
 *  there but can't be read, or an entry in it: the list then proves nothing. */
bool home_archive_plots(std::set<int> &plots);

/** A home archive or restore that needs a god's hand: a game log line, and
 *  send_admin_alert (the subject screamed, the text mailed). */
void home_alarm(const DLString &subject, const DLString &text);

/** The reservation the index holds for a plot. */
bool home_reservation(int plot, HomeReservation &r);

/** text (KOI8, written as UTF-8 when utf8) to path through a temp file that
 *  is synced and renamed over the target, then the directory synced: on disk
 *  for good when this answers true. The target is untouched on false. */
bool home_write_durable(const DLString &path, const DLString &text, bool utf8);

/** A directory, made when it is missing. False when it can't be. */
bool home_make_dir(const DLString &path);

/** Sync a directory's entries (new files, renames) to disk. */
bool home_sync_dir(const DLString &path);

/** Loads the reserved index at plugin init. */
class HomeReservedIndex : public Plugin {
public:
    typedef ::Pointer<HomeReservedIndex> Pointer;

    virtual void initialization();
    virtual void destruction();
};

/** Once at boot, after the areas load: a scream and a mail for an archive
 *  left partial, one that does not parse, and an archived plot whose rooms
 *  are in the world again (a crash before the area save). */
class HomeArchiveBootCheck : public SchedulerTaskRoundPlugin {
public:
    typedef ::Pointer<HomeArchiveBootCheck> Pointer;

    virtual void run();
    virtual int getPriority() const;
};

/** A home is the account's, but its stamp is a character name and the game
 *  hands names out again. A rename restamps the homes to the new name. A
 *  delete hands them to the account's heir, who gets the key right (mkey),
 *  or freezes them when the account has nobody left. Legacy homes are left
 *  alone. A rename restamps the builder of a public build too, in any
 *  state; its delete is Fenia's (utils/homes: commons). Listens to
 *  CharRenamedEvent and CharDeletedEvent (loadsave). */
class HomeOwnerFollower : public Plugin, public EventHandler {
public:
    typedef ::Pointer<HomeOwnerFollower> Pointer;

    virtual void initialization();
    virtual void destruction();
    virtual void handleEvent(const type_index &eventType, const Event &event) const;
};

#endif
