#include <algorithm>
#include <map>
#include <cstring>
#include <jsoncpp/json/json.h>

#include "itemmodel.h"
#include "itemvalue.h"
#include "material.h"
#include "material-table.h"
#include "skill.h"
#include "skillmanager.h"
#include "dl_math.h"
#include "loadsave.h"
#include "damageflags.h"
#include "character.h"
#include "merc.h"
#include "def.h"
#include "configurable.h"
#include "armorgenerator.h"
#include "damage.h"

using std::max;

static Json::Value pcBaseline;

CONFIGURABLE_LOADED(fight, pc_baseline)
{
    pcBaseline = value;
}

/** bands[*][melee|caster][field] interpolated by band centre, clamped at the ends. */
static double pc_baseline_field(int level, bool caster, const char *field)
{
    if (!pcBaseline.isObject() || !pcBaseline.isMember("bands"))
        return 0;

    const Json::Value &bands = static_cast<const Json::Value &>(pcBaseline)["bands"];
    if (!bands.isObject())
        return 0;
    std::map<int, double> points;
    for (auto const &key: bands.getMemberNames()) {
        const Json::Value &b = bands[key][caster ? "caster" : "melee"];
        if (DLString(key).isNumber() && b.isObject() && b[field].isNumeric())
            points[DLString(key).toInt()] = b[field].asDouble();
    }

    if (points.empty())
        return 0;
    if (level <= points.begin()->first)
        return points.begin()->second;
    if (level >= points.rbegin()->first)
        return points.rbegin()->second;

    auto hi = points.upper_bound(level);
    auto lo = std::prev(hi);
    return lo->second + (hi->second - lo->second) * (level - lo->first) / (hi->first - lo->first);
}

double item_pc_dmg(int level, bool caster)   { return pc_baseline_field(level, caster, "dmg"); }
double item_pc_hp(int level, bool caster)    { return pc_baseline_field(level, caster, "hp"); }
double item_pc_round(int level, bool caster)
{
    double round = pc_baseline_field(level, caster, "round");
    if (caster)
        round += pc_baseline_field(level, true, "spell_round");
    return round;
}

double item_combat_points(double dmgPerRound, double controlShare, int level, bool caster)
{
    ItemWeights w;
    item_weights(w, caster, level);

    double points = 0;
    double round = item_pc_round(level, caster);
    if (round > 0)
        points += dmgPerRound / round * item_pc_dmg(level, caster) * w.dr;

    double f = std::min(0.95, controlShare);
    if (f > 0)
        points += w.hp * item_pc_hp(level, caster) * f / (1 - f);

    return points;
}

/** item_value.json shared.<key> {level: [melee, caster]} at level; false when the
 *  table is missing or holds no level, so the caller keeps its fallback. */
static bool item_shared_by_level(const char *key, int level, bool caster, double &out)
{
    const Json::Value &table = item_value_object("shared", key);
    if (!table.isObject())
        return false;

    int col = caster ? 1 : 0;
    bool any = false;
    for (auto const &k: table.getMemberNames()) {
        const Json::Value &v = table[k];
        if (DLString(k).isNumber() && v.isArray() && (int)v.size() > col && v[(Json::ArrayIndex)col].isNumeric()) {
            any = true;
            break;
        }
    }
    if (!any)
        return false;

    out = item_points_by_level(table, level, col);
    return true;
}

ItemProfile item_profile_parse(const DLString &name)
{
    if (name == "caster")
        return ITEM_PROFILE_CASTER;
    if (name == "agile")
        return ITEM_PROFILE_AGILE;
    return ITEM_PROFILE_MELEE;
}

/** A profile key: the agile block holds only what differs from melee, so a key it
 *  lacks reads the melee block, then the compiled melee default. */
static double item_profile_value(ItemProfile profile, const char *key, double def)
{
    if (profile == ITEM_PROFILE_AGILE)
        return item_value("agile", key, item_value("melee", key, def));
    return item_value(profile == ITEM_PROFILE_CASTER ? "caster" : "melee", key, def);
}

void item_weights(ItemWeights &w, bool caster, int acLevel)
{
    item_weights(w, caster ? ITEM_PROFILE_CASTER : ITEM_PROFILE_MELEE, acLevel);
}

