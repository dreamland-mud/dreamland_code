/* $Id: damage.h,v 1.1.2.4 2008/05/27 21:30:03 rufina Exp $
 * 
 * ruffina, 2004
 */
#ifndef __DAMAGE_H__
#define __DAMAGE_H__

#include <stdarg.h>
#include "dlstring.h"
#include "bitstring.h"
#include "lang.h"
#include "multimessage.h"
#include "fight_exception.h"
#include "eventbus.h"

class Character;
class Object;
class Affect;

/* Nominative damage-class noun in the viewer's language (Trello AXqNSTVz).
 * RU falls back to the inflected damage_table noun; en/ua come from
 * config/fight/damage_nouns.json. Defined in damage_impl.cpp. */
DLString damage_noun(int dam_type, lang_t lang);

/* Gear advisor combat-proc scoring (COMBAT_PROC_SCORING.md). A spell's expected
 * combat value is now damage-based: clean damage nukes derive it from their
 * <tier> (spell_proc_tier_value, feniaskillaction.cpp), and only spells that do
 * NOT follow their tier carry an explicit override in the "overrides" map of
 * config/fight/spell_combat_value.json -- spell_combat_value returns that
 * override or 0 when there is none. _global maps expected-damage units to the
 * gear-score currency, _level_ref is the reference item level, _save_factor is
 * the average damage multiplier applied to tier-derived values for a target's
 * saving throw. Defined in damage_impl.cpp. */
double spell_combat_value(const DLString &spell);
double spell_combat_global();
double spell_combat_level_ref();
double spell_combat_save_factor();
/* Extra-melee-attack procs (<props>combathits</props>): _hit_value is the expected
 * damage of one extra swing at _level_ref (rider-inclusive), _round_attacks is how
 * many swings a multi_hit (a whole extra round) is worth. Both Kit-tuned live. */
double spell_combat_hit_value();
double spell_combat_round_attacks();

/* >0 while a player-typed cast is running (ccast). Hits inside it count as
 * "in combat" for the fightspam-OFF summary even with no fight started, e.g. a
 * spell cast into the next room. Defined in damage.cpp. */
extern int fightspam_cast_depth;

/* Bumped once per player-typed cast (ccast), so per-cast messages that a
 * multi-hit spell would repeat can be shown once. Defined in damage.cpp. */
extern long fightspam_cast_serial;

/* >0 while a Fenia ch.spell() runs (item procs). Like fightspam_cast_depth it
 * lets a multi-hit spell show its save hint once per cast, but it does not
 * change how damage lines are gated. Defined in damage.cpp. */
extern int save_hint_scope;

class Damage {
public:
    Damage( Character *ch, Character *victim, int dam_type, int dam, bitstring_t dam_flag = 0 );
    Damage( Affect *paf, Character *victim, int dam_type, int dam, bitstring_t dam_flag = 0 );
    
    bool hit( bool show );
    
    virtual bool canDamage( );
    void adjustFollowers( );
    bool adjustMasterAttack( );
    void adjustPosition( );
    void adjustFighting( );
    void adjustVisibility( );
    void adjustAdrenaline( );
    void adjustDeathTime( );
    
    virtual void calcDamage( );
    /** The whole protection chain, armor last. Every damage path that protects
     *  runs this, but for one: OneHit::protectBlow keeps a shorter copy for a
     *  dagger that goes past shields. A new protection must be weighed there too. */
    void protectAll( );
    void protectMaterial( Object * );
    void protectSanctuary( );
    void protectAlign( );
    void protectTemperature( );
    void protectImmune( );
    void protectRazer( ); 
    void protectArmor( );
    virtual void protectResistance( );
    virtual void protectPrayer( );

    virtual void priorDamageEffects( );
    virtual void postDamageEffects( );


    void inflictDamage( );
    void soundDamage( int before );
    void handlePosition( );

    /** Whether this damage rouses a sleeping victim where it lands. True for spells,
     *  traps and affects; a melee round defers it to the end (stand_up_after_round),
     *  so that every strike of it still gets the sleeping victim's damage bonus.
     */
    virtual bool wakesSleepingVictim( ) const { return true; }

    virtual void reportState( );
    bool checkRetreat( );
    void handleDeath( );

    virtual void message( ) = 0;

    inline int getDamage() const { return dam; }
    
protected:
    void msgVict( const char *fmt, ... );
    void msgRoom( const char *fmt, ... );
    void msgChar( const char *fmt, ... );
    // Trilinguality (Trello 2594): MultiMessage overloads. The frame resolves
    // per recipient in viewerLang(to), and the spliced damage verb resolves in
    // the same language (RU stays byte-identical -- the RU verb tables live in
    // C++, EN/UA layer from config/fight/damage_verbs.json with RU fallback).
    void msgVict( const MultiMessage &fmt, ... );
    void msgRoom( const MultiMessage &fmt, ... );
    void msgChar( const MultiMessage &fmt, ... );
    virtual int msgNoSpamBit( );
    bool canSeeMessage(Character *to);
    void msgEcho(Character *to, const char *f, va_list va);
    void msgEcho(Character *to, const MultiMessage &f, va_list va);
    void msgEchoImpl(Character *to, const DLString &fmt, lang_t lang, va_list va);
    void msgOldFormat( bool vs, char *buf, lang_t lang );
    void msgNewFormat( bool vs, char *buf, lang_t lang );
    char msgPunct( );

    virtual bool mprog_immune();
    virtual bool mprog_hit();

    /** Attacker's hitroll as it pierces armor. No weapon skill outside melee. */
    virtual double hitrollEff( ) const;

    void init(Character *ch, Character *victim, int dam_type, int dam, bitstring_t dam_flag);

protected:
    Character *ch;
    Character *victim;
    Character *killer;
    Affect *paf;
    
    int dam_type;
    int dam;
    bool immune;
    // Zeroed by a Fenia onImmune block (shield, flux state, dark shroud...):
    // keeps the "powerless" message, but is no immunity of the victim.
    bool blocked;
    bitstring_t dam_flag;
    
    // What to pass to the death handler as source of death.
    DLString deathReason;

    // Armor the victim adds for this blow only (armor use).
    int defenseBonus;

    // Damage over time from an affect (bleeding, poison...): a tick that
    // protections cut to 0 prints nothing instead of a "miss".
    bool fromAffect;
};

struct CharDeathEvent : public Event {
    CharDeathEvent(Character *victim, Character *killer, bitstring_t flags, const DLString &label, int damtype);
    Character *victim;
    Character *killer;
    bitstring_t flags;
    DLString label;
    int damtype;
};

#endif


