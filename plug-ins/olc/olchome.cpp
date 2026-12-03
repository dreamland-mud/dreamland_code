/*
 * Player homes (OLC phase 5): see olchome.h.
 */
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <fstream>
#include <map>
#include <sstream>

#include "olchome.h"
#include "olcops.h"
#include "olcservlet.h"
#include "olc.h"
#include "redit.h"
#include "oedit.h"
#include "directions.h"
#include "descriptor.h"
#include "room.h"
#include "area.h"
#include "objectfactory.h"
#include "pcharactermanager.h"
#include "pcmemoryinterface.h"
#include "accountmanager.h"
#include "charevents.h"
#include "mkey.h"
#include "iconvmap.h"
#include "dreamland.h"
#include "dldirectory.h"
#include "dlscheduler.h"
#include "stringlist.h"
#include "messengers.h"
#include "logstream.h"
#include "merc.h"
#include "def.h"

bool save_xmlarea(struct area_file *af, Character *ch);

/** A prop value as a string: OLC writes strings, a Fenia write may leave a number. */
static DLString prop_string(const Json::Value &v)
{
    if (v.isString())
        return v.asString();
    if (v.isInt())
        return DLString(v.asInt());
    return DLString::emptyString;
}

const PlotKind plotKindHome = { "home", "mansion", HOME_PLOT_ROOMS_MAX, HOME_PLOT_OBJS_MAX,
                                 HOME_PLOT_OBJ_VNUMS_MAX, "owned open" };
const PlotKind plotKindCommons = { "commons", "commons", COMMONS_PLOT_ROOMS_MAX, COMMONS_PLOT_OBJS_MAX,
                                   COMMONS_PLOT_OBJ_VNUMS_MAX, "draft returned" };
const PlotKind *const plotKinds[] = { &plotKindHome, &plotKindCommons, 0 };

const PlotKind *plot_kind(const DLString &name)
{
    for (int i = 0; plotKinds[i]; i++)
        if (name == plotKinds[i]->name)
            return plotKinds[i];
    return 0;
}

const Json::Value *plot_props(const Json::Value &props, const PlotKind &kind)
{
    if (!props.isObject() || !props.isMember(kind.key))
        return 0;

    const Json::Value &m = props[kind.key];
    return m.isObject() ? &m : 0;
}

/** The plot a block names, 0 for none. */
static int block_plot(const Json::Value *m)
{
    if (!m)
        return 0;

    DLString plot = prop_string((*m)["plot"]);
    if (!plot.isNumber())
        return 0;

    int vnum = plot.toInt();
    return vnum > 0 ? vnum : 0;
}

const PlotKind *plot_kind_of(const Json::Value &props)
{
    for (int i = 0; plotKinds[i]; i++)
        if (block_plot(plot_props(props, *plotKinds[i])) > 0)
            return plotKinds[i];
    return 0;
}

int plot_stamp(const Json::Value &props)
{
    const PlotKind *kind = plot_kind_of(props);
    return kind ? block_plot(plot_props(props, *kind)) : 0;
}

int plot_edit(const Json::Value &props)
{
    const PlotKind *kind = plot_kind_of(props);
    if (!kind)
        return 0;

    if (kind == &plotKindHome)
        return home_edit_plot(props);

    DLString state = prop_string((*plot_props(props, *kind))["state"]);
    for (auto &e: DLString(kind->editable).split(" "))
        if (!state.empty() && state == e)
            return plot_stamp(props);

    return 0;
}

DLString plot_owner_field(const Json::Value &props)
{
    const PlotKind *kind = plot_kind_of(props);
    return kind ? prop_string((*plot_props(props, *kind))["owner"]) : DLString::emptyString;
}

DLString plot_state(const Json::Value &props)
{
    const PlotKind *kind = plot_kind_of(props);
    return kind ? prop_string((*plot_props(props, *kind))["state"]) : DLString::emptyString;
}

void plot_rooms(int plot, std::set<int> &rooms)
{
    for (auto &r: roomIndexMap)
        if (plot_stamp(r.second->props) == plot)
            rooms.insert(r.first);
}

void plot_objs(int plot, std::set<int> &objs, bool withDeleted)
{
    for (int h = 0; h < MAX_KEY_HASH; h++)
        for (obj_index_data *pObj = obj_index_hash[h]; pObj; pObj = pObj->next)
            if ((withDeleted || !IS_SET(pObj->extra_flags, ITEM_DELETED)) && plot_stamp(pObj->props) == plot)
                objs.insert(pObj->vnum);
}

