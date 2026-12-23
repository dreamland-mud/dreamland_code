/* $Id: fight.h,v 1.1.2.10 2010-09-01 21:20:44 rufina Exp $
 *
 * ruffina, 2004
 */

#ifndef FIGHT_H
#define FIGHT_H

#include <stdio.h>

#include "bitstring.h"
#include "fight_position.h"
#include "fight_safe.h"
#include "weapons.h"
#include "attacks.h"
#include "damageflags.h"
#include "follow_utils.h"
#include "wearloc_utils.h"

class Character;
class PCharacter;
class NPCharacter;
class Object;
class Skill;
class Affect;
class Profession;

/* fight.cpp */
void        violence_update( );
void        multi_hit( Character *ch, Character *victim, string command = "" );
void        multi_hit_nocatch( Character *ch, Character *victim, string command = "" );
bool        next_attack( Character *ch, Character *victim, Skill &skill, int coef );
int         next_attack_chance( Character *ch, Skill &skill, int coef );
int         roll_extra_attacks( Character *ch );
void        one_hit( Character *ch, Character* victim, bool secondary = false, string command = "" );
void        one_hit_nocatch( Character *ch, Character* victim, bool secondary = false, string command = "" );
/* One primary-hand swing as attack (weapon_flags value): weapon dice, procs,
 * hit roll and defenses as usual, only the attack type and its noun differ. */
void        one_hit_attack( Character *ch, Character* victim, int attack, bool secondary = false );
void        one_hit_sure( Character *ch, Character* victim, int attack, bool secondary = false );
bool        damage( Character *ch, Character *victim, int dam, int sn, int dam_type, bool show, bitstring_t dam_flag);
bool        damage_nocatch( Character *ch, Character *victim, int dam, int sn, int dam_type, bool show, bitstring_t dam_flag);
bool        damage( Affect *paf, Character *victim, int dam, int sn, int dam_type, bool show, bitstring_t dam_flag);
bool        damage_nocatch( Affect *paf, Character *victim, int dam, int sn, int dam_type, bool show, bitstring_t dam_flag);
void        rawdamage( Character *ch, Character *victim, int dam_type, int dam, bool show, const DLString &deathReason );
void        rawdamage_nocatch( Character *ch, Character *victim, int dam_type, int dam, bool show, const DLString &deathReason );
void        damage_to_obj(Character *ch,Object *wield, Object *worn, int damage);
/* fightspam-OFF: flush damage dealt between rounds (a cast/proc) as one summary
 * line now, before violence_update's per-round reset drops it. victim = target. */
void        fightspam_flush_between_rounds( Character *att, Character *victim );
/* >0 while violence_update runs its hit loop and summary: damage dealt then is
 * summarized by the round itself, so callers must not flush it on their own. */
extern int  fightspam_round_depth;
int        move_dec( Character *ch );
/* Skill cost level curve, fight/skill_cost.json "level_curve". A configured mana or
 * move cost is the price at the reference level (50): below it the cost is
 * cost x (level + add) / (ref + add), rounded up; above it the cost stays flat
 * unless open_above_ref is set. bar: SKILL_COST_MANA or SKILL_COST_MOVES. */
enum { SKILL_COST_MANA, SKILL_COST_MOVES };
int        skill_cost_at_level( int cost, int level, int bar );
/* The same for a character, by real level: players, NPCs and charmed pets alike.
 * A null ch pays the configured cost. */
int        skill_cost_curve( Character *ch, int cost, int bar );
/* The level the configured costs are priced at. */
int        skill_cost_ref_level( );
/* The move curve for reflex costs that already scale with level by hand (per-hit
 * moves, Fenia dodge, parry and blocks): never raised above the reference level.
 * roundUp: ceil (a shown, deterministic cost); otherwise the fraction is rolled. */
int        move_cost_discount( Character *ch, int cost, bool roundUp );
void damapply_class(Character *ch, int &dam);
int second_weapon_chance(Profession *prof, Object *weapon);
/* Same table keyed by weapon class (-1 = hand to hand), for a weapon not yet in hand. */
int second_weapon_chance_class(Profession *prof, int weaponClass);

/* parameterized skill weapon hit (onehit_weapon.cpp) */
void        skill_one_hit_nocatch( Character *ch, Character *victim, Skill *skill,
                                   int damDivisor, int thacCoeff, bool applyCounter, bool miss );
/* The same hit for a skill that made its own to-hit roll: it always lands, and the
 * weapon damage is scaled by damPct percent instead of the skill level. */
void        skill_sure_hit_nocatch( Character *ch, Character *victim, Skill *skill,
                                    int damPct, bool applyCounter );


void yell_panic( Character *ch, Character *victim, const char *msgBlind , const char *msg, const char *label = 0 );


/* gaining experience (fight_exp.cpp) */
void        group_gain( Character *ch, Character *victim, Character *realKiller = 0 );

/* death handling routines (fight_death.cpp) */
void        raw_kill( Character* victim, bitstring_t flags, Character* ch, const DLString &label, int damtype );
Object * bodypart_create( int vnum, Character *ch, Object *corpse );

/* subroutines (fight_subr.cpp) */
void        check_assist(Character *ch,Character *victim);
bool        check_stun( Character *ch, Character *victim ); 
bool        check_bare_hands( Character *ch );
void        check_bloodthirst( Character *ch );


#define IS_QUICK(ch) ((((ch)->is_npc() && IS_SET((ch)->getNPC()->off_flags,OFF_FAST)) \
                      || IS_AFFECTED((ch),AFF_HASTE)) && !IS_AFFECTED((ch),AFF_SLOW))

#define IS_SLOW(ch) (IS_AFFECTED((ch),AFF_SLOW) && !(((ch)->is_npc() && IS_SET((ch)->getNPC()->off_flags,OFF_FAST)) \
                      || IS_AFFECTED((ch),AFF_HASTE)))

// Temporary kill statistics.
typedef pair<int, time_t> kill_stat_t; // store total kills and last kill timestamp
typedef map<int, kill_stat_t> vnum_stat_t; // maps mob vnum to its kill data (total counter and last kill timestamp)
typedef map<DLString, vnum_stat_t> player_kill_stat_t; // maps player name to kill statistics for each mob vnum
extern player_kill_stat_t player_kill_stat;


// Invader's shadow life
#define        SHADOW_ACTIVE                50        
#define SHADOW(ch)            (HAS_SHADOW(ch) && number_percent() > SHADOW_ACTIVE)
#define HALF_SHADOW(ch)            (HAS_SHADOW(ch) && number_percent() > SHADOW_ACTIVE/2)
#define HAS_SHADOW(ch)            (!(ch)->is_npc() && (ch)->getPC()->shadow >= 0)


#endif
