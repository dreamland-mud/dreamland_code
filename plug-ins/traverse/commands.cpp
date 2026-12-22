/* $Id: cfind.cpp,v 1.1.2.2.6.5 2014-09-19 11:50:42 rufina Exp $
 *
 * ruffina, 2004
 */

#include "commandtemplate.h"
#include "roomtraverse.h"

#include "roomutils.h"
#include "loadsave.h"
#include "merc.h"
#include "act.h"
#include "def.h"
#include "l10n.h"

struct FindComplete {
    
    typedef NodesEntry<RoomTraverseTraits> MyNodesEntry;
    
    FindComplete( Room *t, RoomTraverseResult &r ) 
            : target( t ), result( r )
    { 
    }

    inline bool operator () ( const MyNodesEntry *const head, bool last ) 
    {
        if (head->node != target)
            return false;
        
        for (const MyNodesEntry *i = head; i->prev; i = i->prev) {
            Road road = i->hook;
            
            result.push_front( road );
        }

        return true;
    }
    
    Room *target;
    RoomTraverseResult &result;
};


/*--------------------------------------------------------------------------
 * 'find' command for immortals, finds paths without any checks
 *--------------------------------------------------------------------------*/

struct GoDoorAlways
{
    inline bool operator () ( Room *r, EXIT_DATA * a ) const
    {
        return true;
    }
};
struct GoEExitAlways
{
    inline bool operator () ( Room *r, EXTRA_EXIT_DATA * a ) const
    {
        return true;
    }
};
struct GoPortalAlways
{
    inline bool operator () ( Room *r, Object * a ) const
    {
        return true;
    }
};

typedef RoomRoadsIterator<GoDoorAlways, GoEExitAlways, GoPortalAlways> NoFailHookIterator; 

#define ROOM_VNUM_MSM 3014

CMDRUN( find )
{
    ostringstream ostr;
    int target;
    Room *toRoom;
    RoomTraverseResult elements;
    GoDoorAlways goDoor; GoEExitAlways goEExit; GoPortalAlways goPortal;    
    NoFailHookIterator iter(goDoor, goEExit, goPortal);
    int radius = 10000;
    Room *msm = ch->in_room;

    try {
        target = constArguments.toInt( );
        if (target <= 0)
            return;
    } catch (const ExceptionBadType &e) {
        ch->pecho("Usage: find <room vnum>");
        return;
    }
    
    if (!(toRoom = get_room_instance( target )))
        return;
    
    for (auto &r: roomInstances)
        REMOVE_BIT(r->room_flags, ROOM_MARKER);
    
    FindComplete complete( toRoom, elements );
    room_traverse<NoFailHookIterator>( msm, iter, complete, radius );

    ostr << "Found path: ";
    make_speedwalk( elements, ostr, viewerLang(ch) );
    ostr << endl;
    
    ch->send_to( ostr );
}

/*--------------------------------------------------------------------------
 * 'path' command to construct speedwalks in the same area
 *--------------------------------------------------------------------------*/

// A functor to check if we can traverse further through this door. Only allow doors
// leading to the same area and where character is allowed to enter.
struct GoDoorSameArea
{
    GoDoorSameArea(Character *ch) {
        this->ch = ch;
        this->area = ch->in_room->area;
    }
    inline bool operator () (Room *r, EXIT_DATA * exit) const
    {
        Room *to_room = exit->u1.to_room;
        return to_room 
                && to_room->area == area 
                && ch->canEnter(to_room) 
                && !RoomUtils::isRandom(r);
    }

    Character *ch;
    Area *area;
};

// A functor to check if we can traverse further through this extra exit. Only
// allow exits leading within same area.
struct GoEExitSameArea
{
    GoEExitSameArea(Character *ch) {
        this->ch = ch;
        this->area = ch->in_room->area;
    }

    inline bool operator () (Room *r, EXTRA_EXIT_DATA *eexit) const
    {
        Room *to_room = eexit->u1.to_room;
        return to_room && to_room->area == area && ch->canEnter(to_room);
    }

    Character *ch;
    Area *area;
};

// A functor to check if we can traverse further through this portal on the floor.
// Only allow portals leading to the same area. Exclude random portals. 
struct GoPortalSameArea
{
    GoPortalSameArea(Character *ch) {
        this->ch = ch;
        this->area = ch->in_room->area;
    }

    inline bool operator () (Room *r, Object *portal) const
    {
        if (IS_SET(portal->value2(), GATE_RANDOM|GATE_BUGGY))
            return false;

        Room *to_room = get_room_instance(portal->value3(), r);
        return to_room && to_room->area == area && ch->canEnter(to_room);
    }

    Character *ch;
    Area *area;
};

typedef RoomRoadsIterator<GoDoorSameArea, GoEExitSameArea, GoPortalSameArea> SameAreaHookIterator; 

// Never stops the traverse: records how many steps away each room is.
struct DistanceComplete
{
    typedef NodesEntry<RoomTraverseTraits> MyNodesEntry;

    DistanceComplete(std::map<Room *, int> &d) : distances(d)
    {
    }

    inline bool operator () (const MyNodesEntry *const head, bool last)
    {
        // The start room is not marked, so the traverse meets it again from its
        // neighbours: the first visit is the nearest one, keep that.
        distances.emplace(head->node, head->generation);
        return false;
    }

    std::map<Room *, int> &distances;
};