void plot_stamp_write(Json::Value &props, const PlotKind &kind, const DLString &owner, int plot,
                      const DLString &blueprint, const DLString &state)
{
    if (!props.isObject())
        props = Json::Value(Json::objectValue);

    Json::Value &m = props[kind.key];
    if (!m.isObject())
        m = Json::Value(Json::objectValue);

    m["owner"] = owner;
    m["plot"] = DLString(plot);
    m["blueprint"] = blueprint;
    m["state"] = state;
}

const Json::Value *home_props(const Json::Value &props)
{
    return plot_props(props, plotKindHome);
}

int home_stamp_plot(const Json::Value &props)
{
    return block_plot(home_props(props));
}

int home_any_plot(const Json::Value &props)
{
    const Json::Value *m = home_props(props);
    if (!m)
        return 0;

    DLString blueprint = prop_string((*m)["blueprint"]);
    if (blueprint.empty() || blueprint == "legacy")
        return 0;

    return home_stamp_plot(props);
}

int home_edit_plot(const Json::Value &props)
{
    int plot = home_stamp_plot(props);
    if (plot == 0)
        return 0;

    DLString state = prop_string((*home_props(props))["state"]);
    if (state != "owned" && state != "open")
        return 0;

    return plot;
}

int home_plot(const Json::Value &props)
{
    return home_any_plot(props) > 0 ? home_edit_plot(props) : 0;
}

DLString home_owner(const Json::Value &props)
{
    const Json::Value *m = home_props(props);
    return m ? prop_string((*m)["owner"]) : DLString::emptyString;
}

bool home_owner_is(const DLString &field, const DLString &name)
{
    if (name.empty())
        return false;

    for (auto &n: field.split(",")) {
        DLString one = n;
        if (one.stripWhiteSpace() ^ name)
            return true;
    }

    return false;
}

int home_plot_of(const DLString &owner)
{
    if (owner.empty())
        return 0;

    // A held home counts: one home per owner whatever its state.
    for (auto &r: roomIndexMap) {
        int plot = home_any_plot(r.second->props);
        if (plot > 0 && home_owner(r.second->props) ^ owner)
            return plot;
    }

    return 0;
}

void home_plot_rooms(int plot, std::set<int> &rooms)
{
    for (auto &r: roomIndexMap)
        if (home_any_plot(r.second->props) == plot)
            rooms.insert(r.first);
}

void home_plot_objs(int plot, std::set<int> &objs, bool withDeleted)
{
    for (int h = 0; h < MAX_KEY_HASH; h++)
        for (obj_index_data *pObj = obj_index_hash[h]; pObj; pObj = pObj->next)
            if ((withDeleted || !IS_SET(pObj->extra_flags, ITEM_DELETED)) && home_any_plot(pObj->props) == plot)
                objs.insert(pObj->vnum);
}

/** The derived fields of a plot room: flags on set, flags off and safe
 *  cleared, indoors by sector, heal and mana 100. */
static bool plot_room_derive(RoomIndexData *pRoom, int on, int off)
{
    int flags = pRoom->room_flags;

    SET_BIT(flags, on);
    REMOVE_BIT(flags, off | ROOM_SAFE);

    if (pRoom->sector_type == SECT_INSIDE)
        SET_BIT(flags, ROOM_INDOORS);
    else
        REMOVE_BIT(flags, ROOM_INDOORS);

    if (flags == pRoom->room_flags && pRoom->heal_rate == 100 && pRoom->mana_rate == 100)
        return false;

    pRoom->room_flags = flags;
    pRoom->heal_rate = 100;
    pRoom->mana_rate = 100;
    pRoom->areaIndex->changed = true;
    OLCStateRoom::resolveInstance(pRoom);
    return true;
}

bool home_room_derive(RoomIndexData *pRoom)
{
    return plot_room_derive(pRoom, ROOM_MANSION | ROOM_NO_VANISH | ROOM_NOSUMMON | ROOM_NOQUIT, 0);
}

bool commons_room_public(RoomIndexData *pRoom)
{
    return plot_room_derive(pRoom, ROOM_NO_MOB, ROOM_MANSION | ROOM_NOSUMMON | ROOM_NOQUIT);
}

