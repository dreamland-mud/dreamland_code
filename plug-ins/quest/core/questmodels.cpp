/* $Id$
 *
 * ruffina, 2004
 */
#include "questmodels.h"
#include "questmodels-impl.h"
#include "questscenario.h"

#include "skillreference.h"
#include "skill.h"
#include "mobilebehaviormanager.h"
#include "objectbehaviormanager.h"
#include "behavior.h"
#include "occupations.h"
#include "player_utils.h"
#include "pcharacter.h"
#include "fight_extract.h"
#include "save.h"
#include "merc.h"
#include "def.h"
#include "roomtraverse.h"
#include "directions.h"

GSN(detect_hide);
GSN(detect_invis);
GSN(truesight);
GSN(acute_vision);
GSN(improved_detect);

BHV(cutthroat);
BHV(trap);
BHV(deathtrap);

// Check if room has at least one normal exit leading somewhere.
static bool room_has_exits(Room *room)
{
    for (int door = 0; door < DIR_SOMEWHERE; door++)
        if (direction_target(room, door) != NULL)
            return true;

    return false;
}

/*--------------------------------------------------------------------
 * RoomQuestModel 
 *--------------------------------------------------------------------*/
bool RoomQuestModel::mobileCanAggress(PCharacter *pch, NPCharacter *mob)
{
    if (IS_SET(mob->act, ACT_AGGRESSIVE))
        if (mob->getModifyLevel() >= pch->getModifyLevel() - 5)
            return true;

    if (IS_SET(mob->act, ACT_VAMPIRE))
        if (mob->getModifyLevel() >= pch->getModifyLevel() - 8)
            return true;

    if (IS_AFFECTED( mob, AFF_BLOODTHIRST ))
        return true;

    if (mob->pIndexData->behaviors.isSet(bhv_cutthroat))
        return true;

    return false;
}

bool RoomQuestModel::checkRoom( PCharacter *ch, Room *room ) 
{
    if (IS_SET(room->room_flags, ROOM_SOLITARY|ROOM_PRIVATE|ROOM_NO_QUEST|ROOM_MANSION ))
        return false;
    
    if (IS_SET( room->area->area_flag, AREA_NOQUEST ))
        return false;
    
    if (!room->isCommon( ))
        return false;

    // Targets must be reachable on foot; a trap would drop or kill the questor on arrival.
    switch (room->getSectorType( )) {
    case SECT_WATER_NOSWIM:
    case SECT_UNDERWATER:
    case SECT_AIR:
        return false;
    default:
        break;
    }

    if (room->pIndexData->behaviors.isSet(bhv_trap)
        || room->pIndexData->behaviors.isSet(bhv_deathtrap))
        return false;

    return true;
}

bool RoomQuestModel::checkRoomClient( PCharacter *pch, Room *room ) 
{
    if (room->areaIndex()->low_range > pch->getModifyLevel( ))
        return false;

    if (!checkRoom( pch, room ))
        return false;

    if (!room_has_exits(room)) 
        return false;

    // No aggressive mobs standing nearby the client.
    for (Character *rch = room->people; rch; rch = rch->next_in_room)
        if (rch->is_npc() && mobileCanAggress(pch, rch->getNPC()))
            return false; 
    return true;
}

bool RoomQuestModel::checkRoomVictim( PCharacter *pch, Room *room, NPCharacter *victim ) 
{
    if (IS_SET( room->room_flags, ROOM_SAFE|ROOM_NO_DAMAGE ))
        return false;

    if (!checkRoom( pch, room ))
        return false;

    if (victimNeedsExits( ) && !room_has_exits(room)) 
        return false;

    // No additional aggrs in victim room for newbie.    
    if (victim) {
        bool hasOtherAggrs = false;
        for (Character *rch = room->people; rch; rch = rch->next_in_room)
            if (rch != victim && rch->is_npc() && mobileCanAggress(pch, rch->getNPC())) {
                hasOtherAggrs = true;
                break;
            }
        
        if (hasOtherAggrs && Player::isNewbie(pch))
            return false;
    }
 
    return true;
}