void item_weights(ItemWeights &w, ItemProfile profile, int acLevel)
{
    bool caster = profile == ITEM_PROFILE_CASTER;
    bool c = caster;

    w.caster       = caster;
    w.profile      = profile;
    w.hp           = item_profile_value(profile, "hp",           1.0);
    w.mana         = item_profile_value(profile, "mana",         c ? 0.5 : 0.1);
    w.manaGain     = item_profile_value(profile, "mana_gain",    c ? 0.6 : 0.05);
    w.healGain     = item_profile_value(profile, "heal_gain",    c ? 0.15 : 0.3);
    w.dr           = item_profile_value(profile, "damroll",      c ? 6.0 : 12.0);
    w.hr           = item_profile_value(profile, "hitroll",      c ? 2.0 : 6.0);
    w.saves        = item_profile_value(profile, "saves",        c ? 5.0 : 3.0);
    // svs is worth very different amounts by level (spell share of incoming damage, band
    // hp, where band svs sits on the saves curve): the level table wins over the flat one.
    item_shared_by_level("saves_by_level", acLevel, caster, w.saves);
    w.savesPerPct = 0;
    item_shared_by_level("saves_pts_per_pct", acLevel, caster, w.savesPerPct);
    w.valueLevel = acLevel;
    w.weaponWeight = item_profile_value(profile, "weapon_weight", c ? 4.0 : 12.0);
    w.stat[0]      = item_profile_value(profile, "str", c ? 1 : 3);
    w.stat[1]      = item_profile_value(profile, "int", c ? 2 : 1);
    w.stat[2]      = item_profile_value(profile, "wis", c ? 3 : 1);
    w.stat[3]      = item_profile_value(profile, "dex", c ? 1 : 2);
    w.stat[4]      = item_profile_value(profile, "con", 3);
    w.stat[5]      = item_profile_value(profile, "cha", 0);

    // shared.ac_weight: armor is worth the same at every level under the armor model.
    double acFlat = item_value("shared", "ac_weight", -1);
    if (acFlat >= 0) {
        w.ac = acFlat;
    } else {
        // AC is near-useless except at low level: ac_base at level 1, linearly 0 by ac_zero_level.
        double acZero = item_value("shared", "ac_zero_level", 40);
        w.ac          = item_value("shared", "ac_base", 0.5) * max(0.0, acZero - acLevel) / max(1.0, acZero - 1);
        // A caster still values AC past ac_zero_level (no parry, hit by everything).
        w.ac = max(w.ac, item_profile_value(profile, "ac_floor", 0));
    }
    w.acExotic = item_profile_value(profile, "ac_exotic", c ? 0.25 : 0.1);
    w.slevel          = item_profile_value(profile, "slevel", c ? 25.0 : 4.0);
    w.level           = item_profile_value(profile, "level", c ? 40.0 : 14.0);
    w.skillLevel      = item_profile_value(profile, "skill_level_group", c ? 18.0 : 8.0);
    w.skillLevelSkill = item_profile_value(profile, "skill_level_skill", c ? 9.0 : 4.0);
    w.move            = item_value("shared", "move", 0.05);
    // Moves are a melee fighter's mana (Kit 2026-10-04).
    w.move = item_profile_value(profile, "move", w.move);
    // beats = percent cut of skill lag: central for casters (every action is a
    // lag-gated cast), a token for melee whose damage is the violence round.
    w.beats           = item_profile_value(profile, "beats", c ? 6.0 : 1.0);
    // mana_cost = percent cut of what spells and prayers cost: 1% of a caster's pool
    // and regen, nothing for melee.
    w.manaCost        = item_profile_value(profile, "mana_cost", c ? 9.0 : 0.0);
    w.learnSkill      = item_value("shared", "learn_skill", 2.0);
    w.learnGroup      = item_value("shared", "learn_group", 3.0);
    w.learnAll        = item_value("shared", "learn_all", 4.0);
}

int item_rolls(int level, const DLString &slot)
{
    double factor = item_value("measure", "default_factor", 11);
    if (!slot.empty())
        factor = item_value_sub("measure", "slot_factor", slot.c_str(), factor);
    if (factor < 1)
        factor = 11;

    return max(1, (int)(level / factor));
}

