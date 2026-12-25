/*
 * Weapon rules of the subclass records (fight/subclasses.json), see subclass.h.
 */
#include "subclass.h"

#include "core/object.h"
#include "objectfactory.h"
#include "weapons.h"
#include "loadsave.h"
#include "damageflags.h"
#include "merc.h"
#include "def.h"

static bool json_lists( const Json::Value &list, const DLString &value )
{
    if (!list.isArray( ))
        return false;
    for (auto &v: list)
        if (v.asString( ) == value)
            return true;
    return false;
}

// Does the weapon (an instance or a prototype) strike with one of the damage types listed?
template <typename Weapon>
static bool strikes_as_any( const Json::Value &damTypes, Weapon *weapon, Character *ch )
{
    for (auto &d: damTypes)
        if (weapon_strikes_as( weapon, damage_table.value( d.asString( ), true ), ch ))
            return true;
    return false;
}

// The rule itself, on a weapon, its class and its weapon_type2 flags.
template <typename Weapon>
static bool subclass_weapon_rule( const Json::Value &rules, Weapon *weapon, int wclass, bitstring_t wflags, Character *ch )
{
    DLString cls = weapon_class.name( wclass );
    const Json::Value &classes = rules["weapon_classes"];
    if (classes.isArray( ) && !json_lists( classes, cls ))
        return false;
    if (json_lists( rules["banned_classes"], cls ))
        return false;

    const Json::Value &damTypes = rules["damage_types"];
    if (damTypes.isArray( ) && !strikes_as_any( damTypes, weapon, ch ))
        return false;

    const Json::Value &banned = rules["banned_flags"];
    if (banned.isArray( ))
        for (auto &f: banned) {
            bitstring_t bits = weapon_type2.bitstring( f.asString( ), true );
            if (bits != (bitstring_t)NO_FLAG && IS_SET( wflags, bits ))
                return false;
        }

    if (rules["one_handed"].asBool( ) && IS_SET( wflags, WEAPON_TWO_HANDS ))
        return false;

    return true;
}

bool subclass_weapon_fits( const Json::Value &rules, Object *obj, Character *ch )
{
    if (!obj || obj->item_type != ITEM_WEAPON)
        return false;
    return subclass_weapon_rule( rules, obj, get_weapon_class( obj ), obj->value4( ), ch );
}

bool subclass_weapon_fits( const Json::Value &rules, obj_index_data *pObj, Character *ch )
{
    if (!pObj || pObj->item_type != ITEM_WEAPON)
        return false;
    return subclass_weapon_rule( rules, pObj, live_weapon_class( pObj->value[0] ), pObj->value[4], ch );
}

int subclass_blow_pct( const Json::Value &rules, int dam )
{
    const Json::Value &blows = rules["blow_pct"];
    if (!blows.isObject( ))
        return 100;

    const Json::Value &pct = blows[damage_table.name( dam )];
    return pct.isInt( ) ? pct.asInt( ) : 100;
}

template <typename Weapon>
static double blow_avg( const Json::Value &rules, Weapon *weapon, Character *ch )
{
    if (!weapon || weapon->item_type != ITEM_WEAPON || !rules["blow_pct"].isObject( ))
        return 100;

    double total = 0;
    std::vector<int> attacks = get_weapon_open_attacks( weapon, ch );
    for (int attack: attacks)
        total += subclass_blow_pct( rules, stroke_damage( attack ) );
    return total / attacks.size( );
}

double subclass_blow_avg( const Json::Value &rules, Object *obj, Character *ch )
{
    return blow_avg( rules, obj, ch );
}

double subclass_blow_avg( const Json::Value &rules, obj_index_data *pObj, Character *ch )
{
    return blow_avg( rules, pObj, ch );
}

bool subclass_one_hand( const Json::Value &rules )
{
    return rules["single"].asBool( ) || rules["shield"].asBool( );
}

bool subclass_bars_hand_item( const Json::Value &rules, Object *obj, bool offHand, Character *ch )
{
    if (!obj || !rules.isObject( ))
        return false;
    if (obj->item_type == ITEM_WEAPON)
        return (offHand && subclass_one_hand( rules )) || !subclass_weapon_fits( rules, obj, ch );
    return rules["no_shield"].asBool( ) && IS_SET( obj->pIndexData->wear_flags, ITEM_WEAR_SHIELD );
}
