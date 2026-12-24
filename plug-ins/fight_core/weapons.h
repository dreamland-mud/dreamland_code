/* $Id$
 *
 * ruffina, 2004
 */
#ifndef WEAPONS_H
#define WEAPONS_H

#include <vector>
#include "dlstring.h"

class Character;
class Object;
class Skill;
class XMLMultiString;
struct obj_index_data;
namespace Json { class Value; }

Object * get_wield( Character *ch, bool secondary );
int         get_weapon_sn( Character *ch, bool secondary );
int          get_weapon_sn( Object *wield );
int          get_weapon_sn( struct obj_index_data *pWield );
Skill *  get_weapon_skill( Object *wield );

/*
 * The skill ch fights with when this weapon is in hand: the skill of its class, except
 * that a Knight holds a jousting spear by the better of spear and the clan's lance.
 * Read the skill percent of a weapon through these; the forms above name the class only.
 * With ch 0 it is the skill of the class.
 */
int get_weapon_sn( Object *wield, Character *ch );
int get_weapon_sn( struct obj_index_data *pWield, Character *ch );

/** A spear for the Knights' joust: one-handed, its weight inside fight/joust.json.
 *  Nothing jousts while that file is missing or broken. */
bool weapon_jousts( Object *wield );
bool weapon_jousts( struct obj_index_data *pWield );

/** ch has the clan skill lance and the clan owns it in its catalog. */
bool lance_usable( Character *ch );

/*
 * A weapon's fighting stats: the values it was built with, plus whatever the
 * affects sitting on it say. An affect overrides the class or the attack type
 * outright (APPLY_WEAPON_CLASS, APPLY_WEAPON_ATTACK) and shifts the dice
 * (APPLY_DICE_NUMBER, APPLY_DICE_SIZE).
 *
 * A non-weapon gets its plain value back, so these are safe to call blind, and
 * so is an override outside its table -- the base value wins instead.
 *
 * THE LINE, because a half-converted tree is worse than either extreme: a
 * reader goes through these when it decides how the weapon FIGHTS or reports
 * that to a player. It reads value0()..value3() directly when it is talking
 * about the physical object.
 *
 * Through here: the hit path and damage type, weapon skill and second-weapon
 * chance, every class-specific combat branch (weaponsmaster, fightmaster,
 * antipaladin, thief, ranger, battlerager), mob combat AI, thrown
 * weapons, and on the Fenia side identify, compare, missile damage, the death
 * cry and .tmp.object.getWeaponClass.
 *
 * Deliberately NOT through here, all reading the item as an object:
 *   - the weapon generator and weapon calculator -- they build the base values
 *   - OLC, save, ostat, auction -- they show or store what the item IS
 *   - the sheath wearlocation and the arrow quiver -- physical fit
 *   - Fenia utils/craft tool detection, skillcommand/temper, utils/object:
 *     dimensions and utils/weight -- shape, weight and smithing
 * Changing any of those to the affected value is a design decision, not a
 * tidy-up. Say why here if you do.
 *
 * WEAPON_LANCE is a retired class, its number stays reserved. A weapon still built
 * with it counts as a spear everywhere below.
 */
int get_weapon_class(Object *wield);
/* The same fold for a raw class number, a prototype's value[0]. */
int live_weapon_class(int wclass);

/* A staff wielded with the shield, hold and second weapon slots all empty:
 * held in both hands (staff guard, off-end strike, the 'equipment' label). */
bool staff_in_grip( Character *ch );
int get_weapon_attack(Object *wield);
int get_weapon_dice_number(Object *wield);
int get_weapon_dice_size(Object *wield);

/** Return average damage for a weapon. */
int weapon_ave(Object *wield);

/** Damage left on a worn weapon, per mille (1000 = pristine). Slides with condition
 *  down to 800 at condition 0, the same share at every level so that heroes feel it
 *  and newbies aren't crippled. Zero-cost items don't wear. */
int weapon_wear_permille(Object *wield);

/** Scale a damage roll by weapon_wear_permille. */
int weapon_wear_apply(Object *wield, int dam);

/** weapon_ave after wear. */
int weapon_ave_worn(Object *wield);

/** WEAPON_SHARP that still cuts: below half condition the edge is gone until repaired.
 *  The flag itself stays. */
bool weapon_sharp_now(Object *wield);