Room * RoomQuestModel::getRandomRoomClient( PCharacter *pch )
{
    RoomList rooms;
    
    findClientRooms( pch, rooms );
    return getRandomRoom( rooms );
}

Room * RoomQuestModel::getRandomRoom( RoomList &rooms )
{
    if (rooms.empty( ))
        return NULL;
    else
        return rooms[number_range( 0, rooms.size( ) - 1 )];
}

void RoomQuestModel::findClientRooms( PCharacter *pch, RoomList &rooms )
{
    for (auto &r: roomInstances)
        if (checkRoomClient( pch, r ))
            rooms.push_back( r );

    if (rooms.empty( ))
        throw QuestCannotStartException( );
}

void RoomQuestModel::findClientRooms( PCharacter *pch, RoomList &rooms, const VnumList &vnums )
{
    Room *r;
    
    for (VnumList::const_iterator v = vnums.begin( ); v != vnums.end( ); v++)
        if (( r = get_room_instance( *v ) ))
            if (checkRoomClient( pch, r ))
                rooms.push_back( r );

    if (rooms.empty( ))
        throw QuestCannotStartException( );
}

RoomList RoomQuestModel::findClientRooms(PCharacter *pch, struct AreaIndexData *targetArea)
{
    RoomList result;

    for (auto &r: targetArea->area->rooms) {
        if (checkRoomClient( pch, r.second ))
            result.push_back(r.second);
    }

    return result;
}

RoomList RoomQuestModel::findVictimRooms(PCharacter *pch, struct AreaIndexData *targetArea)
{
    RoomList result;

    for (auto &r: targetArea->area->rooms) {
        if (checkRoomVictim( pch, r.second, NULL ))
            result.push_back(r.second);
    }

    return result;
}

AreaList RoomQuestModel::findAreas(PCharacter *pch)
{
    AreaList result;

    for(auto &area: areaIndexes) {
        if (area->low_range > pch->getRealLevel())
            continue;
        if (IS_SET(area->area_flag, AREA_WIZLOCK|AREA_HIDDEN|AREA_NOQUEST) )
            continue;

        result.push_back(area);
    }

    return result;
}


Room * RoomQuestModel::getDistantRoom( PCharacter *pch, RoomList &rooms, Room *from, int range, int attempts )
{
    int tries = 0;
    
    while (!rooms.empty( ) && tries++ < attempts) {
        int i = number_range( 0, rooms.size( ) - 1 );

        if (room_distance( pch, rooms[i], from, 10000 ) > range)
            return rooms[i];

        rooms.erase( rooms.begin( ) + i );
    }
    
    throw QuestCannotStartException( );
}

/*--------------------------------------------------------------------
 * RoomQuestModel : accessibility checks
 *--------------------------------------------------------------------*/
bool RoomQuestModel::checkRoomForTraverse(PCharacter *pch, Room *room)
{
    if (!room)
        return false;

    if (!room->isCommon()) {
        return false;
    }

    if (!pch->canEnter( room )) {
        return false;
    }
    return true;
}

struct DoorFunc {
    DoorFunc( PCharacter *pch_, RoomQuestModel *rqm ) : pch(pch_), model(rqm) { }

    bool operator () ( Room *const room, EXIT_DATA *exit ) const
    {
        if (IS_SET(exit->exit_info, EX_LOCKED)) {
            return false;
        }

        if (!pch->can_see(exit)) {
            return false;
        }

        return model->checkRoomForTraverse(pch, exit->u1.to_room);
    }
    
    PCharacter *pch;
    RoomQuestModel *model;
};

struct ExtraExitFunc {
    ExtraExitFunc( PCharacter *pch_, RoomQuestModel *rqm ) : pch(pch_), model(rqm) { }

    bool operator () ( Room *const room, EXTRA_EXIT_DATA *eexit ) const
    {
        if (IS_SET(eexit->exit_info, EX_LOCKED)) {
            return false;
        }

        if (!Traverse::canSpotExtraExit(pch, eexit)) {
            return false;
        }

        return model->checkRoomForTraverse(pch, eexit->u1.to_room);
    }

