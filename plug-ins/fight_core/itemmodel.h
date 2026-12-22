#ifndef ITEMMODEL_H
#define ITEMMODEL_H

/*
 * One item model (docs/plans/one-item-model.md): the base value of anything an item
 * carries, in gear-score points, plus the fit clauses that adjust it for one
 * character. The random item generators buy affixes with base points / one M; the
 * gear sage scores base points x fit. Weights and tables come from
 * config/fight/item_value.json (itemvalue.h); a missing key keeps today's constant.
 */
#include "dlstring.h"
#include "bitstring.h"
#include <functional>

namespace Json { class Value; }
class Character;
class Object;

/** Weight profiles of item_value.json. Melee and caster are the two columns the
 *  ruler M, the generators and the prices read. Agile is the gear sage's own: a sparse
 *  "agile" block whose missing keys fall back to "melee", and the melee column of
 *  every [melee, caster] table. */
enum ItemProfile {
    ITEM_PROFILE_MELEE = 0,
    ITEM_PROFILE_CASTER = 1,
    ITEM_PROFILE_AGILE = 2,
};

/** "caster" and "agile" by name, anything else (hybrid included) melee. */
ItemProfile item_profile_parse(const DLString &name);

/** Per-point weights of one profile. The char-dependent fields (spellFactor,
 *  heldFlags, curWeaponSwing, learn*) are the sage's to fill. */
struct ItemWeights {
    double hp = 0, mana = 0, manaGain = 0, healGain = 0, dr = 0, hr = 0, saves = 0;
    double weaponWeight = 0;   // per average weapon damage, split from dr so a caster
                               // can value a weapon's melee output below its damroll
    double stat[6] = {};       // str, int, wis, dex, con, cha
    bool   caster = false;     // the caster profile: every [melee, caster] table reads column 1
    ItemProfile profile = ITEM_PROFILE_MELEE;
    double acExotic = 0;       // share of incoming damage the exotic column answers
    double ac = 0, slevel = 0, level = 0, skillLevel = 0, skillLevelSkill = 0, move = 0, beats = 0, manaCost = 0;
    double spellFactor = 1.0;  // slevel discount for a char with few/no spells (0..1)
    double learnSkill = 0, learnGroup = 0, learnAll = 0;   // APPLY_LEARNED %, by scope
    // Points per 1% save chance at valueLevel (item_value.json shared.saves_pts_per_pct),
    // 0 when the table is missing. The sage's marginal svs price under saves model 1.
    double savesPerPct = 0;
    int valueLevel = -1;       // the level these weights were taken at (item_weights acLevel)
    // affect_flags the char already has for free (perma affects + worn gear OUTSIDE the
    // candidate's slot): a candidate re-granting one scores it 0. Sage-only.
    bitstring_t heldFlags = 0;
    // imm/res bits the char already has (race + perma affects + worn gear outside the
    // candidate's slot), for the "already have it" clause (decision 6). Model only.
    bitstring_t heldImm = 0, heldRes = 0;
    // Elements the char is vulnerable to (race, affects, vampire form), so a resist or
    // immunity that cancels the vuln is priced at what it really removes. Sage-only.
    bitstring_t charVuln = 0;
    // One swing of the char's wielded weapon in points, for a non-weapon item's
    // combathits. -1 = no usable weapon. Sage-only.
    double curWeaponSwing = -1.0;
    // Apply heldFlags/heldImm/heldRes to a WORN item too. Off for advice deltas (the worn
    // baseline keeps full price); on only for the percentile's flag-once kit totals.
    bool heldOnWorn = false;
    // Per-char price scales, sage-only (1.0 = no char, the generators' view):
    // mitScale lifts res/imm/vuln, sanctuary and protection for a pool above
    // shared.mitigation_ref_hp; manaScale shrinks +-mana for a pool above
    // shared.mana_ref_pool.
    double mitScale = 1.0, manaScale = 1.0;
};

/** Fill the profile weights. acLevel is the level the level-dependent weights (AC,
 *  saves_by_level) are taken at: the asking char's level in the sage, the item's level
 *  for a base price. */
void item_weights(ItemWeights &w, ItemProfile profile, int acLevel);

/** The two-column view: M, the generators and the prices call this one, so they can
 *  never read the agile block. */
void item_weights(ItemWeights &w, bool caster, int acLevel);

