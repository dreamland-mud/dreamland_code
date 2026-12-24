/* $Id$
 *
 * ruffina, 2004
 */

#include <algorithm>
#include <map>
#include <set>
#include <jsoncpp/json/json.h>

#include "logstream.h"
#include "skill.h"
#include "skillmanager.h"
#include "skillreference.h"
#include "skill_utils.h"
#include "core/object.h"
#include "objectfactory.h"
#include "character.h"

#include "weapons.h"
#include "loadsave.h"
#include "math_utils.h"
#include "autoflags.h"
#include "itemflags.h"
#include "affectflags.h"
#include "attacks.h"
#include "damageflags.h"
#include "dl_math.h"
#include "merc.h"
#include "configurable.h"
#include "def.h"

WEARLOC(wield);
WEARLOC(second_wield);
WEARLOC(shield);
WEARLOC(hold);

GSN(none);  GSN(exotic);      GSN(sword);        GSN(dagger);
GSN(spear); GSN(mace);        GSN(axe);          GSN(flail);
GSN(whip);  GSN(polearm);     GSN(bow);          GSN(arrow);
GSN(lance); GSN(throwing_weapon); GSN(hand_to_hand); GSN(staff);

/*
 * Both overrides come from an affect, so the value is whatever a builder or a
 * script put in af.modifier -- unlike value0/value3, which OLC validates. Every
 * caller of these two indexes a fixed table with the answer, so an override
 * outside the table is refused here and the weapon keeps the value it was built
 * with. Refusing beats clamping: clamping would silently turn a typo into some
 * other real weapon.
 */
static int attack_table_size()
{
    static int size = -1;

    if (size < 0)
        for (size = 0; attack_table[size].name; size++)
            ;

    return size;
}

int get_weapon_class(Object *wield)
{
    if (wield->item_type != ITEM_WEAPON)
        return wield->value0();

    int wclass = wield->affectedValue(APPLY_WEAPON_CLASS, wield->value0(), true);

    if (wclass < 0 || wclass >= WEAPON_MAX)
        return wield->value0();

    return wclass;
}

int get_weapon_attack(Object *wield)
{
    if (wield->item_type != ITEM_WEAPON)
        return wield->value3();

    int attack = wield->affectedValue(APPLY_WEAPON_ATTACK, wield->value3(), true);

    if (attack < 0 || attack >= attack_table_size())
        return wield->value3();

    return attack;
}

int get_weapon_dice_number(Object *wield)
{
    if (wield->item_type != ITEM_WEAPON)
        return wield->value1();

    // A debuff may take the dice down to nothing, but never past it: dice()
    // walks the count, and dice_ave multiplies by it.
    int number = wield->affectedValue(APPLY_DICE_NUMBER, wield->value1(), false);
    return number < 0 ? 0 : number;
}

int get_weapon_dice_size(Object *wield)
{
    if (wield->item_type != ITEM_WEAPON)
        return wield->value2();

    int size = wield->affectedValue(APPLY_DICE_SIZE, wield->value2(), false);
    return size < 0 ? 0 : size;
}

Skill * get_weapon_skill( Object *wield )
{
    switch (get_weapon_class(wield))
    {
        default :               return &*gsn_none;
        case(WEAPON_EXOTIC):    return &*gsn_exotic;
        case(WEAPON_SWORD):     return &*gsn_sword;
        case(WEAPON_DAGGER):    return &*gsn_dagger;
        case(WEAPON_SPEAR):     return &*gsn_spear;
        case(WEAPON_MACE):      return &*gsn_mace;
        case(WEAPON_AXE):       return &*gsn_axe;
        case(WEAPON_FLAIL):     return &*gsn_flail;
        case(WEAPON_WHIP):      return &*gsn_whip;
        case(WEAPON_POLEARM):   return &*gsn_polearm;
        case(WEAPON_BOW):       return &*gsn_bow;
        case(WEAPON_ARROW):     return &*gsn_arrow;
        case(WEAPON_LANCE):     return &*gsn_lance;
        case(WEAPON_STONE):     return &*gsn_throwing_weapon;
        case(WEAPON_STAFF):     return &*gsn_staff;
   }
}