static const char *homeSectors[] = { "inside", "city", "field", "forest", "hills", "mountain", 0 };

bool home_sector_allowed(const DLString &name)
{
    for (int i = 0; homeSectors[i]; i++)
        if (name == homeSectors[i])
            return true;
    return false;
}

bool home_is_catalog(obj_index_data *pObj)
{
    return pObj && pObj->area && pObj->area->area_file
           && pObj->area->area_file->file_name == HOME_CATALOG_FILE;
}

DLString home_doorstep_refusal(RoomIndexData *pRoom)
{
    if (!pRoom)
        return "no such room";

    if (!pRoom->areaIndex || !IS_SET(pRoom->areaIndex->area_flag, AREA_MANSION))
        return "room " + DLString(pRoom->vnum) + " is not in a suburb";

    if (IS_SET(pRoom->room_flags, ROOM_MANSION))
        return "room " + DLString(pRoom->vnum) + " is a home, not a street";

    if (plot_props(pRoom->props, plotKindCommons))
        return "room " + DLString(pRoom->vnum) + " is a public build, not a street";

    return DLString::emptyString;
}

void home_plots_of(const DLString &owner, std::set<int> &plots)
{
    if (owner.empty())
        return;

    for (auto &r: roomIndexMap) {
        int plot = home_any_plot(r.second->props);
        if (plot > 0 && (home_owner(r.second->props) ^ owner))
            plots.insert(plot);
    }
}

static const char *heldKeys[] = { "heldFrom", "heldBorn", "heldAcct", 0 };

/** A stamped prototype's owner rewritten. An empty one freezes the home and
 *  writes whose it was (held: the heldKeys); revive makes a held one owned
 *  again (an open one stays open). */
static void home_restamp(Json::Value &props, const DLString &owner, bool revive, const Json::Value &held)
{
    Json::Value &m = props["mansion"];

    m["owner"] = owner;
    if (owner.empty()) {
        m["state"] = "held";
        for (int i = 0; heldKeys[i]; i++)
            m[heldKeys[i]] = held[heldKeys[i]];
        return;
    }

    // Owned again: the archive no longer needs to know whose it was.
    for (int i = 0; heldKeys[i]; i++)
        m.removeMember(heldKeys[i]);

    if (revive && prop_string(m["state"]) != "open")
        m["state"] = "owned";
}

/** An object editor commits its whole copy at 'done', props included: an
 *  open copy of a plot object takes the new stamp too, or 'done' would write
 *  the old one back. Rooms are edited in place and need nothing. */
static void home_restamp_open_copies(int plot, const std::set<int> &objs, const DLString &owner,
                                     bool revive, const Json::Value &held)
{
    for (Descriptor *d = descriptor_list; d; d = d->next)
        for (auto &h: d->handle_input) {
            OLCStateObject::Pointer state = h.getDynamicPointer<OLCStateObject>();
            if (state && objs.count(state->obj.vnum) && home_any_plot(state->obj.props) == plot)
                home_restamp(state->obj.props, owner, revive, held);
        }
}

void home_transfer(const std::set<int> &plots, const DLString &from, const DLString &to, bool revive,
                   const DLString &actor, const DLString &profile, const DLString &source,
                   long born, const DLString &account)
{
    DLString fromName = from.empty() ? DLString("nobody") : from;
    DLString what = to.empty() ? DLString("held, owner " + fromName + " gone")
                               : DLString("owner " + fromName + " -> " + to);
    std::set<AreaIndexData *> areas;

    // Props are strings throughout, the creation time too.
    Json::Value held(Json::objectValue);
    held["heldFrom"] = from;
    held["heldBorn"] = DLString(born);
    held["heldAcct"] = account;

    for (int plot: plots) {
        std::set<int> rooms, objs;
        home_plot_rooms(plot, rooms);
        home_plot_objs(plot, objs, true);

        for (int vnum: rooms) {
            RoomIndexData *pRoom = get_room_index(vnum);
            home_restamp(pRoom->props, to, revive, held);
            areas.insert(pRoom->areaIndex);
            olc_journal(actor, profile, source, "room", vnum, "home", what);
        }

        for (int vnum: objs) {
            OBJ_INDEX_DATA *pObj = get_obj_index(vnum);
            home_restamp(pObj->props, to, revive, held);
            if (pObj->area)
                areas.insert(pObj->area);
            olc_journal(actor, profile, source, "obj", vnum, "home", what);
        }

        home_restamp_open_copies(plot, objs, to, revive, held);

        LogStream::sendNotice() << "homes: plot " << plot << " " << what << " (" << source << ")" << endl;
    }

    // A crash before the autosave would hand the home back to the old name.
    home_save_areas(areas);
}