    PCharacter *pch;
    RoomQuestModel *model;
};

struct PortalFunc {
    PortalFunc( PCharacter *pch_, RoomQuestModel *rqm ) : pch(pch_), model(rqm) { }

    bool operator () ( Room *const room, Object *portal ) const
    {
        if (IS_SET(portal->value1(), EX_LOCKED )) {
            return false;
        }

        if (!Traverse::canSpotPortal(pch, portal)) {
            return false;
        }

        return model->checkRoomForTraverse(pch, get_room_instance( portal->value3(), room ));
    }

    PCharacter *pch;
    RoomQuestModel *model;
};

typedef RoomRoadsIterator<DoorFunc, ExtraExitFunc, PortalFunc> MyHookIterator;

struct FindPathComplete {
    typedef NodesEntry<RoomTraverseTraits> MyNodesEntry;
    
    FindPathComplete( Room *t, std::vector<Room *> &r ) 
            : target( t ), result( r )
    { 
    }

    inline bool operator () ( const MyNodesEntry *const head, bool last ) 
    {
        if (head->node != target)
            return false;
        
        for (const MyNodesEntry *i = head; i->prev; i = i->prev) 
            result.push_back( i->node );

        return true;
    }
    
    Room *target;
    std::vector<Room *> &result;
};

/**
 * Ensure there is a path between player and target room that doesn't
 * contain locked doors and rooms they can't go to.
 *
 * Runs for everyone, not just newbies: a lock-less class (cleric, mage) has no
 * bash/pick/knock and cannot reach a room sealed behind a locked door whose key
 * lives inside it. The old newbie-only gate handed those players impossible
 * fetch/staff errands (e.g. "Royal Treasures" hiding loot in the Kitchen behind
 * the locked New Ofcol house, key 665 on a mob inside). The traversal stops at
 * the first path found, so the reachable common case stays cheap.
 */
bool RoomQuestModel::targetRoomAccessible(PCharacter *pch, Room *target)
{
    std::vector<Room *> rooms;
    DoorFunc goDoor(pch, this); ExtraExitFunc goEExit(pch, this); PortalFunc goPortal(pch, this);
    MyHookIterator hookIterator(goDoor, goEExit, goPortal, 5);
    FindPathComplete fpComplete( target, rooms );
    room_traverse<MyHookIterator, FindPathComplete>( 
            pch->in_room, hookIterator, fpComplete, 10000 );
    
    return !rooms.empty();
}

/*--------------------------------------------------------------------
 * ItemQuestModel 
 *--------------------------------------------------------------------*/
bool ItemQuestModel::checkItem( PCharacter *pch, Object *obj )
{
    if (obj->item_type == ITEM_KEY 
        || obj->item_type == ITEM_MAP
        || obj->item_type == ITEM_POTION
        || obj->item_type == ITEM_MONEY)
        return false;

    if (IS_SET( obj->extra_flags, ITEM_ROT_DEATH|ITEM_VIS_DEATH
                                  |ITEM_MELT_DROP|ITEM_NOSAVEDROP
                                  |ITEM_NOREMOVE|ITEM_NODROP ))
        return false;

    if (obj->pIndexData->limit != -1 || obj->timer > 0)
        return false;
    
    if (obj->mustDisappear( pch ))
        return false;
    
    if (obj->isAntiAligned( pch ) || !IS_SET( obj->wear_flags, ITEM_TAKE ))
        return false;

    return true;
}

bool ItemQuestModel::isItemVisible( Object *obj, PCharacter *pch )
{
    if (IS_OBJ_STAT( obj, ITEM_INVIS ) && !gsn_detect_invis->usable( pch ))
        return false;

    return true;
}