double item_one_m(int level, bool caster, const DLString &slot)
{
    ItemWeights w;
    item_weights(w, caster, level);
    return item_rolls(level, slot) * (w.dr + w.hr + 10 * w.hp + 10 * w.mana);
}

double item_learn_skill_mult(int sn)
{
    Skill *skill = skillManager->find(sn);
    if (!skill)
        return 1.0;
    return item_value_sub("shared", "learn_skill_value", skill->getName().c_str(), 1.0);
}

double item_level_curve(int level)
{
    std::map<int, double> points;
    const Json::Value &curve = item_value_object("measure", "level_curve");
    if (!curve.isObject())
        return 1.0;

    for (auto const &key: curve.getMemberNames()) {
        const Json::Value &v = curve[key];
        // A key that is not a level would throw from toInt() on a reset or death path.
        if (v.isNumeric() && DLString(key).isNumber())
            points[DLString(key).toInt()] = v.asDouble();
    }

    if (points.empty())
        return 1.0;
    if (level <= points.begin()->first)
        return points.begin()->second;
    if (level >= points.rbegin()->first)
        return points.rbegin()->second;

    auto hi = points.upper_bound(level);
    auto lo = std::prev(hi);
    return lo->second + (hi->second - lo->second) * (level - lo->first) / (hi->first - lo->first);
}

int item_model_cost(int measureCm, int level)
{
    int cost = max(0, (int)(item_value("measure", "cost_k", 5.5) * measureCm / 100.0 * level));
    int cap = (int)item_value("measure", "cost_cap", 0);
    return cap > 0 ? min(cost, cap) : cost;
}

double item_points_by_level(const Json::Value &table, int level, int col)
{
    if (!table.isObject())
        return 0;

    std::map<int, double> points;
    for (auto const &key: table.getMemberNames()) {
        const Json::Value &v = table[key];
        const Json::Value &x = (col >= 0 && v.isArray()) ? v[(Json::ArrayIndex)col] : v;
        if (DLString(key).isNumber() && x.isNumeric())
            points[DLString(key).toInt()] = x.asDouble();
    }

    if (points.empty())
        return 0;
    if (level <= points.begin()->first)
        return points.begin()->second;
    if (level >= points.rbegin()->first)
        return points.rbegin()->second;

    auto hi = points.upper_bound(level);
    auto lo = std::prev(hi);
    return lo->second + (hi->second - lo->second) * (level - lo->first) / (hi->first - lo->first);
}

bool item_level_window_ok(const Json::Value &affix, int level)
{
    if (affix.isMember("min_level") && level < affix["min_level"].asInt())
        return false;
    if (affix.isMember("max_level") && level > affix["max_level"].asInt())
        return false;
    return true;
}

double item_apply_points(int location, int m, const ItemWeights &w)
{
    switch (location) {
    case APPLY_HIT:         return w.hp * m;
    case APPLY_MANA:        return w.mana * m;
    case APPLY_MANA_GAIN:   return w.manaGain * m;
    case APPLY_HEAL_GAIN:   return w.healGain * m;
    case APPLY_DAMROLL:     return w.dr * m;
    case APPLY_HITROLL:     return w.hr * m;
    case APPLY_SAVES:
    case APPLY_SAVING_ROD:
    case APPLY_SAVING_PETRI:
    case APPLY_SAVING_BREATH:
    case APPLY_SAVING_SPELL: return w.saves * (-m);   // lower save = better
    case APPLY_STR:         return w.stat[0] * m;
    case APPLY_INT:         return w.stat[1] * m;
    case APPLY_WIS:         return w.stat[2] * m;
    case APPLY_DEX:         return w.stat[3] * m;
    case APPLY_CON:         return w.stat[4] * m;
    case APPLY_CHA:         return w.stat[5] * m;
    case APPLY_AC:          return w.ac * (-m);       // negative ac = better
    case APPLY_SPELL_LEVEL: return w.slevel * m * w.spellFactor;
    case APPLY_MOVE:        return w.move * m;
    case APPLY_BEATS:       return w.beats * (-m);    // shorter skill lag = better
    case APPLY_MANA_COST:   return w.manaCost * (-m); // cheaper spells = better
    case APPLY_LEVEL:       return w.level * m;       // unscoped; scoped is a fit value
    }
    return 0;
}