bool home_save_areas(const std::set<AreaIndexData *> &areas, DLString *failed)
{
    bool ok = true;

    for (auto pArea: areas) {
        pArea->changed = true;
        if (!save_xmlarea(pArea->area_file, 0)) {
            LogStream::sendError() << "homes: cannot save " << pArea->area_file->file_name << endl;
            if (failed)
                *failed += (failed->empty() ? "" : " ") + pArea->area_file->file_name;
            ok = false;
        }
    }

    return ok;
}

void home_grant_keys(const std::set<int> &plots, const DLString &owner)
{
    PCMemoryInterface *pci = owner.empty() ? 0 : PCharacterManager::find(owner);
    if (!pci)
        return;

    for (int plot: plots) {
        std::set<int> objs;
        home_plot_objs(plot, objs);

        for (int vnum: objs)
            if (get_obj_index(vnum)->item_type == ITEM_KEY)
                mansion_key_grant(pci, vnum);
    }
}

void home_account_plots(const DLString &account, std::list<std::pair<PCMemoryInterface *, int> > &chars)
{
    if (account.empty())
        return;

    for (auto &name: AccountManager::charsOf(account)) {
        PCMemoryInterface *pci = PCharacterManager::find(name);
        if (pci)
            chars.push_back(std::make_pair(pci, home_plot_of(pci->getName())));
    }
}

DLString home_account_refusal(const DLString &owner, int exceptPlot)
{
    int own = home_plot_of(owner);
    if (own > 0 && own != exceptPlot)
        return owner + " already has a home: plot " + DLString(own);

    std::list<std::pair<PCMemoryInterface *, int> > chars;
    home_account_plots(AccountManager::accountOf(owner), chars);

    for (auto &c: chars)
        if (c.second > 0 && c.second != exceptPlot)
            return "the account of " + owner + " already has a home: plot " + DLString(c.second)
                   + " of " + c.first->getName();

    return DLString::emptyString;
}

DLString home_heir(const DLString &account)
{
    PCMemoryInterface *heir = 0;
    std::list<std::pair<PCMemoryInterface *, int> > chars;

    home_account_plots(account, chars);

    for (auto &c: chars) {
        PCMemoryInterface *pci = c.first;
        if (c.second > 0)
            continue;

        if (!heir || pci->getCreated() < heir->getCreated()
            || (pci->getCreated() == heir->getCreated() && pci->getName() < heir->getName()))
            heir = pci;
    }

    return heir ? heir->getName() : DLString::emptyString;
}

/** The homes of a deleted character go to its account's heir, with the key
 *  right of each door, or freeze with the character's name, creation time
 *  and account written down. */
static void home_owner_deleted(const DLString &name, const DLString &account, long born)
{
    std::set<int> plots;
    home_plots_of(name, plots);
    if (plots.empty())
        return;

    DLString heir = home_heir(account);
    home_transfer(plots, name, heir, false, "engine", "engine", "delete", born, account);
    home_grant_keys(plots, heir);
}

void commons_restamp(const std::set<int> &rooms, const std::set<int> &objs, const Json::Value &fields,
                     const DLString &actor, const DLString &profile, const DLString &source, const DLString &what)
{
    std::set<AreaIndexData *> areas;
    const char *key = plotKindCommons.key;

    for (int vnum: rooms) {
        RoomIndexData *pRoom = get_room_index(vnum);
        if (!pRoom || !plot_props(pRoom->props, plotKindCommons))
            continue;

        for (auto &f: fields.getMemberNames())
            pRoom->props[key][f] = fields[f];
        areas.insert(pRoom->areaIndex);
        olc_journal(actor, profile, source, "room", vnum, "commons", what);
    }

    for (int vnum: objs) {
        OBJ_INDEX_DATA *pObj = get_obj_index(vnum);
        if (!pObj || !plot_props(pObj->props, plotKindCommons))
            continue;

        for (auto &f: fields.getMemberNames())
            pObj->props[key][f] = fields[f];
        if (pObj->area)
            areas.insert(pObj->area);
        olc_journal(actor, profile, source, "obj", vnum, "commons", what);
    }

    for (Descriptor *d = descriptor_list; d; d = d->next)
        for (auto &h: d->handle_input) {
            OLCStateObject::Pointer state = h.getDynamicPointer<OLCStateObject>();
            if (state && objs.count(state->obj.vnum) && plot_props(state->obj.props, plotKindCommons))
                for (auto &f: fields.getMemberNames())
                    state->obj.props[key][f] = fields[f];
        }

    home_save_areas(areas);
}

