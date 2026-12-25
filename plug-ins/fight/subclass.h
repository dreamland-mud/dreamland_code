/*
 * Weapon rules of the subclass records (fight/subclasses.json). The records
 * themselves come from the one reader in the profession plugin
 * (subclassrules.h).
 */
#ifndef __FIGHT_SUBCLASS_H__
#define __FIGHT_SUBCLASS_H__

#include <jsoncpp/json/json.h>
#include "subclassrules.h"

class Character;
class Object;
struct obj_index_data;

/**
 * One weapon against the weapon rules of a subclass record, the one copy of
 * the rule (Fenia .tmp.subclass.weaponFits calls it through root
 * .subclassWeaponFits): its class is in weapon_classes (when there
 * is such a list) and not in banned_classes, it can strike with one of
 * damage_types (when there is such a list), it carries none of banned_flags,
 * and it is not two-handed when one_handed is set. False for a non-weapon.
 * An instance is judged by its affected class, attack and flags, a
 * prototype by its values. ch is the wielder, whose weapon skill opens the
 * further hit types of a weapon (weapons.h); 0 = its own hit only.
 */
bool subclass_weapon_fits( const Json::Value &rules, Object *obj, Character *ch );
bool subclass_weapon_fits( const Json::Value &rules, obj_index_data *pObj, Character *ch );

/** Percent of its damage a plain blow of damage class dam (DAM_xxx) keeps under the record:
 *  its blow_pct, 100 for a type not listed there or a null record. */
int subclass_blow_pct( const Json::Value &rules, int dam );

/** The same for a weapon: the average over the attacks open to ch, which plain blows roll
 *  among evenly (weapons.h get_weapon_open_attacks). */
double subclass_blow_avg( const Json::Value &rules, Object *obj, Character *ch );
double subclass_blow_avg( const Json::Value &rules, obj_index_data *pObj, Character *ch );

/** Does the record keep the off hand free of a weapon: single (one weapon)
 *  or shield (a shield on that arm)? */
bool subclass_one_hand( const Json::Value &rules );

/**
 * Does the record bar item obj from the hands of ch? A weapon that fails
 * subclass_weapon_fits, a shield with no_shield, and with offHand set any
 * weapon in the off hand of a subclass_one_hand record. False for a null
 * obj or a null record (no subclass).
 */
bool subclass_bars_hand_item( const Json::Value &rules, Object *obj, bool offHand, Character *ch );

#endif
