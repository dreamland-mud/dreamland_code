/* $Id$
 *
 * ruffina, 2004
 */
#ifndef __TERRAINS_H__
#define __TERRAINS_H__

class Object;
class Character;
class Room;

struct terrain_t {
    int sector;
    int move;
    int wait;
    const char * hit;
    const char * fall;
    const char * where;
    const char * whereEn;
    const char * whereUa;
};

extern const struct terrain_t terrains [];

// Surface of a room: the sector row, or an area-specific override (ship decks).
const terrain_t & room_terrain( Room *room );

Object * boat_object_find( Character *ch );

// The plain C++ water rules: NPCs, underwater, and a player whose Fenia
// deep-water verdict (.tmp.sea.verdict, Walkment::checkDeepWater) failed.
// Immortals, mirror images and ghosts count as flying and swimming.
bool water_flies( Character *ch );
bool water_swims( Character *ch );
// Held up on deep water: flight, swimming or a carried boat.
bool water_afloat( Character *ch );

#endif
