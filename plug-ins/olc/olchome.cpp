/*
 * Player homes (OLC phase 5): see olchome.h.
 */
#include "olchome.h"
#include "olcops.h"
#include "redit.h"
#include "oedit.h"
#include "descriptor.h"
#include "room.h"
#include "area.h"
#include "objectfactory.h"
#include "pcharactermanager.h"
#include "pcmemoryinterface.h"
#include "accountmanager.h"
#include "charevents.h"
#include "mkey.h"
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

const Json::Value *home_props(const Json::Value &props)
{
    if (!props.isObject() || !props.isMember("mansion"))
        return 0;

    const Json::Value &m = props["mansion"];
    return m.isObject() ? &m : 0;
}

int home_any_plot(const Json::Value &props)
{
    const Json::Value *m = home_props(props);
    if (!m)
        return 0;

    DLString blueprint = prop_string((*m)["blueprint"]);
    if (blueprint.empty() || blueprint == "legacy")
        return 0;

    DLString plot = prop_string((*m)["plot"]);
    if (!plot.isNumber())
        return 0;

    int vnum = plot.toInt();
    return vnum > 0 ? vnum : 0;
}

int home_plot(const Json::Value &props)
{
    int plot = home_any_plot(props);
    if (plot == 0)
        return 0;

    DLString state = prop_string((*home_props(props))["state"]);
    if (state != "owned" && state != "open")
        return 0;

    return plot;
}

DLString home_owner(const Json::Value &props)
{
    const Json::Value *m = home_props(props);
    return m ? prop_string((*m)["owner"]) : DLString::emptyString;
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
            if ((withDeleted || !IS_SET(pObj->extra_flags, ITEM_DELETED))
                && home_any_plot(pObj->props) == plot)
                objs.insert(pObj->vnum);
}

void home_stamp(Json::Value &props, const DLString &owner, int plot, const DLString &blueprint)
{
    if (!props.isObject())
        props = Json::Value(Json::objectValue);

    Json::Value &m = props["mansion"];
    if (!m.isObject())
        m = Json::Value(Json::objectValue);

    m["owner"] = owner;
    m["plot"] = DLString(plot);
    m["blueprint"] = blueprint;
    m["state"] = "owned";
}

bool home_room_derive(RoomIndexData *pRoom)
{
    int flags = pRoom->room_flags;

    SET_BIT(flags, ROOM_MANSION | ROOM_NO_VANISH | ROOM_NOSUMMON | ROOM_NOQUIT);
    REMOVE_BIT(flags, ROOM_SAFE);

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

/** A stamped prototype's owner rewritten. An empty one freezes the home;
 *  revive makes a held one owned again (an open one stays open). */
static void home_restamp(Json::Value &props, const DLString &owner, bool revive)
{
    Json::Value &m = props["mansion"];

    m["owner"] = owner;
    if (owner.empty())
        m["state"] = "held";
    else if (revive && prop_string(m["state"]) != "open")
        m["state"] = "owned";
}

/** An object editor commits its whole copy at 'done', props included: an
 *  open copy of a plot object takes the new stamp too, or 'done' would write
 *  the old one back. Rooms are edited in place and need nothing. */
static void home_restamp_open_copies(int plot, const std::set<int> &objs, const DLString &owner,
                                     bool revive)
{
    for (Descriptor *d = descriptor_list; d; d = d->next)
        for (auto &h: d->handle_input) {
            OLCStateObject::Pointer state = h.getDynamicPointer<OLCStateObject>();
            if (state && objs.count(state->obj.vnum) && home_any_plot(state->obj.props) == plot)
                home_restamp(state->obj.props, owner, revive);
        }
}

void home_transfer(const std::set<int> &plots, const DLString &from, const DLString &to, bool revive,
                   const DLString &actor, const DLString &profile, const DLString &source)
{
    DLString fromName = from.empty() ? DLString("nobody") : from;
    DLString what = to.empty() ? DLString("held, owner " + fromName + " gone")
                               : DLString("owner " + fromName + " -> " + to);
    std::set<AreaIndexData *> areas;

    for (int plot: plots) {
        std::set<int> rooms, objs;
        home_plot_rooms(plot, rooms);
        home_plot_objs(plot, objs, true);

        for (int vnum: rooms) {
            RoomIndexData *pRoom = get_room_index(vnum);
            home_restamp(pRoom->props, to, revive);
            areas.insert(pRoom->areaIndex);
            olc_journal(actor, profile, source, "room", vnum, "home", what);
        }

        for (int vnum: objs) {
            OBJ_INDEX_DATA *pObj = get_obj_index(vnum);
            home_restamp(pObj->props, to, revive);
            if (pObj->area)
                areas.insert(pObj->area);
            olc_journal(actor, profile, source, "obj", vnum, "home", what);
        }

        home_restamp_open_copies(plot, objs, to, revive);

        LogStream::sendNotice() << "homes: plot " << plot << " " << what << " (" << source << ")" << endl;
    }

    // Saved now, not at the next autosave: a crash in between would hand the
    // home back to the old name at boot. A failed save stays marked changed,
    // so the minute autosave tries again.
    for (auto pArea: areas) {
        pArea->changed = true;
        if (!save_xmlarea(pArea->area_file, 0))
            LogStream::sendError() << "homes: cannot save " << pArea->area_file->file_name << endl;
    }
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
 *  right of each door, or freeze. */
static void home_owner_deleted(const DLString &name, const DLString &account)
{
    std::set<int> plots;
    home_plots_of(name, plots);
    if (plots.empty())
        return;

    DLString heir = home_heir(account);
    home_transfer(plots, name, heir, false, "engine", "engine", "delete");
    home_grant_keys(plots, heir);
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
        }
        else if (eventType == typeid(CharDeletedEvent)) {
            const CharDeletedEvent &e = static_cast<const CharDeletedEvent &>(event);
            home_owner_deleted(e.name, e.account);
        }
    } catch (const std::exception &ex) {
        LogStream::sendError() << "homes: owner change failed: " << ex.what() << endl;
    }
}