/** Return average damage for a weapon prototype. */
int weapon_ave(struct obj_index_data *pWield);

/**
 * A defence factor in percent (100 = normal) from fight/weapon_defense.json, e.g.
 * "parry_with" for a weapon class (WEAPON_xxx, -1 = no weapon). A class missing from
 * the table takes the "unarmed" row, as in Fenia .tmp.combat.weaponTypeFactor, so it
 * gets unarmed's numbers (parry_with 0), not def. def comes back only for a missing
 * key, a malformed row or the config not loaded.
 */
int weapon_defense_factor( int wclass, const char *key, int def );

/*
 * Weapons with several hit types.
 *
 * The weapon_type property (instance first, then prototype) names one entry of
 * fight/weapon_names.json by its id; the entry's 'attacks' are what the weapon
 * can strike with besides its own hit. The own hit (get_weapon_attack, or value3
 * of a prototype) comes first and is always open. The next damage classes open
 * at the bars of fight/weapon_strokes.json on the wielder's skill in the weapon's
 * class, lasting bonuses included, daze and drink not (skill_lasting_percent). A
 * weapon with no type, with an unknown one or with a type of another weapon class
 * (its class is changed by an affect) has its own hit only.
 *
 * Everywhere below ch is the wielder; with ch 0 only the own hit counts. skill
 * is the name of the skill that strikes, empty for a plain blow.
 */

/** Every attack (weapon_flags value) of the weapon, open or not: its own hit, then one
 *  per further damage class, in the order they open. */
std::vector<int> get_weapon_attacks(Object *wield);
std::vector<int> get_weapon_attacks(struct obj_index_data *pWield);

/** The attack of one blow. A skill listed in weapon_strokes.json strikes with its own
 *  damage class when that is open; anything else rolls evenly among the open attacks.
 *  Draws no random number for a weapon with one open attack. */
int weapon_stroke(Object *wield, Character *ch, const DLString &skill = DLString::emptyString);

/** Can the weapon strike with damage class dam (DAM_xxx)? With a skill the answer is for
 *  that skill's strike: one_handed in weapon_strokes.json leaves a two-handed weapon its
 *  own hit only, and so does a skill that is not listed there. */
bool weapon_strikes_as(Object *wield, int dam, Character *ch, const DLString &skill = DLString::emptyString);
bool weapon_strikes_as(struct obj_index_data *pWield, int dam, Character *ch, const DLString &skill = DLString::emptyString);

/** The weapon skill percent that opens damage class dam: 0 for the weapon's own hit, -1
 *  when no skill opens it (the weapon has no such hit, the bar is above 100, or the
 *  skill that strikes may not use it, see weapon_strikes_as). */
int weapon_strike_bar(Object *wield, int dam, const DLString &skill = DLString::emptyString);
int weapon_strike_bar(struct obj_index_data *pWield, int dam, const DLString &skill = DLString::emptyString);

/** The weapon gate of backstab and circle: a weapon that pierces for that skill, or a
 *  dagger. A dagger whose type lists attacks but no pierce (a kukri) is no stabber. */
bool weapon_stabs(Object *wield, Character *ch, const DLString &skill);
bool weapon_stabs(struct obj_index_data *pWield, Character *ch, const DLString &skill);

/** The attacks open to ch, its own hit first: what a plain blow rolls among, evenly. */
std::vector<int> get_weapon_open_attacks(Object *wield, Character *ch);
std::vector<int> get_weapon_open_attacks(struct obj_index_data *pWield, Character *ch);

/** The damage class (DAM_xxx) a blow with this attack lands with: 'none' lands as bash. */
int stroke_damage(int attack);

/** Does one of these attacks land with damage class dam? */
bool attacks_strike_as(const std::vector<int> &attacks, int dam);

/** The display name of the weapon's type, Russian with case pads; empty when the weapon has
 *  no type or one that does not count (unknown, or of another weapon class). */
const XMLMultiString & weapon_type_name(struct obj_index_data *pWield);

/** Ids a weapon_type property may hold for this weapon class (WEAPON_xxx). */
std::vector<DLString> weapon_type_ids(int wclass);

/** The attacks a type lists, first one first; empty for an unknown id or a type without them. */
std::vector<int> weapon_type_attacks(const DLString &id);

/** Rebuild the type index, called when fight/weapon_names.json is loaded. */
void weapon_types_load(const Json::Value &names);


#endif