/** A renamed builder's public builds, in any state, take the new name: the
 *  fence and the credit at approval go by it. */
static void commons_rename(const DLString &oldName, const DLString &newName)
{
    std::set<int> rooms, objs;

    for (auto &r: roomIndexMap) {
        const Json::Value *m = plot_props(r.second->props, plotKindCommons);
        if (m && (prop_string((*m)["owner"]) ^ oldName))
            rooms.insert(r.first);
    }

    for (int h = 0; h < MAX_KEY_HASH; h++)
        for (obj_index_data *pObj = obj_index_hash[h]; pObj; pObj = pObj->next) {
            const Json::Value *m = plot_props(pObj->props, plotKindCommons);
            if (m && (prop_string((*m)["owner"]) ^ oldName))
                objs.insert(pObj->vnum);
        }

    if (rooms.empty() && objs.empty())
        return;

    Json::Value fields(Json::objectValue);
    fields["owner"] = newName;
    DLString what = "builder " + oldName + " -> " + newName;
    commons_restamp(rooms, objs, fields, "engine", "engine", "rename", what);
    LogStream::sendNotice() << "homes: public builds " << what << endl;
}

/** An archived home keeps its stamp in rooms.xml until the restore, so the
 *  owner changes go into meta.json and the restore applies them: a rename
 *  rewrites the owner and the owners list, a delete of the owner leaves it
 *  held, with whose it was (heldFrom, heldBorn, heldAcct). */
static void home_archives_follow(const DLString &oldName, const DLString &newName,
                                 const DLString &account, long born)
{
    std::set<int> plots;
    if (!home_archive_plots(plots))
        home_alarm("Home archive: " + oldName + " not followed",
                   "homes-archive could not be read while " + oldName
                   + (newName.empty() ? DLString(" was deleted") : " was renamed to " + newName)
                   + ": an archive of theirs may still name the old owner in meta.json. Fix it by hand.");

    for (int plot: plots) {
        Json::Value meta;
        DLString what;

        if (!home_archive_meta(plot, meta))
            continue;

        bool isOwner = meta["owner"].isString() && (DLString(meta["owner"].asString()) ^ oldName);

        if (!newName.empty()) {
            if (isOwner) {
                meta["owner"] = newName;
                what = "archived, owner " + oldName + " -> " + newName;
            }

            if (meta["owners"].isArray())
                for (auto &o: meta["owners"])
                    if (o.isObject() && o["name"].isString() && (DLString(o["name"].asString()) ^ oldName)) {
                        o["name"] = newName;
                        what = "archived, owner " + oldName + " -> " + newName;
                    }
        }
        else if (isOwner) {
            // The delete event's name is the lower-case file name, as a held stamp's.
            meta["owner"] = "";
            meta["heldFrom"] = oldName;
            meta["heldBorn"] = DLString(born);
            meta["heldAcct"] = account;
            what = "archived, held, owner " + oldName + " gone";
        }

        if (what.empty())
            continue;

        if (!home_archive_meta_write(plot, meta)) {
            home_alarm("Home archive: plot " + DLString(plot) + " owner not followed",
                       what + ", but meta.json could not be written. Fix it by hand.");
            continue;
        }

        // No OLC journal line: meta.json is no area file, and a journal line
        // no area save follows holds olc-push off that area.
        LogStream::sendNotice() << "homes: plot " << plot << " " << what << endl;
    }
}

/*--------------------------------------------------------------------------
 * Archived homes: the reserved index and the archive files
 *-------------------------------------------------------------------------*/

static IconvMap utf2koi("utf-8", "koi8-u");
static IconvMap koi2utf("koi8-u", "utf-8");

// Plot -> what its archive holds. A plugin reload empties it, and
// initialization reads it back from disk.
static std::map<int, HomeReservation> reservations;

DLString home_archive_root()
{
    return DLDirectory(dreamland->getDbDir(), "homes-archive").getPath();
}