/** Value multiplier of +N% to one skill, item_value.json shared.learn_skill_value
 *  {skill name: mult}: a utility or economy skill is worth less than a combat one.
 *  1.0 for an unlisted skill. */
double item_learn_skill_mult(int sn);

/** Measure rolls at this level: level / slot factor, at least 1. */
int item_rolls(int level, const DLString &slot = DLString::emptyString);

/** One M in points: one roll set (dr + hr + 10 hp + 10 mana) x rolls (decision 2). */
double item_one_m(int level, bool caster, const DLString &slot = DLString::emptyString);

/** Tier budget multiplier by item level, item_value.json measure.level_curve
 *  {"level": mult, ...} interpolated; 1.0 when absent (decision 3). */
double item_level_curve(int level);

/** Gold value of a generated item: measure.cost_k x M x level (decision 14). */
int item_model_cost(int measureCm, int level);

/** Prop measure_cap: the top of the tier window a random roll filled, on the
 *  measure_m scale (level curve, two-hand share and armor profile included).
 *  0 removes it: a craft roll has no loot window, and a stale cap would lie. */
void stampMeasureCap(Object *obj, int cap);

/** {"20": v, "40": v, ...} interpolated at level, clamped at the ends; a value
 *  that is an array is read at col ([melee, caster]). 0 when empty. */
double item_points_by_level(const Json::Value &table, int level, int col = -1);

/** An affix's min_level / max_level window; absent = no limit (decisions 3, 4). */
bool item_level_window_ok(const Json::Value &affix, int level);

/** Base points of a plain numeric apply that needs no char (hp, dr, saves, ac,
 *  slevel, unscoped +level, move, beats...). Primary stats are flat weight x mod
 *  here; the sage resolves them through item_fit_stat. Scoped applies (skill or
 *  group +level / learned) and APPLY_NONE return 0: they only have a fit value. */
double item_apply_points(int location, int modifier, const ItemWeights &w);

/** Base points of one affect_flags bit, no fit (one profile column). With the model
 *  on and level >= 0, item_value.json flags_by_level wins over the flat flags table. */
double item_flag_base(bitstring_t flag, bool caster, int level = -1);

/** affect_flags bitvector with the sage's fit: a positive bit already held is 0,
 *  a positive bit the char can self-cast is 10%. target 0 / heldFlags 0 = base. */
double item_flag_points(bitstring_t bits, bool caster, Character *target, bitstring_t heldFlags,
                        int level = -1);

/** "Can the char cast this spell itself?" for the 10% self-cast discount. The plain
 *  overloads use item_fit_self_cast; the gear sage passes its own, slot-aware one so a
 *  skill granted only by the scored item's own slot does not discount the item. */
typedef std::function<bool(const char *)> ItemSelfCast;
double item_flag_points(bitstring_t bits, bool caster, Character *target, bitstring_t heldFlags,
                        int level, const ItemSelfCast &selfCast);

/*
 * What an item carries outside its affect list, in points (P6). Same prices the
 * generator buys with (item_affixes.json / item_value.json), so the sage's base score
 * of a generated item equals its measure_m.
 */
/** Weapon flags (value4 bits) from item_affixes.json flag.points_by_level. A flag
 *  with no entry is 0. target != 0 applies the alignment fit (item_fit_alignment). */
double item_weapon_flag_points(int weaponFlags, int level, bool caster, Character *target = 0);

/** detect_flags bits from item_value.json detects. target != 0: a detect the char
 *  can cast itself counts 10% (decision 11). */
double item_detect_points(bitstring_t bits, bool caster, Character *target = 0);
double item_detect_points(bitstring_t bits, bool caster, Character *target,
                          const ItemSelfCast &selfCast);

/** extra_flags bits priced in item_value.json extras (noremove, bless, anti_good...). */
double item_extra_points(bitstring_t bits, bool caster);

/** Material: durability (materials) + combat side by level (materials_combat). */
double item_material_points(const DLString &material, int level, bool caster);

/** A generated item's worn buff from item_affixes.json worn_buff.points_by_level. */
double item_wornbuff_points(const DLString &buff, int level, bool caster);

/** A combat spell proc: expected damage per round (spell_combat_value override scaled
 *  to the item level by item_override_level_scale, else the spell's damage tier at the
 *  item level x save factor) x chance% x count, through item_combat_points (decision 9). */