Object * ItemQuestModel::getRandomItem( PCharacter *pch )
{
    Object *obj;
    ItemList objects;

    for (obj = object_list; obj; obj = obj->next) {
        if (!checkItem( pch, obj ))
            continue;
        
        if (number_range( 1, obj->pIndexData->count ) == 1)
            objects.push_back( obj );
    }

    if (objects.empty( ))
        throw QuestCannotStartException( );

    return objects[ number_range( 0, objects.size( ) - 1 ) ];
}

void ItemQuestModel::clear( Object *obj )
{
    if (obj) {
        ObjectBehaviorManager::assignBasic( obj );
    }
}

void ItemQuestModel::destroy( Object *obj )
{
    if (obj) {
        obj->behavior.clear( );
        extract_obj( obj );
    }
}

/*--------------------------------------------------------------------
 * MobileQuestModel 
 *--------------------------------------------------------------------*/
bool mob_is_plain_shopkeeper( NPCharacter *mob )
{
    static const DLString basicName( "BasicMobileBehavior" );

    if (!mob_has_occupation( mob, OCC_SHOPPER ))
        return false;

    if (mob_index_has_pet_destiny( mob->pIndexData ))
        return false;

    return !mob->behavior || mob->behavior->getType( ) == basicName;
}

bool MobileQuestModel::checkMobile( PCharacter *pch, NPCharacter *mob )
{
    if (IS_CHARMED(mob))
        return false;

    if (!(mobileAllowsShopkeeper( ) && mob_is_plain_shopkeeper( mob ))) {
        if (mob->behavior && mob->behavior->hasDestiny( ))
            return false;

        if (mob_has_occupation( mob, OCC_SHOPPER ))
            return false;
    }
    
    if (IS_SET( mob->pIndexData->area->area_flag, AREA_NOQUEST ))
        return false;

    if (!mob->in_room)
        return false;
    
    return true;
}

bool MobileQuestModel::isMobileVisible( NPCharacter *mob, PCharacter *pch )
{
    if (IS_AFFECTED( mob, AFF_CAMOUFLAGE ) && !gsn_acute_vision->usable( pch ))
        return false;

    if (gsn_truesight->usable( pch, false ))
        return true;

    if (IS_AFFECTED( mob, AFF_HIDE ) && !gsn_detect_hide->usable( pch ))
        return false;

    if (IS_AFFECTED( mob, AFF_INVISIBLE ) && !gsn_detect_invis->usable( pch ))
        return false;

    if (IS_AFFECTED( mob, AFF_IMP_INVIS ) && !gsn_improved_detect->usable( pch ))
        return false;

    return true;
}

NPCharacter * MobileQuestModel::getRandomMobile( MobileList &mobiles )
{
    if (mobiles.empty( ))
        return NULL;
    else
        return mobiles[ number_range( 0, mobiles.size( ) - 1 ) ];
}

mob_index_data * MobileQuestModel::getRandomMobIndex( MobIndexMap &map )
{
    int n = number_range( 0, map.size( ) - 1 ), count = 0;

    for (MobIndexMap::iterator m = map.begin( ); m != map.end( ); m++, count++)
        if (count == n) 
            return m->first;

    return NULL;
}

void MobileQuestModel::clear( NPCharacter *mob )
{
    if (mob) {
        MobileBehaviorManager::assignBasic( mob );
        save_mobs( mob->in_room );
    }
}

void MobileQuestModel::destroy( NPCharacter *mob )
{
    if (mob) {
        mob->behavior.clear( );
        extract_char( mob );
    }
}

/*--------------------------------------------------------------------
 * VictimQuestModel 
 *--------------------------------------------------------------------*/