bitnumber_t get_weapon_for_skill(Skill *skill)
{
    int sn = skill->getIndex();
    
    if (sn == gsn_sword)
        return WEAPON_SWORD;
    else if (sn == gsn_dagger)
        return WEAPON_DAGGER; 
    else if (sn == gsn_spear)
        return WEAPON_SPEAR; 
    else if (sn == gsn_mace)
        return WEAPON_MACE; 
    else if (sn == gsn_axe)
        return WEAPON_AXE; 
    else if (sn == gsn_flail)
        return WEAPON_FLAIL; 
    else if (sn == gsn_polearm)
        return WEAPON_POLEARM; 
    else if (sn == gsn_bow)
        return WEAPON_BOW; 
    else if (sn == gsn_staff)
        return WEAPON_STAFF; 
    else
        return -1;
}
    
bool staff_in_grip( Character *ch )
{
    Object *staff = wear_wield->find( ch );

    if (!staff || staff->item_type != ITEM_WEAPON || get_weapon_class( staff ) != WEAPON_STAFF)
        return false;

    return !wear_shield->find( ch ) && !wear_hold->find( ch ) && !wear_second_wield->find( ch );
}

Object * get_wield( Character *ch, bool secondary )
{
    return secondary ? wear_second_wield->find( ch ) : wear_wield->find( ch );
}


int get_weapon_sn( Object *wield )
{
    int sn;

    if (wield == 0 || wield->item_type != ITEM_WEAPON)
        sn = gsn_hand_to_hand;
    else
        sn = get_weapon_skill( wield )->getIndex( );

   return sn;
}

    
int get_weapon_sn( Character *ch, bool secondary )
{
    return get_weapon_sn( get_wield( ch, secondary ) );
}

int weapon_ave(Object *wield)
{
    if (wield->item_type == ITEM_WEAPON)
        return dice_ave(get_weapon_dice_number(wield), get_weapon_dice_size(wield));
    else
        return 0;
}

int weapon_wear_permille(Object *wield)
{
    if (wield->item_type != ITEM_WEAPON || wield->cost == 0)
        return 1000;

    return 1000 - 2 * URANGE(0, 100 - wield->condition, 100);
}

int weapon_wear_apply(Object *wield, int dam)
{
    return (dam * weapon_wear_permille(wield) + 500) / 1000;
}

int weapon_ave_worn(Object *wield)
{
    return weapon_wear_apply(wield, weapon_ave(wield));
}

bool weapon_sharp_now(Object *wield)
{
    if (wield->item_type != ITEM_WEAPON || !IS_WEAPON_STAT(wield, WEAPON_SHARP))
        return false;

    return wield->cost == 0 || wield->condition >= 50;
}

int weapon_ave(struct obj_index_data *pWield)
{
    if (pWield->item_type == ITEM_WEAPON)
        return dice_ave(pWield->value[1], pWield->value[2]);
    else
        return 0;
}