double item_proc_points(const DLString &spell, double chance, double count, int level, bool caster);

/** Level scale for a spell_combat_value override, priced at _level_ref: the spell's own
 *  damage-tier curve tier(level)/tier(ref) when it has a tier, so an override grows like
 *  the tier-derived nukes it sits next to; level/ref for a tierless spell (heals, buffs). */
double item_override_level_scale(const DLString &spell, int level);

/** Damage-tier lookup lives in skills_impl, which registers it here on load and
 *  clears it on unload. Unset -> procs without an override value score 0. */
typedef double (*ItemSpellTierFn)(const DLString &spell, int level);
void item_set_spell_tier_fn(ItemSpellTierFn fn);

/** res/imm/vuln bitvector, kind 0 res / 1 imm / 2 vuln, no fit. */
double item_res_points(bitstring_t bits, int kind);

/** Same with the "already have it" clause (decision 6), combined the way
 *  immunity.cpp resolves: immune wins, a second resist adds nothing, an immunity
 *  over an owned resist is worth the difference. ownedImm/ownedRes are the char's
 *  flags WITHOUT the item being replaced. Vulns keep their base unless immune. */
double item_res_points_fit(bitstring_t bits, int kind, bitstring_t ownedImm, bitstring_t ownedRes);

/** Extra points for a resist/immunity (kind 0/1) on an element the char is vulnerable
 *  to and holds no resist or immunity for outside this item. Vuln adds half the damage
 *  and resist + vuln resolve to normal (immunity.cpp), so cancelling it removes half the
 *  base damage where a plain resist removes a third: the bonus is half the base price. */
double item_res_vuln_bonus(bitstring_t bits, int kind, bitstring_t vuln, bitstring_t ownedImm, bitstring_t ownedRes);

/*
 * Combat-effect model (decisions 8, 9, 12, 15). The reference player comes from
 * config/fight/pc_baseline.json (p50 of active PCs by level band, interpolated).
 */
/** Reference player's damage per landed hit, max hp and median round damage. A
 *  caster's round adds one nuke per round (pc_baseline caster.spell_round, Q1-B). */
double item_pc_dmg(int level, bool caster);
double item_pc_hp(int level, bool caster);
double item_pc_round(int level, bool caster);

/** Points of a combat effect at this level: dmgPerRound extra damage per round
 *  (x = its share of the median round, worth x * dmg damroll per landed hit) plus
 *  control f = share of incoming damage removed (worth hp * f / (1 - f) hp).
 *  0 when pc_baseline.json is missing. Same formula as scripts/item-combat-model.py. */
double item_combat_points(double dmgPerRound, double controlShare, int level, bool caster);

/*
 * Fit clauses.
 */
/** Stat points actually gained: base + delta clamped to [MIN_STAT, cap]. */
double item_fit_stat(int base, int delta, int cap);

/** The char knows this spell/skill, so a gear copy of its buff is worth 10%. */
bool item_fit_self_cast(Character *ch, const char *skillName);

/** Sanctuary, stardust and dark shroud are one shield: the spell code refuses any of
 *  them while another is up (sanctuary checkActors), and damage.cpp protectSanctuary
 *  applies only one. */
bool item_is_shield_spell(const char *spell);

/** The char can raise some shield of that family itself, one its alignment lets work:
 *  a gear shield of any kind is then worth 10%. */
bool item_shield_self_cast(Character *ch, const ItemSelfCast &selfCast);

/** Landed share of weapon dice at the char's skill: (20 + skill%) / 100. */
double item_fit_weapon_skill(Character *ch, int weaponSn);

/** A material the char may not wear (druid + metal) is worth nothing: 0 or 1. */
double item_fit_material(Character *ch, const DLString &material);

/** Weapon flag alignment clause (decision 8): holy needs a good owner, vorpal is
 *  worth x2 to a good one, vampiric only to an evil one. Multiplier. */
double item_fit_alignment(Character *ch, const DLString &weaponFlag);

/** Worn spell alignment clause: item_value.json shared.spell_align {spell: [lo, hi]
 *  or [[lo, hi], ...]} lists spells whose effect works only inside those alignment
 *  bands (dark shroud: evil only). 0 outside, 1 inside, unlisted spell or no ch. */
double item_fit_spell(Character *ch, const char *spell);

#endif