DLString home_archive_dir(int plot)
{
    return home_archive_root() + "/" + DLString(plot);
}

static DLString reserved_file()
{
    return home_archive_root() + "/reserved.json";
}

int home_reserved_room(int vnum)
{
    for (auto &r: reservations)
        if (r.second.rooms.count(vnum))
            return r.first;
    return 0;
}

int home_reserved_obj(int vnum)
{
    for (auto &r: reservations)
        if (r.second.objs.count(vnum))
            return r.first;
    return 0;
}

int home_reserved_door(int room, int door)
{
    if (door < 0)
        return 0;

    for (auto &r: reservations)
        if (r.second.street == room && r.second.door == door)
            return r.first;
    return 0;
}

DLString home_reserved_refusal(int ndx_type, int vnum)
{
    int plot = 0;

    if (ndx_type == OLC_NDX_ROOM)
        plot = home_reserved_room(vnum);
    else if (ndx_type == OLC_NDX_OBJ)
        plot = home_reserved_obj(vnum);

    if (plot <= 0)
        return DLString::emptyString;

    return "reserved by archived home " + DLString(plot);
}

static Json::Value reservation_json(const HomeReservation &r)
{
    Json::Value j(Json::objectValue);

    j["rooms"] = Json::Value(Json::arrayValue);
    for (int vnum: r.rooms)
        j["rooms"].append(vnum);

    j["objs"] = Json::Value(Json::arrayValue);
    for (int vnum: r.objs)
        j["objs"].append(vnum);

    j["street"] = r.street;
    j["dir"] = r.door >= 0 && r.door < DIR_SOMEWHERE ? dirs[r.door].name : "";
    return j;
}

/** The reservation fields of reserved.json or of a meta.json (rooms, objs or
 *  roomVnums, objVnums, street, dir). */
void home_reservation_parse(const Json::Value &j, HomeReservation &r)
{
    // A key lookup on anything but an object throws.
    if (!j.isObject())
        return;

    const Json::Value &rooms = j.isMember("roomVnums") ? j["roomVnums"] : j["rooms"];
    const Json::Value &objs = j.isMember("objVnums") ? j["objVnums"] : j["objs"];

    if (rooms.isArray())
        for (auto &v: rooms)
            if (v.isInt() && v.asInt() > 0)
                r.rooms.insert(v.asInt());

    if (objs.isArray())
        for (auto &v: objs)
            if (v.isInt() && v.asInt() > 0)
                r.objs.insert(v.asInt());

    r.street = j["street"].isInt() ? j["street"].asInt() : 0;
    r.door = j["dir"].isString() ? olc_direction_index(j["dir"].asString()) : -1;
}

static bool reservations_write(const std::map<int, HomeReservation> &all)
{
    Json::Value root(Json::objectValue);

    for (auto &r: all)
        root[DLString(r.first)] = reservation_json(r.second);

    if (!home_make_dir(home_archive_root()))
        return false;

    Json::StyledWriter writer;
    return home_write_durable(reserved_file(), writer.write(root), true);
}

bool home_reserve(int plot, const HomeReservation &r)
{
    std::map<int, HomeReservation> all = reservations;
    all[plot] = r;

    if (!reservations_write(all))
        return false;

    reservations.swap(all);
    return true;
}

bool home_unreserve(int plot)
{
    std::map<int, HomeReservation> all = reservations;
    if (!all.erase(plot))
        return true;

    if (!reservations_write(all))
        return false;

    reservations.swap(all);
    return true;
}

bool home_read_file(const DLString &path, DLString &text)
{
    std::ifstream in(path.c_str(), std::ios::in | std::ios::binary);
    if (!in)
        return false;

    std::ostringstream buf;
    buf << in.rdbuf();
    text = buf.str();
    return !in.bad();
}

