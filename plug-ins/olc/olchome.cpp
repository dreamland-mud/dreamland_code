/*
 * Player homes (OLC phase 5): see olchome.h.
 */
#include <list>
#include "olchome.h"
#include "redit.h"
#include "directions.h"
#include "room.h"
#include "area.h"
#include "objectfactory.h"
#include "merc.h"
#include "def.h"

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

int home_plot(const Json::Value &props)
{
    const Json::Value *m = home_props(props);
    if (!m)
        return 0;

    DLString blueprint = prop_string((*m)["blueprint"]);
    if (blueprint.empty() || blueprint == "legacy")
        return 0;

    DLString state = prop_string((*m)["state"]);
    if (state != "owned" && state != "open")
        return 0;

    DLString plot = prop_string((*m)["plot"]);
    if (!plot.isNumber())
        return 0;

    int vnum = plot.toInt();
    return vnum > 0 ? vnum : 0;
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

    for (auto &r: roomIndexMap) {
        int plot = home_plot(r.second->props);
        if (plot > 0 && home_owner(r.second->props) ^ owner)
            return plot;
    }

    return 0;
}

void home_plot_rooms(int plot, std::set<int> &rooms)
{
    for (auto &r: roomIndexMap)
        if (home_plot(r.second->props) == plot)
            rooms.insert(r.first);
}

void home_plot_objs(int plot, std::set<int> &objs)
{
    for (int h = 0; h < MAX_KEY_HASH; h++)
        for (obj_index_data *pObj = obj_index_hash[h]; pObj; pObj = pObj->next)
            if (home_plot(pObj->props) == plot)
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

static const char *homeSectors[] = { "inside", "city", "field", "forest", "hills", 0 };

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

bool home_reachable_without(int plot, int from, int door)
{
    std::set<int> rooms;
    home_plot_rooms(plot, rooms);

    if (!rooms.count(plot))
        return false;

    // The exit taken away and, when it leads back, the one opposite it.
    int back = 0;
    RoomIndexData *pFrom = get_room_index(from);
    if (pFrom && pFrom->exit[door])
        back = pFrom->exit[door]->u1.vnum;

    std::set<int> seen;
    std::list<int> queue;
    seen.insert(plot);
    queue.push_back(plot);

    while (!queue.empty()) {
        int vnum = queue.front();
        queue.pop_front();

        RoomIndexData *pRoom = get_room_index(vnum);
        if (!pRoom)
            continue;

        for (int d = 0; d < DIR_SOMEWHERE; d++) {
            EXIT_DATA *pexit = pRoom->exit[d];
            if (!pexit)
                continue;

            int target = pexit->u1.vnum;
            if (vnum == from && d == door)
                continue;
            if (vnum == back && d == dirs[door].rev && target == from)
                continue;
            if (!rooms.count(target) || !seen.insert(target).second)
                continue;

            queue.push_back(target);
        }
    }

    return seen.size() == rooms.size();
}