/*
 * affect_flags values ([melee, caster] in item_value.json "flags"). spell = the
 * buff a char may cast itself (10% clause); 0 for gear-only bits and curses.
 */
struct FlagValue {
    bitstring_t flag;
    const char *key;
    double melee, caster;
    const char *spell;
};

static const FlagValue flag_values[] = {
    { AFF_SANCTUARY,    "sanctuary",    300,  300,  "sanctuary" },
    { AFF_HASTE,        "haste",        110,  40,   "haste" },
    { AFF_SLOW,         "slow",         -55,  -10,  0 },
    { AFF_PROTECT_EVIL, "protect_evil", 60,   60,   "protection evil" },
    { AFF_PROTECT_GOOD, "protect_good", 60,   60,   "protection good" },
    { AFF_REGENERATION, "regeneration", 30,   15,   0 },
    { AFF_FLYING,       "flying",       15,   15,   "fly" },
    { AFF_PASS_DOOR,    "pass_door",    15,   15,   "pass door" },
    { AFF_INVISIBLE,    "invisible",    15,   15,   "invis" },
    { AFF_IMP_INVIS,    "imp_invis",    100,  100,  "improved invis" },
    { AFF_CAMOUFLAGE,   "camouflage",   100,  100,  "camouflage" },
    { AFF_FADE,         "fade",         100,  100,  "fade" },
    { AFF_SNEAK,        "sneak",        12,   8,    "sneak" },
    { AFF_HIDE,         "hide",         6,    6,    "hide" },
    { AFF_INFRARED,     "infrared",     8,    8,    "infravision" },
    { AFF_SWIM,         "swim",         4,    4,    0 },
    // Cursed-item penalties (never discounted).
    { AFF_STUN,         "stun",         -100, -100, 0 },
    { AFF_WEAK_STUN,    "weak_stun",    -40,  -40,  0 },
    { AFF_BLIND,        "blind",        -200, -200, 0 },
    { AFF_SLEEP,        "sleep",        -250, -250, 0 },
    { AFF_CHARM,        "charm",        -250, -250, 0 },
    { AFF_CURSE,        "curse",        -35,  -35,  0 },
    { AFF_CORRUPTION,   "corruption",   -50,  -50,  0 },
    { AFF_POISON,       "poison",       -45,  -45,  0 },
    { AFF_PLAGUE,       "plague",       -60,  -60,  0 },
    { AFF_CALM,         "calm",         -25,  -5,   0 },
    { AFF_WEAKEN,       "weaken",       -10,  -10,  0 },
    { AFF_FAERIE_FIRE,  "faerie_fire",  -15,  -15,  0 },
};

static double flag_base(const FlagValue &fv, bool caster, int level)
{
    if (level >= 0) {
        const Json::Value &byLevel = item_value_object("flags_by_level", fv.key);
        if (byLevel.isObject())
            return item_points_by_level(byLevel, level, caster ? 1 : 0);
    }
    return item_value("flags", fv.key, caster ? fv.caster : fv.melee, caster ? 1 : 0);
}

double item_flag_base(bitstring_t flag, bool caster, int level)
{
    for (auto const &fv: flag_values)
        if (fv.flag == flag)
            return flag_base(fv, caster, level);
    return 0;
}

double item_flag_points(bitstring_t bits, bool caster, Character *target, bitstring_t heldFlags,
                        int level)
{
    return item_flag_points(bits, caster, target, heldFlags, level,
                            [target](const char *spell) { return item_fit_self_cast(target, spell); });
}

/*
 * Worn corruption only rots a body that festers: trolls lick their rotting
 * wounds clean and the disease-immune never catch it (dreamland_fenia
 * affect/corruption, spell/corruption canCorrupt). For them the curse is free.
 */
static bool item_fit_corruption(Character *ch)
{
    if (ch == 0)
        return true;
    if (ch->getRace()->getName() == "troll")
        return false;
    return !IS_SET(ch->imm_flags, IMM_DISEASE);
}