void home_reserved_load()
{
    reservations.clear();

    // The archives on disk are the truth, reserved.json the index of them. An
    // archive the index lost (a broken file, a crash between the two writes)
    // is reserved again, or new homes would take its vnums; an entry whose
    // archive was restored or forgotten is let go. A root that can't be read
    // proves nothing gone: the index is then taken as it is.
    std::set<int> plots;
    bool listed = home_archive_plots(plots);

    DLString text;
    Json::Value root;
    Json::Reader reader;
    int added = 0, dropped = 0;

    if (home_read_file(reserved_file(), text) && reader.parse(utf2koi(text), root) && root.isObject()) {
        for (auto &key: root.getMemberNames()) {
            DLString plot(key);
            if (!plot.isNumber() || plot.toInt() <= 0)
                continue;

            if (!listed || plots.count(plot.toInt()))
                home_reservation_parse(root[key], reservations[plot.toInt()]);
            else
                dropped++;
        }
    }
    else if (DLFile(reserved_file()).exist())
        LogStream::sendError() << "homes: " << reserved_file() << " does not parse" << endl;

    for (int plot: plots) {
        // An entry with no rooms is no reservation: meta.json fills it.
        if (reservations.count(plot) && !reservations[plot].rooms.empty())
            continue;

        Json::Value meta;
        if (!home_archive_meta(plot, meta)) {
            LogStream::sendError() << "homes: " << home_archive_dir(plot) << "/meta.json does not parse, plot "
                                   << plot << (reservations.count(plot) ? " keeps an empty reservation" : " is not reserved")
                                   << endl;
            continue;
        }

        HomeReservation r;
        home_reservation_parse(meta, r);
        reservations[plot] = r;
        added++;
    }

    if (listed && (added > 0 || dropped > 0)) {
        LogStream::sendError() << "homes: " << reserved_file() << " had " << added << " archive(s) missing and "
                               << dropped << " gone, rewritten" << endl;
        reservations_write(reservations);
    }

    LogStream::sendNotice() << "homes: " << reservations.size() << " archived home(s) reserved" << endl;
}

bool home_archive_meta(int plot, Json::Value &meta)
{
    DLString text;
    Json::Reader reader;

    if (!home_read_file(home_archive_dir(plot) + "/meta.json", text))
        return false;

    return reader.parse(utf2koi(text), meta) && meta.isObject();
}

bool home_archive_meta_write(int plot, const Json::Value &meta)
{
    Json::StyledWriter writer;
    return home_write_durable(home_archive_dir(plot) + "/meta.json", writer.write(meta), true);
}

bool home_archive_plots(std::set<int> &plots)
{
    DIR *dirp = opendir(home_archive_root().c_str());
    if (!dirp) {
        // No root yet is no archive yet.
        if (errno == ENOENT)
            return true;

        LogStream::sendError() << "homes: cannot read " << home_archive_root() << ": " << strerror(errno) << endl;
        return false;
    }

    bool ok = true;

    for (;;) {
        // readdir answers 0 at the end and on an error alike: errno tells.
        errno = 0;
        struct dirent *dp = readdir(dirp);
        if (!dp) {
            if (errno != 0) {
                LogStream::sendError() << "homes: cannot list " << home_archive_root() << ": " << strerror(errno) << endl;
                ok = false;
            }
            break;
        }

        DLString name(dp->d_name);
        if (!name.isNumber() || name.toInt() <= 0)
            continue;

        DLString metaPath = home_archive_dir(name.toInt()) + "/meta.json";
        struct stat st;

        if (::stat(metaPath.c_str(), &st) == 0)
            plots.insert(name.toInt());
        else if (errno != ENOENT) {
            LogStream::sendError() << "homes: cannot stat " << metaPath << ": " << strerror(errno) << endl;
            ok = false;
        }
    }

    closedir(dirp);
    return ok;
}

void home_alarm(const DLString &subject, const DLString &text)
{
    LogStream::sendError() << "homes: " << subject << ": " << text << endl;
    send_admin_alert(subject, text);
}

bool home_reservation(int plot, HomeReservation &r)
{
    auto it = reservations.find(plot);
    if (it == reservations.end())
        return false;

    r = it->second;
    return true;
}

bool home_sync_dir(const DLString &path)
{
    int fd = ::open(path.c_str(), O_RDONLY | O_DIRECTORY);
    if (fd < 0)
        return false;

    bool ok = ::fsync(fd) == 0;
    ::close(fd);
    return ok;
}

bool home_make_dir(const DLString &path)
{
    if (::mkdir(path.c_str(), 0775) != 0 && errno != EEXIST) {
        LogStream::sendError() << "homes: cannot make " << path << ": " << strerror(errno) << endl;
        return false;
    }

    return DLFile(path).isDirectory();
}