// Prototype form of get_weapon_sn: a prototype has no APPLY_WEAPON_CLASS affect
// to resolve, so its base class in value0 maps straight to the wielding skill.
// Mirrors the get_weapon_skill switch but off the prototype, the way weapon_ave
// above has a prototype twin. Kept separate so the combat hot path stays put.
int get_weapon_sn( struct obj_index_data *pWield )
{
    if (pWield == 0 || pWield->item_type != ITEM_WEAPON)
        return gsn_hand_to_hand;

    switch (pWield->value[0])
    {
        case WEAPON_EXOTIC:   return gsn_exotic;
        case WEAPON_SWORD:    return gsn_sword;
        case WEAPON_DAGGER:   return gsn_dagger;
        case WEAPON_SPEAR:    return gsn_spear;
        case WEAPON_MACE:     return gsn_mace;
        case WEAPON_AXE:      return gsn_axe;
        case WEAPON_FLAIL:    return gsn_flail;
        case WEAPON_WHIP:     return gsn_whip;
        case WEAPON_POLEARM:  return gsn_polearm;
        case WEAPON_BOW:      return gsn_bow;
        case WEAPON_ARROW:    return gsn_arrow;
        case WEAPON_LANCE:    return gsn_lance;
        case WEAPON_STONE:    return gsn_throwing_weapon;
        case WEAPON_STAFF:    return gsn_staff;
        default:              return gsn_none;
    }
}

// Defence factors per weapon class (fight/weapon_defense.json), the table Fenia
// reads as .tmp.combat.wtf / .config("fight/weapon_defense").
Json::Value weapon_defense;
CONFIGURABLE_LOADED(fight, weapon_defense)
{
    weapon_defense = value;
}

int weapon_defense_factor( int wclass, const char *key, int def )
{
    const Json::Value &table = weapon_defense;   // const: a lookup never adds members
    DLString name = "unarmed";
    if (wclass >= 0 && wclass < WEAPON_MAX)
        name = weapon_class.name( wclass );
    if (!table.isObject( ))
        return def;
    if (!table.isMember( name ))
        name = "unarmed";
    if (!table[name].isObject( ))
        return def;

    const Json::Value &f = table[name][key];
    return f.isInt( ) ? f.asInt( ) : def;
}

/*--------------------------------------------------------------------------
 * Weapons with several hit types, see weapons.h
 *-------------------------------------------------------------------------*/
struct WeaponType {
    int wclass;
    std::vector<int> attacks;
};
static std::map<DLString, WeaponType> weaponTypes;
static std::set<DLString> unknownTypes;   // ids already warned about

/** What one skill strikes with, a row of 'skills' in weapon_strokes.json. */
struct StrokeRule {
    int damage;
    bool oneHanded;
};
static const std::vector<int> DEFAULT_STROKE_BARS = { 90, 100 };
static std::vector<int> strokeBars = DEFAULT_STROKE_BARS;
static std::map<DLString, StrokeRule> strokeRules;

void weapon_types_load(const Json::Value &names)
{
    weaponTypes.clear();
    unknownTypes.clear();

    if (!names.isObject())
        return;

    for (auto const &className: names.getMemberNames()) {
        int wclass = weapon_class.value(className, true);
        if (wclass == NO_FLAG || !names[className].isArray())
            continue;

        for (auto const &entry: names[className]) {
            if (!entry.isObject() || !entry["id"].isString())
                continue;

            DLString id = entry["id"].asString();
            if (weaponTypes.count(id) > 0) {
                LogStream::sendError() << "weapon_names: duplicate id '" << id << "'" << endl;
                continue;
            }

            WeaponType &type = weaponTypes[id];
            type.wclass = wclass;

            if (!entry["attacks"].isArray())
                continue;

            for (auto const &a: entry["attacks"]) {
                int attack = a.isString() ? weapon_flags.value(a.asString(), true) : NO_FLAG;
                if (attack == NO_FLAG)
                    LogStream::sendError() << "weapon_names: unknown attack on '" << id << "'" << endl;
                else
                    type.attacks.push_back(attack);
            }
        }
    }
}