double item_flag_points(bitstring_t bits, bool caster, Character *target, bitstring_t heldFlags,
                        int level, const ItemSelfCast &selfCast)
{
    double s = 0;

    for (auto const &fv: flag_values) {
        if (!IS_SET(bits, fv.flag))
            continue;

        if (fv.flag == AFF_CORRUPTION && !item_fit_corruption(target))
            continue;

        double base = flag_base(fv, caster, level);
        // A second copy of a boon the char already has for free is worth nothing.
        // Curses still count: nobody "already has" a curse as a boon.
        if (base > 0 && IS_SET(heldFlags, fv.flag))
            continue;
        // A boon whose effect the char's alignment shuts off is worth nothing.
        if (base > 0 && fv.spell != 0)
            base *= item_fit_spell(target, fv.spell);
        bool own = fv.spell != 0 && target != 0
                   && (item_is_shield_spell(fv.spell) ? item_shield_self_cast(target, selfCast)
                                                      : selfCast(fv.spell));
        if (own)
            s += base * 0.1;
        else
            s += base;
    }

    return s;
}

/*
 * res/imm/vuln values ([res, imm, vuln] in item_value.json "res"). The three tables
 * share bit positions (immune_from_flags tests ONE bit against imm/res/vuln alike), so
 * IMM_* constants index every table. Resists do not stack (immunity.cpp: a binary
 * RESISTANT bit), and imm_bash FULLY blocks bash weapon-hits. weapon/spell are the
 * broad channels; bash/pierce/slash are their measured share of the weapon channel;
 * elementals are danger-tiered (fire worst; negative/mental/energy nukes; the rest at
 * the floor). res = imm/3, vuln = -imm/2, floor 10/30/-20. spell == magic == prayer:
 * counted once. The champion+ strike mix (element/none blows) moves ~15% of
 * those fights off physical: weapon/bash/pierce/slash -4%, energy/negative/fire
 * up. DAMTYPE_MODEL.md.
 */
struct ResValue {
    bitstring_t mask;
    const char *key;
    double res, imm, vuln;
};

static const ResValue res_values[] = {
    { IMM_WEAPON,                         "weapon",    135, 404, -202 },
    { IMM_SPELL | IMM_MAGIC | IMM_PRAYER, "spell",     50,  150, -75 },
    { IMM_BASH,                           "bash",      69,  208, -104 },
    { IMM_PIERCE,                         "pierce",    33,  99,  -50 },
    { IMM_SLASH,                          "slash",     32,  96,  -48 },
    { IMM_FIRE,                           "fire",      25,  74,  -37 },
    { IMM_ENERGY,                         "energy",    18,  55,  -28 },
    { IMM_NEGATIVE,                       "negative",  18,  55,  -28 },
    { IMM_LIGHTNING,                      "lightning", 13,  40,  -20 },
    { IMM_ACID,                           "acid",      13,  40,  -20 },
    { IMM_HOLY,                           "holy",      13,  40,  -20 },
    { IMM_COLD,                           "cold",      13,  40,  -20 },
    { IMM_POISON,                         "poison",    13,  40,  -20 },
    { IMM_CHARM,                          "charm",     10,  30,  -20 },
    { IMM_MENTAL,                         "mental",    17,  50,  -25 },
    { IMM_DISEASE,                        "disease",   10,  30,  -20 },
    { IMM_DROWNING,                       "drowning",  10,  30,  -20 },
    { IMM_LIGHT,                          "light",     10,  30,  -20 },
    { IMM_SOUND,                          "sound",     10,  30,  -20 },
    { IMM_SUMMON,                         "summon",    10,  30,  -20 },
    { IMM_IRON,                           "iron",      10,  30,  -20 },
    { IMM_WOOD,                           "wood",      10,  30,  -20 },
    { IMM_SILVER,                         "silver",    10,  30,  -20 },
    { IMM_MITHRIL,                        "mithril",   10,  30,  -20 },
};

static double res_column(const ResValue &rv, int kind)
{
    double def = kind == 1 ? rv.imm : (kind == 2 ? rv.vuln : rv.res);
    return item_value("res", rv.key, def, kind == 1 ? 1 : (kind == 2 ? 2 : 0));
}

double item_res_points(bitstring_t bits, int kind)
{
    double s = 0;
    for (auto const &rv: res_values)
        if (bits & rv.mask)
            s += res_column(rv, kind);
    return s;
}