bool home_write_durable(const DLString &path, const DLString &text, bool utf8)
{
    std::string data = utf8 ? koi2utf(text) : std::string(text);
    DLString tmp = path + ".tmp";
    bool ok = true;

    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0664);
    if (fd < 0) {
        LogStream::sendError() << "homes: cannot write " << tmp << ": " << strerror(errno) << endl;
        return false;
    }

    const char *p = data.data();
    size_t left = data.size();

    // A short write is retried from where it stopped; no progress at all is
    // a failure, never a spin.
    while (left > 0) {
        ssize_t n = ::write(fd, p, left);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            ok = false;
            break;
        }
        p += n;
        left -= n;
    }

    ok = ok && ::fsync(fd) == 0;
    ok = ::close(fd) == 0 && ok;

    if (!ok || ::rename(tmp.c_str(), path.c_str()) != 0) {
        LogStream::sendError() << "homes: cannot write " << path << ": " << strerror(errno) << endl;
        ::unlink(tmp.c_str());
        return false;
    }

    DLString::size_type slash = path.rfind('/');
    return slash == DLString::npos || home_sync_dir(DLString(path.substr(0, slash)));
}

void HomeReservedIndex::initialization()
{
    home_reserved_load();
}

void HomeReservedIndex::destruction()
{
}

void HomeArchiveBootCheck::run()
{
    // A round-trip run is a test boot: it shuts down this tick, nobody to tell.
    if (DLScheduler::getThis()->getCurrentTick() != 0 || dreamland->hasOption(DL_ROUNDTRIP))
        return;

    std::set<int> plots;
    StringList found;

    if (!home_archive_plots(plots))
        found.push_back(home_archive_root() + " can't be read in full, see the game log");

    for (int plot: plots) {
        Json::Value meta;
        if (!home_archive_meta(plot, meta)) {
            found.push_back("plot " + DLString(plot) + ": meta.json does not parse");
            continue;
        }

        DLString state = meta["state"].isString() ? DLString(meta["state"].asString()) : DLString("?");
        if (state != "archived") {
            found.push_back("plot " + DLString(plot) + " is " + state
                            + (meta["partial"].isString() ? ": " + DLString(meta["partial"].asString()) : DLString()));
            continue;
        }

        HomeReservation r;
        home_reservation_parse(meta, r);
        for (int vnum: r.rooms)
            if (get_room_index(vnum)) {
                found.push_back("plot " + DLString(plot) + " is archived but its room " + DLString(vnum)
                                + " is in the world");
                break;
            }
    }

    if (found.empty())
        return;

    home_alarm("Home archive check at boot",
               "archived homes that need a hand: " + found.join("; ")
               + ". Restore refuses a partial archive; forget drops it once the world is right.");
}

int HomeArchiveBootCheck::getPriority() const
{
    // After the areas load (SCDP_BOOT + 5, + 6): the rooms must be there.
    return SCDP_BOOT + 9;
}

void HomeOwnerFollower::initialization()
{
    eventBus->subscribe(typeid(CharRenamedEvent), Pointer(this));
    eventBus->subscribe(typeid(CharDeletedEvent), Pointer(this));
}

void HomeOwnerFollower::destruction()
{
    eventBus->unsubscribe(typeid(CharRenamedEvent), Pointer(this));
    eventBus->unsubscribe(typeid(CharDeletedEvent), Pointer(this));
}

void HomeOwnerFollower::handleEvent(const type_index &eventType, const Event &event) const
{
    // Runs inside the delete or the rename: whatever goes wrong here must
    // not stop the rest of it.
    try {
        if (eventType == typeid(CharRenamedEvent)) {
            const CharRenamedEvent &e = static_cast<const CharRenamedEvent &>(event);
            std::set<int> plots;

            // The profile keeps its attributes, the key right among them.
            home_plots_of(e.oldName, plots);
            if (!plots.empty())
                home_transfer(plots, e.oldName, e.newName, false, "engine", "engine", "rename");

            commons_rename(e.oldName, e.newName);
            home_archives_follow(e.oldName, e.newName, DLString::emptyString, 0);
        }
        else if (eventType == typeid(CharDeletedEvent)) {
            const CharDeletedEvent &e = static_cast<const CharDeletedEvent &>(event);
            home_owner_deleted(e.name, e.account, e.born);
            home_archives_follow(e.name, DLString::emptyString, e.account, e.born);
        }
    } catch (const std::exception &ex) {
        LogStream::sendError() << "homes: owner change failed: " << ex.what() << endl;
    }
}