CONFIGURABLE_LOADED(fight, weapon_strokes)
{
    const Json::Value &config = value;   // const: a lookup never adds members

    strokeBars = DEFAULT_STROKE_BARS;
    strokeRules.clear();

    if (!config.isObject())
        return;

    if (config["bars"].isArray() && !config["bars"].empty()) {
        std::vector<int> bars;
        for (auto const &b: config["bars"])
            if (b.isInt())
                bars.push_back(b.asInt());

        if (bars.size() == config["bars"].size() && std::is_sorted(bars.begin(), bars.end()))
            strokeBars = bars;
        else
            LogStream::sendError() << "weapon_strokes: bars must be whole numbers, lowest first" << endl;
    }

    if (!config["skills"].isObject())
        return;

    for (auto const &name: config["skills"].getMemberNames()) {
        const Json::Value &row = config["skills"][name];
        int damage = NO_FLAG;
        if (row.isObject() && row["strike"].isString())
            damage = damage_table.value(row["strike"].asString(), true);

        if (damage == NO_FLAG) {
            LogStream::sendError() << "weapon_strokes: no damage type for '" << name << "'" << endl;
            continue;
        }

        StrokeRule rule;
        rule.damage = damage;
        rule.oneHanded = row["one_handed"].isBool() && row["one_handed"].asBool();
        strokeRules[name] = rule;
    }
}

/** What the rules below need to know about a weapon, live or prototype. */
struct WeaponView {
    int attack;
    int wclass;
    int sn;
    bool twoHands;
    DLString type;
};

static WeaponView weapon_view(Object *wield)
{
    WeaponView w;
    w.attack = get_weapon_attack(wield);
    w.wclass = get_weapon_class(wield);
    w.sn = get_weapon_sn(wield);
    w.twoHands = IS_WEAPON_STAT(wield, WEAPON_TWO_HANDS);
    if (wield->item_type == ITEM_WEAPON)
        w.type = wield->getProperty("weapon_type");
    return w;
}

static WeaponView weapon_view(struct obj_index_data *pWield)
{
    WeaponView w;
    w.attack = pWield->value[3];
    w.wclass = pWield->value[0];
    w.sn = get_weapon_sn(pWield);
    w.twoHands = IS_SET(pWield->value[4], WEAPON_TWO_HANDS);
    if (pWield->item_type == ITEM_WEAPON)
        w.type = pWield->getProperty("weapon_type");
    return w;
}

/** The damage class a blow with this attack lands with: 'none' lands as bash. */
static int stroke_damage(int attack)
{
    int dam = attack_damage(attack);
    return dam == -1 ? DAM_BASH : dam;
}

static std::vector<int> view_attacks(const WeaponView &w)
{
    std::vector<int> attacks(1, w.attack);

    if (w.type.empty())
        return attacks;

    auto t = weaponTypes.find(w.type);
    if (t == weaponTypes.end()) {
        if (unknownTypes.insert(w.type).second)
            LogStream::sendWarning() << "Unknown weapon_type '" << w.type << "', the weapon keeps its own hit" << endl;
        return attacks;
    }

    if (t->second.wclass != w.wclass)
        return attacks;

    for (int attack: t->second.attacks) {
        bool known = false;
        for (int a: attacks)
            if (stroke_damage(a) == stroke_damage(attack))
                known = true;
        if (!known)
            attacks.push_back(attack);
    }

    return attacks;
}

/** The weapon skill percent that opens attack number i of view_attacks, 0 for the own hit. */
static int stroke_bar(size_t i)
{
    return i == 0 ? 0 : strokeBars[std::min(i, strokeBars.size()) - 1];
}

/** The attacks open to the wielder. */
static std::vector<int> view_open_attacks(const WeaponView &w, Character *ch)
{
    std::vector<int> attacks = view_attacks(w);
    if (attacks.size() == 1)
        return attacks;

    size_t open = 1;
    if (ch) {
        // Not getEffective: a dazed or drunk fighter keeps the hits he has opened.
        int skill = skill_lasting_percent(skillManager->find(w.sn), ch);
        while (open < attacks.size() && skill >= stroke_bar(open))
            open++;
    }

    attacks.resize(open);
    return attacks;
}