double item_res_points_fit(bitstring_t bits, int kind, bitstring_t ownedImm, bitstring_t ownedRes)
{
    double s = 0;

    for (auto const &rv: res_values) {
        if (!(bits & rv.mask))
            continue;

        bool imm = (ownedImm & rv.mask) != 0;
        bool res = (ownedRes & rv.mask) != 0;

        if (imm)
            continue;                    // immune wins over anything an item adds
        if (kind == 1)
            s += res_column(rv, 1) - (res ? res_column(rv, 0) : 0);
        else if (kind == 0) {
            if (!res)
                s += res_column(rv, 0);  // resists do not stack
        }
        else
            s += res_column(rv, 2);
    }

    return s;
}

double item_res_vuln_bonus(bitstring_t bits, int kind, bitstring_t vuln, bitstring_t ownedImm, bitstring_t ownedRes)
{
    if (kind != 0 && kind != 1)
        return 0;

    double s = 0;
    for (auto const &rv: res_values) {
        if (!(bits & rv.mask) || !(vuln & rv.mask))
            continue;
        if ((ownedImm | ownedRes) & rv.mask)
            continue;                    // already cancelled outside this item
        s += res_column(rv, kind) * 0.5;
    }
    return s;
}

double item_fit_stat(int base, int delta, int cap)
{
    int before = URANGE(MIN_STAT, base, cap);
    int after  = URANGE(MIN_STAT, base + delta, cap);
    return after - before;
}

bool item_fit_self_cast(Character *ch, const char *skillName)
{
    if (ch == 0)
        return false;
    Skill *sk = skillManager->findExisting(skillName);
    return sk != 0 && sk->available(ch);
}

static const char *shield_spells[] = { "sanctuary", "stardust", "dark shroud" };

bool item_is_shield_spell(const char *spell)
{
    if (spell == 0)
        return false;
    for (auto const name: shield_spells)
        if (strcmp(spell, name) == 0)
            return true;
    return false;
}

bool item_shield_self_cast(Character *ch, const ItemSelfCast &selfCast)
{
    if (ch == 0)
        return false;
    for (auto const name: shield_spells)
        if (item_fit_spell(ch, name) > 0 && selfCast(name))
            return true;
    return false;
}

double item_fit_weapon_skill(Character *ch, int weaponSn)
{
    int pct = ch != 0 ? ch->getSkill(weaponSn) : 100;
    return (20 + pct) / 100.0;
}

double item_fit_material(Character *ch, const DLString &material)
{
    if (ch == 0)
        return 1.0;
    const material_t *m = material_by_name(material);
    if (m && IS_SET(m->type, material_types_forbidden(ch)))
        return 0.0;
    return 1.0;
}

double item_fit_alignment(Character *ch, const DLString &weaponFlag)
{
    if (ch == 0)
        return 1.0;
    if (weaponFlag == "holy")
        return IS_GOOD(ch) ? 1.0 : 0.0;
    // flag.points_by_level prices vorpal for a good wielder (1% per hit beheads);
    // anyone else beheads at 0.5% (onehit_undef.cpp damEffectVorpal).
    if (weaponFlag == "vorpal")
        return IS_GOOD(ch) ? 1.0 : 0.5;
    if (weaponFlag == "vampiric")
        return IS_EVIL(ch) ? 1.0 : 0.0;
    return 1.0;
}

static bool align_in_band(int align, const Json::Value &band)
{
    return band.isArray() && band.size() == 2
        && align >= band[0u].asInt() && align <= band[1u].asInt();
}

double item_fit_spell(Character *ch, const char *spell)
{
    if (ch == 0 || spell == 0)
        return 1.0;
    const Json::Value &map = item_value_object("shared", "spell_align");
    if (!map.isObject() || !map.isMember(spell))
        return 1.0;
    // [lo, hi] (the affix align convention) or a list of such bands.
    const Json::Value &bands = map[spell];
    int align = ch->getAlignment();
    if (bands.isArray() && bands.size() > 0 && bands[0u].isArray()) {
        for (auto const &band: bands)
            if (align_in_band(align, band))
                return 1.0;
        return 0.0;
    }
    return align_in_band(align, bands) ? 1.0 : 0.0;
}

/*
 * What an item carries outside its affect list (P6).
 */
static const Json::Value *affix_entry(const char *section, const DLString &value)
{
    const Json::Value &all = item_affixes_config();
    if (!all.isObject() || !all.isMember(section))
        return 0;
    const Json::Value &values = all[section]["values"];
    if (!values.isArray())
        return 0;
    for (auto const &affix: values)
        if (affix["value"].asString() == value)
            return &affix;
    return 0;
}