bool VictimQuestModel::checkMobileVictim( PCharacter *pch, NPCharacter *mob )
{
    if (!checkMobile( pch, mob ))
        return false;

    if (victimRefusesNoTrack( ) && IS_SET( mob->act,  ACT_NOTRACK  ))
        return false;

    if (IS_SET( mob->imm_flags, IMM_SPELL|IMM_WEAPON ))
        return false;

    // Nobody can attack, rob or charm it: is_safe() refuses every hostile act.
    if (IS_SET( mob->act, ACT_SAFE ))
        return false;

    if (mob_has_occupation( mob, OCC_PRACTICER ))
        return false;

    if (mob->fighting)
        return false;
    
    if (victimRefusesSameAlign( )
        && ((IS_EVIL(mob) && IS_EVIL(pch)) || (IS_GOOD(mob) && IS_GOOD(pch))))
        return false;

    if (victimRefusesForeignRoom( ) && mob->in_room->areaIndex() != mob->pIndexData->area)
        return false;

    if (mob->getRealLevel( ) != mob->pIndexData->level)
        return false;

    if (victimSkipsRoomCheck( mob ))
        return true;

    return checkRoomVictim( pch, mob->in_room, mob );
}

void VictimQuestModel::findVictims( PCharacter *pch, MobileList &victims )
{
    NPCharacter *mob;

    for (Character *wch = char_list; wch; wch = wch->next) {
        mob = wch->getNPC( );

        if (mob && checkMobileVictim( pch, mob ))
            victims.push_back( mob );
    }

    if (victims.empty( ))
        throw QuestCannotStartException( );
}

void VictimQuestModel::findVictims( PCharacter *pch, MobIndexMap &victims )
{
    NPCharacter *mob;

    for (Character *wch = char_list; wch; wch = wch->next) {
        mob = wch->getNPC( );

        if (mob && checkMobileVictim( pch, mob ))
            victims[mob->pIndexData].push_back( mob );
    }

    if (victims.empty( ))
        throw QuestCannotStartException( );
}

NPCharacter * VictimQuestModel::getRandomVictim( PCharacter *pch )
{
    MobileList victims;

    findVictims( pch, victims );
    NPCharacter *result = getRandomMobile( victims );

    // Nothing eligible. getRandomMobile answers NULL for an empty list, and the
    // accessibility check below would dereference it -- a crash reachable from
    // `quest request` since 2019 by any player for whom no mob passes the
    // filters, and much easier to reach now that a Fenia scenario chooses the
    // level window itself. QuestCannotStartException is what every caller
    // already handles: drop this type and offer another.
    if (!result)
        throw QuestCannotStartException( );

    if (victimNeedsPath( ) && !targetRoomAccessible(pch, result->in_room))
        throw QuestCannotStartException( );

    return result;    
}


/*--------------------------------------------------------------------
 * ClientQuestModel 
 *--------------------------------------------------------------------*/
bool ClientQuestModel::checkMobileClient( PCharacter *pch, NPCharacter *mob )
{
    if ((IS_GOOD(pch) && IS_EVIL(mob)) || (IS_EVIL(pch) && IS_GOOD(mob)))
        return false;

    if (!IS_AWAKE( mob ))
        return false;

    if (mobileCanAggress(pch, mob))
        return false;

    if (!checkMobile( pch, mob ))
        return false;
    
    return checkRoomClient( pch, mob->in_room );
}

void ClientQuestModel::findClients( PCharacter *pch, MobileList &clients )
{
    Character *wch;
    NPCharacter *mob;

    for (wch = char_list; wch; wch = wch->next) {
        mob = wch->getNPC( );

        if (mob && checkMobileClient( pch, mob ))
            clients.push_back( mob );
    }

    if (clients.empty( ))
        throw QuestCannotStartException( );
}

void ClientQuestModel::findClients( PCharacter *pch, MobIndexMap &clients )
{
    NPCharacter *mob;

    for (Character *wch = char_list; wch; wch = wch->next) {
        mob = wch->getNPC( );

        if (mob && checkMobileClient( pch, mob ))
            clients[mob->pIndexData].push_back( mob );
    }

    if (clients.empty( ))
        throw QuestCannotStartException( );
}


NPCharacter * ClientQuestModel::getRandomClient( PCharacter *pch )
{
    MobileList clients;

    findClients( pch, clients );
    NPCharacter *result = getRandomMobile( clients );

    // Same NULL as getRandomVictim above, same fix.
    if (!result)
        throw QuestCannotStartException( );

    if (!targetRoomAccessible(pch, result->in_room))
        throw QuestCannotStartException( );

    return result;    
}


