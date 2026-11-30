/* $Id: update.h,v 1.1.2.1 2007/09/11 00:03:42 rufina Exp $
 * 
 * ruffina, 2004
 */
/***************************************************************************
 * Все права на этот код 'Dream Land' пренадлежат Igor {Leo} и Olga {Varda}*
 * Некоторую помощь в написании этого кода, а также своими идеями помогали:*
 *    Igor S. Petrenko     {NoFate, Demogorgon}                            *
 *    Koval Nazar          {Nazar, Redrum}                                 *
 *    Doropey Vladimir     {Reorx}                                         *
 *    Kulgeyko Denis       {Burzum}                                        *
 *    Andreyanov Aleksandr {Manwe}                                         *
 *    и все остальные, кто советовал и играл в этот MUD                    *
 ***************************************************************************/
#ifndef UPDATE_H
#define UPDATE_H

#include <list>
#include <map>
#include "dlstring.h"

class PCharacter;
class Object;

/** Owner name -> IDs of the items one sweep pass sent to the office. */
typedef std::map<DLString, std::list<long long> > LostFoundMoves;

bool lost_and_found_sweep( Object *, LostFoundMoves & );
void lost_and_found_notify( const LostFoundMoves & );

void update_handler( );
void char_update( );
void room_update( );
void obj_update( );
void mobile_update( );
void track_update( );
void player_update( );
void ambience_update( );

#endif