double item_weapon_flag_points(int weaponFlags, int level, bool caster, Character *target)
{
    const Json::Value &all = item_affixes_config();
    if (weaponFlags == 0 || !all.isObject() || !all.isMember("flag"))
        return 0;

    double s = 0;
    for (auto const &affix: all["flag"]["values"]) {
        if (!affix.isMember("points_by_level"))
            continue;
        // FlagTable values are bit NUMBERS (flaming = 0), not masks.
        DLString name = affix["value"].asString();
        bitnumber_t bit = weapon_type2.value(name);
        if (bit == (bitnumber_t)NO_FLAG || !Bitstring(weaponFlags).isSetBitNumber(bit))
            continue;
        s += item_points_by_level(affix["points_by_level"], level, caster ? 1 : -1)
             * item_fit_alignment(target, name);
    }
    return s;
}

double item_detect_points(bitstring_t bits, bool caster, Character *target)
{
    return item_detect_points(bits, caster, target,
                              [target](const char *spell) { return item_fit_self_cast(target, spell); });
}

double item_detect_points(bitstring_t bits, bool caster, Character *target,
                          const ItemSelfCast &selfCast)
{
    double s = 0;
    for (int i = 0; i < detect_flags.size; i++) {
        if (!Bitstring(bits).isSetBitNumber(detect_flags.fields[i].value))
            continue;
        const char *name = detect_flags.fields[i].name;
        double base = item_value("detects", name, 0, caster ? 1 : 0);
        if (base > 0 && target != 0) {
            DLString spell = DLString("detect ") + name;
            if (selfCast(spell.c_str()) || selfCast(name))
                base *= 0.1;
        }
        s += base;
    }
    return s;
}

double item_extra_points(bitstring_t bits, bool caster)
{
    double s = 0;
    for (int i = 0; i < extra_flags.size; i++) {
        if (Bitstring(bits).isSetBitNumber(extra_flags.fields[i].value))
            s += item_value("extras", extra_flags.fields[i].name, 0, caster ? 1 : 0);
    }
    return s;
}

double item_material_points(const DLString &material, int level, bool caster)
{
    if (material.empty())
        return 0;
    // The flat durability price is in points at materials_ref_level: scale it by
    // one M at the item's level, so it weighs on cheap gear as much as on dear gear.
    double flat = item_value("materials", material.c_str(), 0, caster ? 1 : 0);
    if (flat != 0) {
        int ref = (int)item_value("shared", "materials_ref_level", 50);
        double refM = item_one_m(ref, caster);
        if (refM > 0)
            flat *= item_one_m(level, caster) / refM;
    }
    return flat + item_points_by_level(item_value_object("materials_combat", material.c_str()), level);
}

double item_wornbuff_points(const DLString &buff, int level, bool caster)
{
    const Json::Value *affix = affix_entry("worn_buff", buff);
    if (affix == 0 || !affix->isMember("points_by_level"))
        return 0;
    return item_points_by_level((*affix)["points_by_level"], level, caster ? 1 : 0);
}

static ItemSpellTierFn spellTierFn = 0;

void item_set_spell_tier_fn(ItemSpellTierFn fn)
{
    spellTierFn = fn;
}

double item_override_level_scale(const DLString &spell, int level)
{
    double ref = spell_combat_level_ref();
    if (spellTierFn != 0) {
        double atRef = spellTierFn(spell, (int)ref);
        if (atRef > 0)
            return spellTierFn(spell, level) / atRef;
    }
    return level / ref;
}

double item_proc_points(const DLString &spell, double chance, double count, int level, bool caster)
{
    if (chance <= 0)
        return 0;
    if (count <= 0)
        count = 1;
    if (count > 10)          // the firing cap (ocombatcast_fight)
        count = 10;

    double v = spell_combat_value(spell);
    if (v > 0)
        v *= item_override_level_scale(spell, level);
    else if (spellTierFn != 0)
        v = spellTierFn(spell, level) * spell_combat_save_factor();
    if (v <= 0)
        return 0;

    return item_combat_points(v * chance / 100.0 * count, 0, level, caster);
}