/** The attack a listed skill strikes with, or -1 when the weapon has none open for it. */
static int view_forced_attack(const WeaponView &w, const std::vector<int> &open, const StrokeRule &rule)
{
    size_t last = rule.oneHanded && w.twoHands ? 1 : open.size();

    for (size_t i = 0; i < last; i++)
        if (stroke_damage(open[i]) == rule.damage)
            return open[i];

    return -1;
}

/** Can this skill use an opened attack of damage class dam on this weapon at all? */
static bool view_skill_allows(const WeaponView &w, int dam, const DLString &skill)
{
    auto rule = strokeRules.find(skill);
    return rule != strokeRules.end() && rule->second.damage == dam
        && !(rule->second.oneHanded && w.twoHands);
}

static bool view_strikes_as(const WeaponView &w, int dam, Character *ch, const DLString &skill)
{
    if (stroke_damage(w.attack) == dam)
        return true;

    if (!skill.empty() && !view_skill_allows(w, dam, skill))
        return false;

    for (int attack: view_open_attacks(w, ch))
        if (stroke_damage(attack) == dam)
            return true;

    return false;
}

int weapon_strike_bar(Object *wield, int dam, const DLString &skill)
{
    if (!wield || wield->item_type != ITEM_WEAPON)
        return -1;

    WeaponView w = weapon_view(wield);
    std::vector<int> attacks = view_attacks(w);

    for (size_t i = 0; i < attacks.size(); i++) {
        if (stroke_damage(attacks[i]) != dam)
            continue;
        if (i > 0 && !skill.empty() && !view_skill_allows(w, dam, skill))
            return -1;
        return stroke_bar(i) <= 100 ? stroke_bar(i) : -1;
    }

    return -1;
}

std::vector<int> get_weapon_attacks(Object *wield)
{
    return view_attacks(weapon_view(wield));
}

std::vector<int> get_weapon_attacks(struct obj_index_data *pWield)
{
    return view_attacks(weapon_view(pWield));
}

int weapon_stroke(Object *wield, Character *ch, const DLString &skill)
{
    WeaponView w = weapon_view(wield);
    std::vector<int> open = view_open_attacks(w, ch);

    // One open attack: no roll, so untyped weapons keep the random sequence of a blow.
    if (open.size() == 1)
        return w.attack;

    auto rule = strokeRules.find(skill);
    if (rule != strokeRules.end()) {
        int forced = view_forced_attack(w, open, rule->second);
        if (forced != -1)
            return forced;
    }

    return open[number_range(0, open.size() - 1)];
}

bool weapon_strikes_as(Object *wield, int dam, Character *ch, const DLString &skill)
{
    return wield && wield->item_type == ITEM_WEAPON
        && view_strikes_as(weapon_view(wield), dam, ch, skill);
}

bool weapon_strikes_as(struct obj_index_data *pWield, int dam, Character *ch, const DLString &skill)
{
    return pWield && pWield->item_type == ITEM_WEAPON
        && view_strikes_as(weapon_view(pWield), dam, ch, skill);
}

bool weapon_stabs(Object *wield, Character *ch, const DLString &skill)
{
    return weapon_strikes_as(wield, DAM_PIERCE, ch, skill)
        || (wield && wield->item_type == ITEM_WEAPON && get_weapon_class(wield) == WEAPON_DAGGER);
}

bool weapon_stabs(struct obj_index_data *pWield, Character *ch, const DLString &skill)
{
    return weapon_strikes_as(pWield, DAM_PIERCE, ch, skill)
        || (pWield && pWield->item_type == ITEM_WEAPON && pWield->value[0] == WEAPON_DAGGER);
}

std::vector<int> weapon_type_attacks(const DLString &id)
{
    auto t = weaponTypes.find(id);
    return t == weaponTypes.end() ? std::vector<int>() : t->second.attacks;
}

std::vector<DLString> weapon_type_ids(int wclass)
{
    std::vector<DLString> ids;
    for (auto const &t: weaponTypes)
        if (t.second.wclass == wclass)
            ids.push_back(t.first);
    return ids;
}
