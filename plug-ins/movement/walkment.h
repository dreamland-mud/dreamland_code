/* $Id$
 *
 * ruffina, 2004
 */
#ifndef __WALKMENT_H__
#define __WALKMENT_H__

#include "dlstring.h"
#include "movement.h"

class Object;

enum {
    RC_MOVE_CLOSED = 50,
    RC_MOVE_AIR,
    RC_MOVE_WATER,
    RC_MOVE_UNDERWATER,
    RC_MOVE_OUTWATER,
    RC_MOVE_FIGHTING,
    RC_MOVE_RESTING,
    RC_MOVE_WEB,
    RC_MOVE_LAWZONE,
    RC_MOVE_EXPLAINED, // the refusing check already told the walker and its master why
};

class Walkment : public Movement {
public:
    Walkment( Character * );
    
protected:
    virtual bool moveAtomic( );
    virtual bool canLeave( Character * );
    virtual bool canLeaveMaster( Character * );
    virtual void setWaitstate( );

    virtual bool canControlHorse( );
    
    virtual bool canMove( Character * );
    virtual bool checkPosition( Character * );
    virtual bool checkPositionHorse( );
    virtual bool checkPositionRider( );
    virtual bool checkPositionWalkman( );
    virtual bool checkCyclicRooms( Character * );
    virtual bool checkTrap( Character * );
    virtual bool checkVisibility( Character * );
    virtual bool checkLawzone( Character * );
    virtual bool checkClosedDoor( Character * ) = 0;
    virtual int getDoorStatus(Character *) = 0;
    virtual bool checkRoomCapacity( Character * );
    virtual bool checkGuild( Character * );
    virtual bool checkSafe( Character * );
    virtual bool checkAir( Character * );
    virtual bool checkWater( Character * );
    bool checkDeepWater( Character * );
    void askWaterVerdict( );
    void msgDeepWater( Character * );
    // A player without gills may dive after repeating the move; a run never dives.
    virtual bool canRiskDrowning( Character * );
    bool confirmDrowning( Character * );
    virtual bool checkMovepoints( Character * );

    virtual bool tryMove( Character * );
    virtual bool applyWeb( Character * );
    virtual bool applyCamouflage( Character * );
    virtual bool applyMovepoints( Character * );

    virtual  int getMoveCost( Character * ) = 0;

    virtual void moveFollowers( Character * );
    virtual int moveOneFollower( Character *, Character * ) = 0;
    
    bool autoDismount( Character * );
    void visualize( Character * );

    virtual bool canHear( Character *, Character * );


    bool silence;
    // First groupmate or charmed follower who was standing next to the walker
    // and did not make it this step; a run stops on it. Valid only during
    // this movement.
    Character *leftBehind;
    // How the party gets across water, for the C++ default: a rider on the
    // mount, a pet in its master's boat, anyone else on their own means.
    Object *boat;
    bool partyFlies;
    bool partySwims;
    // The Fenia deep-water verdict of this step (checkDeepWater): asked once
    // per room stepped into, for the player walking (flee tests every exit
    // with one Walkment). The toll is charged to that player, never on flee.
    enum { WATER_UNASKED, WATER_DEFAULT, WATER_PASS, WATER_REFUSED };
    int waterVerdict;
    Room *waterRoom;
    int waterToll;
    // The toll may not take the player's move below waterFloor: the step is
    // refused with waterTired instead. Flee is never refused.
    int waterFloor;
    DLString waterTired;
    // Violence pulses of wait added after a step that paid the toll.
    int waterWait;
    DLString waterReason;
    // The verdict's means on a pass (.tmp.sea.means): "boat", "ship",
    // "passenger-boat", "passenger-ship" name a harbour hull.
    DLString waterMeans;
    // This step is a confirmed dive without gills.
    bool fDrownConfirmed;
};


#endif
