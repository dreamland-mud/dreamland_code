/* $Id$
 *
 * ruffina, 2004
 */
#ifndef __MOVE_UTILS_H__
#define __MOVE_UTILS_H__

#include <stdio.h>

#include "multimessage.h"

class Character;
class Room;
struct extra_exit_data;
class Object;

int  move_char( Character *ch, int door, const char *argument = NULL );
int  move_char( Character *ch, struct extra_exit_data *peexit, const char *argument = NULL );
int  move_char( Character *ch, Object *portal );
int  move_char_flee( Character *ch, int door );
int  move_char_flee( Character *ch, struct extra_exit_data *peexit );

/** The portal or extra exit a room footprint went through, if still in room. */
Object * trail_portal( Room *room, long long id );
struct extra_exit_data * trail_eexit( Room *room, struct extra_exit_data *eexit );

/** Trackers (rangers, mawgs by race) sniff out who left the room recently.
 *  True if a line was printed. fManual: the player typed smell, so the
 *  skill may grow; the sniff on every step (config autotrack) never trains it. */
bool smell_tracks( Character *ch, bool fManual );

void transfer_char( Character *ch, Character *actor, Room *to_room,
                    const char *msgRoomLeave = NULL, const char *msgSelfLeave = NULL,
                    const char *msgRoomEnter = NULL, const char *msgSelfEnter = NULL );

// Trilingual transfer: leave/self/enter lines as MultiMessages, resolved per
// viewer. First three required -- keeps the message-less 3-arg calls on the
// const-char* overload above with no ambiguity.
void transfer_char( Character *ch, Character *actor, Room *to_room,
                    const MultiMessage &msgRoomLeave, const MultiMessage &msgSelfLeave,
                    const MultiMessage &msgRoomEnter, const MultiMessage &msgSelfEnter = MultiMessage() );


Room * get_random_room( Character *ch );
Room * get_random_room_vanish( Character *ch );

bool is_flying( Character *ch );
bool can_fly( Character *ch );

#endif