void area_distances(Character *ch, std::map<Room *, int> &distances)
{
    GoDoorSameArea goDoor(ch); GoEExitSameArea goEExit(ch); GoPortalSameArea goPortal(ch);
    SameAreaHookIterator iter(goDoor, goEExit, goPortal);
    DistanceComplete complete(distances);

    room_traverse<SameAreaHookIterator>(ch->in_room, iter, complete, 10000);
}

CMDRUN( path )
{
    DLString roomName = constArguments;
    list<Room *> targets;
    Area *myArea = ch->in_room->area;
    unsigned int maxTargets = 5;
    unsigned int matches = 0;

    if (roomName.empty() || DLString(constArguments).getOneArgument().empty()) {
        ch->pecho(_("Укажи название местности, куда нужно проложить путь."));
        return;
    }

    if (IS_SET(myArea->area_flag, AREA_CLAN|AREA_DUNGEON|AREA_MANSION|AREA_WIZLOCK|AREA_SYSTEM)) {
        ch->pecho(_("К сожалению, в этой зоне проложить путь не получится."));
        return;
    }

    if (eyes_blinded(ch)) {
        ch->pecho(_("Ты не сможешь проложить путь, если даже не видишь, где сейчас находишься."));
        return;
    }

    // A room vnum is an exact, unambiguous target, which is what the clickable
    // room names in 'where' output send. Nothing is revealed by it: the web
    // mapper already ships every room's vnum, name and description as a public
    // static file. Not DLString::isNumber(), which accepts a leading minus.
    DLString vnumArg = roomName;
    vnumArg.stripWhiteSpace();

    // Length-bounded before conversion, not just charset-bounded: toInt() throws
    // on overflow and nothing between here and main() catches it, so an
    // unbounded 'path 9999999999' from any player would take the game down.
    // Seven digits clears every vnum the game has by two orders of magnitude.
    //
    // A digit-led WORD can legitimately belong to a room name ("Floor 1",
    // "3й Дом"), but a whole argument of nothing but digits never does, so the
    // name search below loses nothing. That stops being true if some future area
    // ever pairs a bare-number room name with a colliding vnum.
    if (!vnumArg.empty() && vnumArg.length() <= 7
            && vnumArg.find_first_not_of("0123456789") == DLString::npos) {
        // As seen from here: inside a private copy the copy's own room.
        Room *room = get_room_instance(vnumArg.toInt(), ch->in_room);

        // A vnum outside this area falls through to the name search below, which
        // finds nothing and prints the ordinary 'no such place here' message.
        if (room && room->area == myArea) {
            targets.push_back(room);
            matches = 1;
        }
    }

    // Match against every language's room name, the way mob and object
    // keywords already match: the player may know the place by its English,
    // Russian or Ukrainian name, and typing the one they can see on screen has
    // to work. 'path The Road to the Harbour' used to find nothing at all.
    if (targets.empty())
        for (auto &r: myArea->rooms)
            for (int l = LANG_MIN; l < LANG_MAX; l++)
                if (is_name(roomName.c_str(), r.second->getName((lang_t)l))) {
                    matches++;
                    if (targets.size() < maxTargets)
                        targets.push_back(r.second);
                    break;
                }

    if (targets.empty()) {
        ch->pecho(_("Не могу найти местность с названием '{W%s{x' в зоне {c%s{x."),
                  roomName.c_str(), ch->in_room->areaName(viewerLang(ch)).c_str());
        return;
    }

    if (targets.size() == 1 && targets.front() == ch->in_room) {
        ch->pecho(_("Но ты уже здесь!"));
        return;
    }

    // Limit BFS radius to a number of steps, normally enough to traverse even a very big area.
    int radius = 10000;

    // Define iterator to navigate from room to room during the traverse.
    GoDoorSameArea goDoor(ch); GoEExitSameArea goEExit(ch); GoPortalSameArea goPortal(ch);
    SameAreaHookIterator iter(goDoor, goEExit, goPortal);

    // Display results for the first N matches, warn about the rest.
    ostringstream buf;
    bool foundPath = false;
    for (Room *target: targets) {
        RoomTraverseResult elements;
        FindComplete complete(target, elements);
        room_traverse<SameAreaHookIterator>(ch->in_room, iter, complete, radius);

        buf << "    '{W" << target->getName(viewerLang(ch)) << "{w'";

        if (elements.empty()) {
            if (ch->in_room == target)
                buf << fmt(ch, _(": ты уже здесь!")) << endl;
            else if (!target->isCommon())
                buf << fmt(ch, _(": ты не сможешь сюда войти")) << endl;
            else
                buf << fmt(ch, _(": путь искажен Хаосом")) << endl;
            continue;
        }
 
        buf << ": ";
        make_speedwalk(elements, buf, viewerLang(ch));
        buf << endl;
        foundPath = true;
    }

    if (foundPath)
        ch->pecho(_("Найдены такие местности в зоне {c%s{x:"), ch->in_room->areaName(viewerLang(ch)).c_str());
    else
        ch->pecho(_("Не удалось проложить путь ни к одной из местностей:"));

    ch->send_to(buf);

    if (foundPath)
        ch->pecho(_("Не забывай, что на пути могут встретиться запертые или потайные выходы.")); 

    if (matches > targets.size())
        ch->pecho(_("Всего нашл%1$Iась|ись|ось {Y%1$d{x подходящ%1$Iая|ие|их местност%1$Iь|и|ей. Уточни название, чтобы увидеть остальные."),
                  matches);
}

