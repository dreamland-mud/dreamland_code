/* $Id$
 *
 * ruffina, 2004
 */
#include "occupations.h"

#include "room.h"
#include "object.h"
#include "behavior.h"
#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "act.h"
#include "interp.h"
#include "loadsave.h"
#include "merc.h"

#include "def.h"

static const char * occ_names [] = 
{
    "none",
    "shopper",
    "practicer",
    "repairman",
    "quest_trader",
    "quest_master",
    "healer",
    "blacksmith",
    "trainer",
    "clanguard",
    "adept",
    "battlehorse",
    0
};

static int occ_name2type( const DLString &name )
{
    for (int i = 0; occ_names[i]; i++)
        if (name == occ_names[i])
            return i;

    return -1;
}

static const char * occ_type2name(int occType)
{
    if (occType < 0 || occType >= OCC_MAX)
        return 0;

    return occ_names[occType];
}

/**
  This method checks if mob behavior class supports specified occupation.
  Alternatively, it checks for a corresponding property on mob's prototype to exist.
  This alternative check would allow to eventually move from C++ behaviors to Fenia-defined triggers.
*/ 
bool mob_has_occupation( NPCharacter *mob, const DLString &occName )
{
    int occType = occ_name2type( occName );

    if (occType <= 0)
        return false;

    return mob_has_occupation( mob, occType );
}

// Fenia behavior that grants an occupation, when its name differs from the
// occupation's own (behavior names may have spaces, occupation names don't).
static const char * occ_behavior_name( int occType )
{
    if (occType == OCC_CLANGUARD)
        return "clan guard";

    // bedit names allow letters and spaces only
    if (occType == OCC_QUEST_TRADER)
        return "questtrader";

    if (occType == OCC_PRACTICER)
        return "teacher";

    return occ_type2name( occType );
}

// Registry index of the behavior granting an occupation, or -1.
// findExisting is a linear registry scan with name parsing (~0.2 ms), far too
// slow for the searcher dump, quest victim scans and gear advice, so the index
// is resolved once (indexes are stable). A miss is retried only after the
// registry grows, since bedit can create the behavior at runtime.
static int occ_behavior_index( int occType )
{
    static int index[OCC_MAX];
    static int sizeSeen[OCC_MAX];
    static bool init = false;

    if (occType <= 0 || occType >= OCC_MAX)
        return -1;

    if (!init) {
        for (int i = 0; i < OCC_MAX; i++) {
            index[i] = -1;
            sizeSeen[i] = -1;
        }
        init = true;
    }

    if (index[occType] >= 0)
        return index[occType];

    if (sizeSeen[occType] == behaviorManager->size( ))
        return -1;

    sizeSeen[occType] = behaviorManager->size( );
    Behavior *bhv = behaviorManager->findExisting( occ_behavior_name( occType ) );
    if (bhv)
        index[occType] = bhv->getIndex( );
    return index[occType];
}

// A teacher with an empty group list only trains stats: practice finds
// nothing to teach there, so it is not a practicer.
static bool mob_index_teaches_groups( MOB_INDEX_DATA *pMob )
{
    const Json::Value &props = pMob->props;
    if (!props.isObject( ) || !props["teacher"].isObject( ))
        return false;

    const Json::Value &groups = props["teacher"]["groups"];
    return groups.isString( ) && !DLString( groups.asString( ) ).stripWhiteSpace( ).empty( );
}

bool mob_has_occupation( NPCharacter *mob, int occType )
{
    if (!occ_behavior_name(occType))
        return false;

    // Mob behaviors: the behavior called after the occupation, if assigned
    int ndx = occ_behavior_index( occType );
    if (ndx >= 0 && mob->pIndexData->behaviors.isSet( ndx )
        && (occType != OCC_PRACTICER || mob_index_teaches_groups( mob->pIndexData )))
        return true;

    // Old-style behavior
    return mob->behavior 
           && IS_SET(mob->behavior->getOccupation( ), (1 << occType) );
}

// 'rat god' has a space, so no BHV() for the three of them.
static BehaviorReference bhv_pet( "pet" );
static BehaviorReference bhv_rat( "rat" );
static BehaviorReference bhv_rat_god( "rat god" );

bool mob_index_has_pet_destiny( MOB_INDEX_DATA *pMob )
{
    return pMob->behaviors.isSet( bhv_pet )
        || pMob->behaviors.isSet( bhv_rat )
        || pMob->behaviors.isSet( bhv_rat_god );
}

// Global quest mobs, set up by the Fenia gquest kinds.
static BehaviorReference bhv_gang_member( "gang member" );
static BehaviorReference bhv_gang_chief( "gang chief" );
static BehaviorReference bhv_invasion_mob( "invasion mob" );

bool mob_index_has_quest_destiny( MOB_INDEX_DATA *pMob )
{
    return pMob->behaviors.isSet( bhv_gang_member )
        || pMob->behaviors.isSet( bhv_gang_chief )
        || pMob->behaviors.isSet( bhv_invasion_mob );
}

/** A behavior prop flag as medit or Fenia may store it. */
static bool json_truthy( const Json::Value &v )
{
    if (v.isBool( ))
        return v.asBool( );
    if (v.isNumeric( ))
        return v.asDouble( ) != 0;
    if (v.isString( )) {
        std::string s = v.asString( );
        return s == "true" || s == "1";
    }
    return false;
}

bool mob_index_pet_adaptive( MOB_INDEX_DATA *pMob )
{
    if (pMob->behaviors.isSet( bhv_rat ))
        return true;

    // isMember first: a non-const operator[] would add an empty key to the proto.
    if (!pMob->behaviors.isSet( bhv_pet ) || !pMob->props.isObject( ) || !pMob->props.isMember( "pet" ))
        return false;

    const Json::Value &cfg = pMob->props["pet"];
    return cfg.isObject( ) && cfg.isMember( "adaptive" ) && json_truthy( cfg["adaptive"] );
}

bool mob_index_is_shopper( MOB_INDEX_DATA *pMob )
{
    int ndx = occ_behavior_index( OCC_SHOPPER );
    return ndx >= 0 && pMob->behaviors.isSet( ndx );
}

// props["shopper"]["stock"]: "3020 3021 104:3", or a bare int for one vnum.
// Tier tokens count by their vnum. Malformed tokens are skipped.
list<int> mob_index_shop_stock( MOB_INDEX_DATA *pMob )
{
    list<int> vnums;

    // isMember first: a non-const operator[] would add an empty key to the proto.
    if (!mob_index_is_shopper( pMob ) || !pMob->props.isObject( ) || !pMob->props.isMember( "shopper" ))
        return vnums;

    const Json::Value &cfg = pMob->props["shopper"];
    if (!cfg.isObject( ) || !cfg.isMember( "stock" ))
        return vnums;

    const Json::Value &stock = cfg["stock"];
    if (stock.isInt( )) {
        if (stock.asInt( ) > 0)
            vnums.push_back( stock.asInt( ) );
        return vnums;
    }
    if (!stock.isString( ))
        return vnums;

    DLString args = stock.asString( );
    DLString token;
    while (!( token = args.getOneArgument( ) ).empty( )) {
        DLString::size_type colon = token.find( ':' );
        DLString vnumStr = colon == DLString::npos ? token : token.substr( 0, colon );
        if (!vnumStr.isNumber( ))
            continue;
        int vnum = vnumStr.toInt( );
        if (vnum > 0)
            vnums.push_back( vnum );
    }
    return vnums;
}

// props["shopper"]["buys"]: item type names, "weapon armor gem".
bool mob_index_shop_buys( MOB_INDEX_DATA *pMob, int itemType )
{
    if (!mob_index_is_shopper( pMob ) || !pMob->props.isObject( ) || !pMob->props.isMember( "shopper" ))
        return false;

    const Json::Value &cfg = pMob->props["shopper"];
    if (!cfg.isObject( ) || !cfg.isMember( "buys" ) || !cfg["buys"].isString( ))
        return false;

    DLString typeName = item_table.name( itemType );
    if (typeName.empty( ))
        return false;

    // Whole words only: is_name would let "key" match "keyring".
    DLString args = cfg["buys"].asString( );
    DLString word;
    while (!( word = args.getOneArgument( ) ).empty( ))
        if (word == typeName)
            return true;
    return false;
}

bool mob_has_behavior(NPCharacter *mob, BehaviorReference& bhv)
{
    if (mob->pIndexData->behaviors.isSet(bhv))
        return true;

    return false;
}

// Mirrors Fenia .tmp.mob.isJeweler: a "jeweler" key in the prototype props.
bool mob_is_jeweler( NPCharacter *mob )
{
    const Json::Value &props = mob->pIndexData->props;
    return props.isObject( ) && props.isMember( "jeweler" );
}

NPCharacter * find_jeweler_mob( Room *room )
{
    for (Character *rch = room->people; rch; rch = rch->next_in_room)
        if (rch->is_npc( ) && mob_is_jeweler( rch->getNPC( ) ))
            return rch->getNPC( );

    return NULL;
}

NPCharacter * find_attracted_mob( Character *ch, int occType )
{
    NPCharacter *mob = NULL;
    
    for (Character *rch = ch->in_room->people; rch; rch = rch->next_in_room)
        if (( mob = rch->getNPC( ) )
            && mob->behavior 
            && IS_SET(mob->behavior->getOccupation( ), (1 << occType)))
        {
            return mob;
        }

    return NULL;
}

