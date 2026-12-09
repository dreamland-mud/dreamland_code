/* $Id: damage.cpp,v 1.1.2.16 2010-09-01 21:20:44 rufina Exp $
 * 
 * ruffina, 2004
 */
#include <string.h>

#include "damage.h"
#include "descriptor.h"
#include "damagelog.h"
#include "damageflags.h"

#include "logstream.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "affect.h"
#include "affecthandler.h"
#include "skillreference.h"
#include "skill.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "fenia_utils.h"
#include "fight_extract.h"
#include "object.h"
#include "room.h"
#include "affect.h"

#include "dreamland.h"
#include "loadsave.h"
#include "interp.h"
#include "act.h"
#include "wiznet.h"
#include "occupations.h"

#include "merc.h"
#include "vnum.h"
#include "follow_utils.h"
#include "fight_safe.h"
#include "fight_position.h"
#include "fight_exception.h"
#include "profflags.h"
#include "immunity.h"
#include "material.h"
#include "configurable.h"
#include "tohit.h"
#include "stats_apply.h"
#include "debug_utils.h"
#include "def.h"
#include "l10n.h"
#include "msp.h"

GSN(resistance);
GSN(dark_shroud);
GSN(protection_heat);
GSN(protection_cold);
GSN(liturgy);
GSN(stardust);
PROF(cleric);
PROF(samurai);
PROF(warrior);

void do_visible( Character * );

CharDeathEvent::CharDeathEvent(Character *victim, Character *killer, bitstring_t flags, const DLString &label, int damtype) 
{
    this->victim = victim;
    this->killer = killer;    
    this->flags = flags;
    this->label = label;
    this->damtype = damtype;
}

/*-----------------------------------------------------------------------------
 * Damage 
 *----------------------------------------------------------------------------*/
Damage::Damage( Character *ch, Character *victim, int dam_type, int dam, bitstring_t dam_flag )
{
    this->paf = 0;
    init(ch, victim, dam_type, dam, dam_flag);
}

Damage::Damage( Affect *paf, Character *victim, int dam_type, int dam, bitstring_t dam_flag )
{
    // If there was a mob or a player among affect's sources, consider them to be the attacker.
    // Otherwise default to self-inflicted damage.
    Character *pafOwner = paf->sources.getOwner();
    Character *attacker;
    if (pafOwner) {
        attacker = pafOwner;
        this->paf = paf;
    } else {
        attacker = victim;
        this->paf = 0;
    }

    init(attacker, victim, dam_type, dam, dam_flag);
    fromAffect = true;
}

void Damage::init(Character *ch, Character *victim, int dam_type, int dam, bitstring_t dam_flag)
{
    this->ch = ch;
    this->victim = victim;
    this->dam_type = dam_type;
    this->dam = dam;
    this->dam_flag = dam_flag;
    
    killer = ch;
    immune = false;
    blocked = false;
    deathReason = "damage";
    defenseBonus = 0;
    fromAffect = false;
}

int fightspam_cast_depth = 0;
long fightspam_cast_serial = 0;
int save_hint_scope = 0;

bool Damage::hit( bool show )
{
    if (!canDamage( ))
        return false;

    calcDamage( );
    priorDamageEffects( );

    // A negative amount would heal the victim and print as a miss with a
    // negative number.
    if (dam < 0)
        dam = 0;

    // Accumulate for the per-round fightspam-OFF summary (emitted by violence_update).
    // Out of combat the hit prints its own line instead (canSeeMessage), so it must
    // not reach a summary as well.
    if (dam > 0 && ch != 0
        && (ch->fighting != 0 || victim->fighting != 0 || fightspam_cast_depth > 0))
        ch->addRoundDamage( victim, dam );

    // Same summary, immune hits: the line says which damage types bounced off.
    if (immune && !blocked && ch != 0 && dam_type >= 0 && dam_type < 32
        && (ch->fighting != 0 || victim->fighting != 0 || fightspam_cast_depth > 0))
        ch->roundImmune |= 1u << dam_type;

    if (show && !(fromAffect && dam == 0 && !immune))
        message( );

    if (dam == 0)
        return false;

    inflictDamage( );
    postDamageEffects( );
    mprog_hit();
    handlePosition( );
    checkRetreat( );
    return true;
}

void Damage::priorDamageEffects( )
{
}

bool Damage::mprog_hit()
{
    DLString damType = damage_table.name( dam_type );
    
    FENIA_CALL( victim, "Hit", "CisO", ch, dam, damType.c_str( ), NULL );
    FENIA_NDX_CALL( victim->getNPC( ), "Hit", "CCisO", victim, ch, dam, damType.c_str( ), NULL );

    // Skins and thorns answer blows, not damage over time: a bleed or poison
    // tick must not spend a stone skin charge or prick the affect's owner.
    if (fromAffect)
        return false;

    for (auto &paf: victim->affected.findAllWithHandler())
        if (paf->type->getAffect() && paf->type->getAffect()->onHit(SpellTarget::Pointer(NEW, victim), paf, ch, dam, damType.c_str(), NULL))
            return true;

    return false;
}

void Damage::postDamageEffects( )
{
}

bool Damage::canDamage( )
{
    if (victim->position == POS_DEAD)
        return false;

    if (victim->in_room && IS_SET(victim->in_room->room_flags, ROOM_NO_DAMAGE)) 
        return false;
    
    if (is_safe( ch, victim ))
        return false;
    
    if (paf) {
        adjustAdrenaline();
        return true;
    }
        
    adjustPosition( );
    adjustFighting( );
    
    if (adjustMasterAttack( ))
        return false;

    adjustFollowers( );
    adjustDeathTime( );
    adjustAdrenaline( );
    adjustVisibility( );
    return true;
}

void Damage::adjustPosition( )
{
    if (ch == victim)
        return;

    if (!ch->in_room || ch->in_room != victim->in_room)
        return;

    // Players take turn attacking first, then mobs: adjustPosition() is called for each strike.
    // Character should stand up when they're attacking and have initiative.
    // If prone mob hits player, mob should stand up immediately (if the wait is over).
    // If prone player hits mob, player should stand up immediately (if the wait is over).
    if (ch->wait < 1 && ch->position > POS_STUNNED && ch->position < POS_FIGHTING) {
        if ( (IS_AFFECTED(ch, AFF_STUN)) ||
            (IS_AFFECTED(ch, AFF_WEAK_STUN) && number_percent( ) < 50) ||
            (ch->daze > 0 && number_percent( ) < 25) )
            return;    // Can't stand up if stunned, 50% chance if weak_stun, 75% chance if dazed

        switch (ch->in_room->getSectorType()) {
            case SECT_AIR:
                ch->pecho(_("{1{CТы кувыркаешься в воздухе, поворачиваясь к противнику и готовясь к атаке.{2"));
                ch->recho(_("{1{C%1$^C1 кувырка%1$nется|ются в воздухе, поворачиваясь к противнику и готовясь к атаке.{2"), ch);
                break;
            case SECT_WATER_SWIM:
                ch->pecho(_("{1{BТы встаешь на мелководье и отряхиваешься, готовясь атаковать.{2"));
                ch->recho(_("{1{B%1$^C1 вста%1$nет|ют на мелководье и отряхива%1$nется|ются, готовясь атаковать.{2"), ch);
                break;
            case SECT_WATER_NOSWIM:
                ch->pecho(_("{1{BТы всплываешь и поворачиваешься к противнику, готовясь к атаке.{2"));
                ch->recho(_("{1{B%1$^C1 всплыва%1$nет|ют и поворачива%1$nется|ются к противнику, готовясь к атаке.{2"), ch);
                break;
            case SECT_UNDERWATER:
                ch->pecho(_("{1{bТы кувыркаешься под водой, поворачиваясь к противнику и готовясь к атаке.{2"));
                ch->recho(_("{1{b%1$^C1 кувырка%1$nется|ются под водой, поворачиваясь к противнику и готовясь к атаке.{2"), ch);
                break;
            default:
                ch->pecho(_("{1{WТы поднимаешься и встаешь, готовясь атаковать.{2"));
                ch->recho(_("{1%1$^C1 {Wподнима%1$nется|ются и вста%1$nет|ют, готовясь атаковать.{2"), ch);
                break;
        }
        
        stand_up_to_fight( ch );
        return;
    }
    // Don't adjust position for the victim.
    // If player hits prone mob, mob should stand up later in this round (when mob is ch).
    // If mob hits prone player, player should stand up only in the next round (when player is ch).
    // If player hits prone player, prone player should not stand up.
}


static bool mprog_attack( Character *rch, Character *ch, Character *victim )
{
    FENIA_CALL( rch, "Attack", "CC", ch, victim );
    FENIA_NDX_CALL( rch->getNPC( ), "Attack", "CCC", rch, ch, victim );
    return false;
}

static void rprog_attack( Character *ch, Character *victim )
{
    Character *rch, *rch_next;
    
    for (rch = ch->in_room->people; rch; rch = rch_next) {
        rch_next = rch->next_in_room;
        mprog_attack( rch, ch, victim );        
    }

    if (ch->in_room != victim->in_room)
        for (rch = victim->in_room->people; rch; rch = rch_next) {
            rch_next = rch->next_in_room;
            mprog_attack( rch, ch, victim );        
        }
}

void Damage::adjustFighting( )
{
    if (ch != victim && victim->position > POS_STUNNED) {
        // Here and not in set_fighting: only this spot knows who swung first,
        // and it runs before the victim's set_fighting plays combat/start.
        if (ch->fighting != victim)
            sound_pk_attacked( ch, victim );

        // Do not put the victim on their feet here. Someone caught lying, sitting or
        // asleep takes the attacker's whole round at the position penalty, and gets up
        // at the end of it -- see stand_up_after_round.
        if (victim->fighting == 0)
            set_fighting( victim, ch, false );

        if (ch->fighting == 0) {
            set_fighting( ch, victim );
            rprog_attack( ch, victim );
        }
    }

    if (ch->isDead( ) || victim->isDead( ))
        throw VictimDeathException( );
}

void Damage::adjustFollowers( )
{
    if (ch == victim)
        return;

    if (victim->master == ch)
        follower_stop(victim);

    if (ch->master == victim)
        follower_stop(ch);

    if (victim->mount == ch) 
        victim->dismount( );
}

/*
 * Remove (P)rotected
 */
void Damage::adjustDeathTime( )
{
    // Dealing damage costs the attacker their post-death protection, but hurting
    // yourself is not an attack: a burning item, a trap or a backfired spell must
    // not strip (P) from the very character it just protected.
    if (ch == victim)
        return;

    UNSET_DEATH_TIME(ch);
}

void Damage::adjustAdrenaline( )
{
    set_violent( ch, victim, false );
}

/*
 * No one in combat can sneak, hide, or be invis or camoed.
 */
void Damage::adjustVisibility( )
{
    do_visible( ch );
}

/*
 * If victim is charmed, ch might attack victim's master. The cheap gates stay
 * here so Fenia is asked only for a mob hitting a charmed NPC whose master
 * stands awake in the room.
 */
bool Damage::adjustMasterAttack( )
{
    if (victim == ch)
        return false;

    if (!IS_AWAKE(victim))
        return false;

    if (!ch->is_npc() || !victim->is_npc())
        return false;

    if (!IS_CHARMED(victim))
        return false;

    // A charmed follower can outlive its master, e.g. when the master is extracted.
    if (victim->master == 0)
        return false;

    // Only switch onto a master who can notice the fight. Dropping an unconscious
    // owner into combat makes set_fighting strip their sleep, which undoes the very
    // blackjack that put them there -- see the awake check on the follower above.
    if (!IS_AWAKE(victim->master))
        return false;

    if (victim->master->in_room != ch->in_room)
        return false;

    // The odds and the pet's hold live in Fenia (.tmp.cai.masterSwitch, global
    // onMasterSwitch). The switch stays here: fighting has no Fenia setter.
    if (!gprog("onMasterSwitch", "CC", ch, victim))
        return false;

    stop_fighting( ch, false );
    set_fighting( ch, victim->master );
    return true;
}

/*-----------------------------------------------------------------------------
 * Damage modifiers.
 *----------------------------------------------------------------------------*/
void Damage::protectMaterial( Object *obj )
{
    switch (material_immune( obj, victim )) {
    case RESIST_VULNERABLE:
        dam += dam / 2;
        break;
    case RESIST_RESISTANT:
        dam -= dam / 3;
        break;
    case RESIST_IMMUNE:
        dam = 0;
        immune = true;
        break;
    }
}
void Damage::protectSanctuary( ) 
{

    if (IS_AFFECTED(victim, AFF_SANCTUARY)) {
        dam /= 2;
    }
    else if (victim->isAffected(gsn_stardust)) {
        dam /= 2;
    }
    else if (victim->isAffected(gsn_dark_shroud)) {
        if (victim->is_npc( ) && mob_has_occupation( victim->getNPC( ), OCC_CLANGUARD ))
            dam /= 2;
        else
            dam = dam * 6 / 10;
    }
    else 
        protectResistance( );
}

void Damage::protectResistance( )
{
    if (victim->isAffected(gsn_resistance)) {
        dam -= ( dam * 2 / 5 );
    }
}

void Damage::protectAlign( )
{
    if (   (IS_AFFECTED(victim, AFF_PROTECT_EVIL) && IS_EVIL(ch) && !IS_NEUTRAL(victim))
        || (IS_AFFECTED(victim, AFF_PROTECT_GOOD) && IS_GOOD(ch) && !IS_NEUTRAL(victim))) 
    {
        dam -= dam / 4;
    }
}

void Damage::protectTemperature( )
{
    if ( victim->isAffected(gsn_protection_heat)
        && (dam_type == DAM_FIRE) )
        dam -= dam / 4;

    if ( victim->isAffected(gsn_protection_cold)
        && ( dam_type == DAM_COLD) )
        dam -= dam / 4;
}

bool Damage::mprog_immune()
{
    DLString damType = damage_table.name(dam_type);
    FENIA_NUM_CALL(victim, "Immune", dam, "CisOis", ch, dam, damType.c_str(), NULL, dam_flag, "");
    FENIA_NDX_NUM_CALL(victim->getNPC(), "Immune", dam, "CCisOis", victim, ch, dam, damType.c_str(), NULL, dam_flag, "");

    for (auto &paf: victim->affected.findAllWithHandler())
        if (paf->type->getAffect() && paf->type->getAffect()->onImmune(SpellTarget::Pointer(NEW, victim), paf, ch, dam, damType.c_str(), NULL, dam_flag, ""))
            return true;

    return false; 
}

void Damage::protectImmune( )
{
    int old_dam = dam;

    if (mprog_immune()) {
        if (old_dam > 0 && dam == 0)
            immune = blocked = true;
        return;
    }

    switch(immune_check(victim, dam_type, dam_flag)) {
    case RESIST_IMMUNE:
        immune = true;
        dam = 0;
        break;
    case RESIST_RESISTANT:    
        dam -= dam/3;
        break;
    case RESIST_VULNERABLE:
        dam += dam/2;
        break;
    }
}

void Damage::protectRazer( )
{
    //By Razer - damage redusing
    if (dam > 10) dam = dam * 4 / 5;
}

void Damage::protectPrayer( )
{
    if (victim->isAffected( gsn_liturgy )) 
        dam -= dam * victim->getModifyLevel( ) / 1200;
}

void Damage::protectAll( )
{
    protectSanctuary( );
    protectAlign( );
    protectTemperature( );
    protectPrayer( );
    protectImmune( );
    protectRazer( ); // >8)
    protectArmor( );
}

void Damage::calcDamage( )
{
    protectAll( );
}

double Damage::hitrollEff( ) const
{
    return ch != 0 ? to_hit_hitroll_eff( ch, 100 ) : 0;
}

void Damage::protectArmor( )
{
    if (to_hit_model( ) != 1 || dam <= 0 || dam_type < 0)
        return;

    const ToHitConfig &cfg = to_hit_config( );
    DLString typeName = damage_table.name( dam_type );
    bool physical = cfg.physical_types.count( typeName ) > 0;
    int column;

    if (physical) {
        switch (dam_type) {
        case DAM_PIERCE: column = AC_PIERCE; break;
        case DAM_BASH:   column = AC_BASH;   break;
        case DAM_SLASH:  column = AC_SLASH;  break;
        default:         column = AC_EXOTIC; break;
        }
    }
    else if (cfg.exotic_types.count( typeName ) > 0)
        column = AC_EXOTIC;
    else
        return;

    int armor = GET_DEFENSE( victim, column ) + defenseBonus;
    int victimLevel = victim->getModifyLevel( );
    double reduction;

    if (physical)
        reduction = to_hit_reduction( armor, victimLevel, hitrollEff( ) );
    else
        reduction = to_hit_reduction_spell( armor, victimLevel,
                                            ch != 0 ? ch->getModifyLevel( ) : victimLevel );

    if (ch != 0) {
        Debug d( ch, "debug_onehit", "protectArmor" );
        d.log( armor, "armor" );
        d.log( reduction * 100, "reduction%" );
        d.log( dam, "dam before" );
    }

    // A bad dr_cap must not take a blow past zero: OneHit::hit would heal the victim.
    dam -= (int)(dam * URANGE( 0.0, reduction, 0.99 ));
}

/*-----------------------------------------------------------------------------
 * Inflict actual damage
 *----------------------------------------------------------------------------*/
void Damage::inflictDamage( )
{
    undig(victim);

    // log damages
    if (!ch->is_immortal( ) && !ch->is_npc( ) && dam > 2000) 
        wiznet( WIZ_DAMAGES, 0, 0, "%^C1 : повреждения более 2000 : %d", ch, dam );

    int before = victim->hit;
    victim->hit -= dam;
    damagelog_record( ch, victim, dam, before );
    
    if (victim->is_immortal( ))
        victim->hit = max( (int)victim->hit, 1 );

    soundDamage( before );
}

/*
 * MSP sounds for a hit that matters: a fifth of max hp in one blow, either
 * way, and the moment the victim's health drops under a fifth. A sound for
 * every hit would drown the ones that carry news.
 */
void Damage::soundDamage( int before )
{
    if (dam <= 0)
        return;

    if (!victim->is_npc( )) {
        int low = victim->max_hit / 5;

        if (before >= low && victim->hit < low)
            msp_sound( victim, "alert/lowhp", 100, 1, 80 );
        else if (dam > victim->max_hit / 5 && ch != victim)
            msp_sound( victim, msp_voice( "combat/hurt", victim ), 100, 1, 60 );

        // A boss's blow worth the hurt sound, survived on the last 5%.
        if (dam > victim->max_hit / 5 && ch != victim && ch->is_npc()
            && ch->getNPC()->getTier() <= 2 && victim->hit > 0 && victim->hit < victim->max_hit / 20)
            achievement( victim, "signature" );
    }

    if (ch != victim && !ch->is_npc( )
        && dam > victim->max_hit / 5
        && victim->getModifyLevel( ) >= ch->getModifyLevel( ))
        msp_sound( ch, "combat/crit", 100, 1, 60 );
}

/*-----------------------------------------------------------------------------
 * Inform the victim of his new state.
 *----------------------------------------------------------------------------*/
void Damage::reportState( )
{
    switch( victim->position.getValue( ) ) {
    case POS_MORTAL:
        oldact_p(_("$c1 смертельно ране$gно|н|на и скоро умрет, если $m не помогут."),
            victim, 0, 0, TO_ROOM,POS_RESTING);
        oldact_p(_("Ты смертельно ране$gно|н|на и скоро умрешь, если тебе не помогут."),
            victim, 0, 0, TO_CHAR,POS_DEAD);
        break;
    case POS_INCAP:
        oldact_p(_("$c1 совершенно беспомощ$gно|ен|на и скоро умрет, если $m не помогут."),
            victim, 0, 0, TO_ROOM,POS_RESTING);
        oldact_p(_("Ты совершенно беспомощ$gно|ен|на и скоро умрешь, если тебе не помогут."),
            victim, 0, 0, TO_CHAR,POS_DEAD);
        break;
    case POS_STUNNED:
        oldact_p(_("$c1 без сознания, но возможно придет в себя."),
            victim, 0, 0, TO_ROOM,POS_RESTING);
        victim->pecho(_("Ты без сознания, но еще можешь придти в себя."));
        break;
    default:
        if ( dam > victim->max_hit / 4 )
            victim->pecho(_("Это было действительно БОЛЬНО!"));
        if ( victim->hit < victim->max_hit / 4 )
            victim->pecho(_("Ты истекаешь {RКРОВЬЮ{x!"));
        break;
    }
}

void Damage::handlePosition( )
{
    update_pos( victim );
    
    if (victim->position == POS_DEAD) {
        handleDeath( );
        throw VictimDeathException( );
    }
    
    reportState( );

    /*
     * Sleep spells and extremely wounded folks.
     * Don't call stop_fighting and wake up from selfdamage when you are not able to wake up
     */
    if (IS_AWAKE(victim))
        return;

    // A melee round defers the wake-up: a sleeper takes every strike of it at double
    // damage and rouses at the end -- see stand_up_after_round. Spells, traps and
    // affects still rouse their victim on the spot.
    if (victim->position == POS_SLEEPING && !wakesSleepingVictim( ))
        return;

    if (IS_AFFECTED(victim, AFF_SLEEP) && (ch == victim || paf))
        return;

    if (victim->position == POS_SLEEPING)
        victim->pecho(_("Ты просыпаешься от внезапной боли."));

    stop_fighting( victim, false );
}

/*-----------------------------------------------------------------------------
 * Take care of link dead people. See if we need to wimp out.
 *----------------------------------------------------------------------------*/
 bool Damage::checkRetreat( )
 {
     if (victim == killer)
         return false;

    // A body left behind for a spirit is not link dead: it stands its ground.
    if (  victim != 0 && !victim->is_npc() && reader_desc( victim ) == 0 )
    {
        if ( number_range( 0, victim->wait ) == 0 )
        {
            if( victim->getModifyLevel() < 11 )
                interpret_raw( victim, "recall" );
            else
                interpret_raw( victim, "flee" );

            return true;
        }
    }

    if ( victim != 0 && !victim->is_npc()
        && victim->hit > 0
        && ( victim->hit <= victim->wimpy || CAN_DETECT(victim, ADET_FEAR) )
        && victim->wait < dreamland->getPulseViolence( ) / 2 )
        interpret_raw( victim, "flee" );

    return false;
}

/*-----------------------------------------------------------------------------
 * Payoff for killing things 
 *----------------------------------------------------------------------------*/
void Damage::handleDeath( )
{
    if (!sandbox_actor( victim ))
        oldact(_("$c1 уже {RТРУП{x!!"), victim, 0, 0, TO_ROOM);
    victim->pecho(_("Тебя {RУБИЛИ{x!!\n\r"));
    
    eventBus->publish(CharDeathEvent(victim, killer, 0, deathReason, dam_type));
}


/*-----------------------------------------------------------------------------
 * Trilinguality (Trello 2594): EN/UA damage verbs
 *
 * The RU severity verbs stay in the C++ relTable/msgTable arrays below
 * (byte-identical -- RU viewers are untouched). This layer carries ONLY the
 * en/ua columns, loaded from config/fight/damage_verbs.json, indexed 1:1 with
 * relTable ("new") and msgTable ("old"); "missNew" holds the two dam==0 verbs
 * that the new format keeps outside relTable. An empty en/ua cell (or an
 * absent file) falls back to the RU verb, so this is zero-regression until the
 * catalog is populated. plug-reload-able.
 *----------------------------------------------------------------------------*/
struct DamageVerbRow {
    DLString vsEn, vsUa, vpEn, vpUa;
    void fromJson(const Json::Value &v)
    {
        vsEn = v["vs"]["en"].asString();
        vsUa = v["vs"]["ua"].asString();
        vpEn = v["vp"]["en"].asString();
        vpUa = v["vp"]["ua"].asString();
    }
};
static json_vector<DamageVerbRow> damageVerbsNew;
static json_vector<DamageVerbRow> damageVerbsOld;
static DamageVerbRow damageMissNew;

CONFIGURABLE_LOADED(fight, damage_verbs)
{
    damageVerbsNew.fromJson(value["new"]);
    damageVerbsOld.fromJson(value["old"]);
    damageMissNew.fromJson(value["missNew"]);
}

// Resolve one verb form (vs=2nd person / vp=3rd person) of a single row for
// `lang`. RU -- and any empty en/ua cell -- returns the RU fallback verbatim.
static const char * resolveVerb(const DamageVerbRow &row, bool vs, lang_t lang, const char *ruFallback)
{
    if (lang == LANG_RU)
        return ruFallback;
    const DLString &s = (lang == LANG_EN) ? (vs ? row.vsEn : row.vpEn)
                                          : (vs ? row.vsUa : row.vpUa);
    return s.empty() ? ruFallback : s.c_str();
}

// Same, for a verb at row index `idx` of a loaded table (bounds-checked).
static const char * localizeVerb(const json_vector<DamageVerbRow> &table,
                                 int idx, bool vs, lang_t lang, const char *ruFallback)
{
    if (lang == LANG_RU || idx < 0 || idx >= (int)table.size())
        return ruFallback;
    return resolveVerb(table[idx], vs, lang, ruFallback);
}

/*-----------------------------------------------------------------------------
 * Damage reporting: new messages
 *----------------------------------------------------------------------------*/

static void drawRushechki(char *buf, const char *msg, const char *art, char color)
{
    const char *s;

    *buf++ = '{';
    *buf++ = color;

    for(s = art; *s; s++)
        *buf++ = *s;

    for(s = msg; *s; s++)
        *buf++ = *s;

    *buf++ = '{';
    *buf++ = color;

    for(s = art+strlen(art)-1; s >= art; s--, buf++)
        switch (*s) {
        case '>': *buf = '<'; break;
        case '<': *buf = '>'; break;
        case ')': *buf = '('; break;
        case '(': *buf = ')'; break;
        default:  *buf = *s;  break;
        }

    *buf++ = '{';
    *buf++ = 'x';

    *buf++ = 0;
}

void Damage::msgNewFormat( bool vs, char *buf, lang_t lang )
{
    static const struct {
        int dam;
        char color;
        const char *art;
    } absTable [] =
    {
      {   0,  'r', " "                     },
      {   4,  'r', " "                     },
      {   8,  'r', " "                     },
      {  12,  'r', " "                     },
      {  16,  'r', " "                     },
      {  20,  'r', " "                     },
      {  24,  'r', " "                     },
      {  28,  'r', " - "                   },
      {  32,  'r', " -- "                  },
      {  36,  'r', " --- "                 },
      {  42,  'M', " "                     },
      {  52,  'M', " "                     },
      {  65,  'M', " ^ "                   },
      {  80,  'M', " ^^ "                  },
      { 100,  'M', " ^^^ "                 },
      { 130,  'G', " *** "                 }, 
      { 175,  'G', " **** "                }, 
      { 250,  'B', " === "                 }, 
      { 325,  'B', " ==== "                }, 
      { 400,  'R', " <*> <*> "             }, 
      { 500,  'R', " <*>!<*> "             }, 
      { 650,  'R', " <*><*><*> "           }, 
      { 800,  'R', " (<*>)!(<*>) "         }, 
      { 1000, 'R', " (*)!(*)!(*) "         }, 
      { 1250, 'R', " (*)!<*>!(*) "         }, 
      { 1500, 'R', " <*>!(*)!<*>> "        }, 
      {   -1, 'R', " \007=<*) (*>= ! "     }, 
    };

    static const struct {
        int perc;
        const char *vs, *vp;
    } relTable [] =
    {
      {   0,  "слегка царапаешь",               "слегка царапа%2$nет|ют"                },
      {   1,  "царапаешь",                      "царапа%2$nет|ют"                       },
      {   2,  "слегка задеваешь",               "слегка задева%2$nет|ют"                },
      {   4,  "задеваешь",                      "задева%2$nет|ют"                       },
      {   5,  "слегка повреждаешь",             "слегка поврежда%2$nет|ют"              },
      {   6,  "повреждаешь",                    "поврежда%2$nет|ют"                     },
      {   7,  "слегка ранишь",                  "слегка ран%2$nит|ят"                   },
      {   8,  "ранишь",                         "ран%2$nит|ят"                          }, 
      {   9,  "сильно ранишь",                  "сильно ран%2$nит|ят"                   },
      {  10,  "сокрушаешь",                     "сокруша%2$nет|ют"                      }, 
      {  11,  "разрушаешь",                     "разруша%2$nет|ют"                      },
      {  12,  "отбрасываешь",                   "отбрасыва%2$nет|ют"                    },
      {  13,  "калечишь",                       "калеч%2$nит|ат"                        },
      {  14,  "уродуешь",                       "уроду%2$nет|ют"                        },
      {  15,  "СОКРУШАЕШЬ",                     "СОКРУША%2$nЕТ|ЮТ"                      }, 
      {  17,  "РАЗРУШАЕШЬ",                     "РАЗРУША%2$nЕТ|ЮТ"                      },
      {  20,  "РАСЧЛЕНЯЕШЬ",                    "РАСЧЛЕНЯ%2$nЕТ|ЮТ"                     },
      {  25,  "ОПОТРОШАЕШЬ",                    "ОПОТРОША%2$nЕТ|ЮТ"                     },
      {  30,  "ТРАВМИРУЕШЬ",                    "ТРАВМИРУ%2$nЕТ|ЮТ"                     },
      {  35,  "КАЛЕЧИШЬ",                       "КАЛЕЧ%2$nИТ|АТ"                        },
      {  40,  "РАЗИШЬ",                         "РАЗ%2$nИТ|ЯТ"                          },
      {  50,  "ПОТРОШИШЬ",                      "ПОТРОШ%2$nИТ|АТ"                       },
      {  75,  "ПРЕВРАЩАЕШЬ В КРОВАВОЕ МЕСИВО",  "ПРЕВРАЩА%2$nЕТ|ЮТ В КРОВАВОЕ МЕСИВО"   },
      { 100,  "СМЕРТЕЛЬНО РАНИШЬ",              "СМЕРТЕЛЬНО РАН%2$nИТ|ЯТ"               },
      { -1,   "{DУБИВАЕШЬ{x",                   "{D! УБИВА%2$nЕТ|ЮТ !{x"                },
    };
    
    int i, j;
    int perc = dam * 100 / victim->max_hit;

    for (i = 0; absTable[i].dam >= 0 && dam > absTable[i].dam; i++)
        ;
    for (j = 0; relTable[j].perc >= 0 && perc > relTable[j].perc; j++)
        ;

    if(dam == 0) {
        const char *ru = vs ? " не можешь пробить защиту " : " промахива%2$nется|ются мимо ";
        strcpy(buf, resolveVerb(damageMissNew, vs, lang, ru));
    }
    else
        drawRushechki(buf,
                localizeVerb(damageVerbsNew, j, vs, lang, vs ? relTable[j].vs : relTable[j].vp),
                absTable[i].art, absTable[i].color);
}

/*-----------------------------------------------------------------------------
 * Damage reporting: old messages
 *----------------------------------------------------------------------------*/
void Damage::msgOldFormat( bool vs, char *buf, lang_t lang )
{
    static const struct {
        int dam;
        char color;
        const char *art;
        const char *vs, *vp;
    } msgTable [] =
    {
     {    0, 'w', " ",              "не можешь пробить защиту", "промахива%2$nется|ются мимо"       },
     {    1, 'r', " ",              "слегка царапаешь",         "слегка царапа%2$nет|ют"            },
     {    4, 'r', " ",              "царапаешь",                "царапа%2$nет|ют"                   },
     {    8, 'r', " ",              "задеваешь",                "задева%2$nет|ют"                   },
     {   12, 'r', " ",              "больно задеваешь",         "больно задева%2$nет|ют"            },
     {   16, 'r', " ",              "немного ранишь",           "немного ран%2$nит|ят"              },
     {   20, 'r', " ",              "ранишь",                   "ран%2$nит|ят"                      },
     {   24, 'r', " ",              "сильно ранишь",            "сильно ран%2$nит|ят"               },
     {   28, 'r', " ",              "разрушаешь",               "разруша%2$nет|ют"                  },
     {   32, 'r', " ",              "уродуешь",                 "уроду%2$nет|ют"                    },
     {   36, 'r', " ",              "калечишь",                 "калеч%2$nит|ат"                    },
     {   42, 'M', " ",              "УРОДУЕШЬ",                 "УРОДУ%2$nЕТ|ЮТ"                    },
     {   52, 'M', " ",              "УНИЧТОЖАЕШЬ",              "УНИЧТОЖА%2$nЕТ|ЮТ"                 },
     {   65, 'M', " ",              "РАСЧЛЕНЯЕШЬ",              "РАСЧЛЕНЯ%2$nЕТ|ЮТ"                 },
     {   80, 'M', " ",              "ОПОТРОШАЕШЬ",              "ОПОТРОША%2$nЕТ|ЮТ"                 },
     {  100, 'M', " ",              "ПЕРЕМАЛЫВАЕШЬ",            "ПЕРЕМАЛЫВА%2$nЕТ|ЮТ"               },      
     {  130, 'G', " *** ",          "СОКРУШАЕШЬ",               "СОКРУША%2$nЕТ|ЮТ"                  },
     {  175, 'G', " *** ",          "ТРАВМИРУЕШЬ",              "ТРАВМИРУ%2$nЕТ|ЮТ"                 },
     {  250, 'B', " === ",          "СТИРАЕШЬ В ПОРОШОК",       "СТИРА%2$nЕТ|ЮТ В ПОРОШОК"          },
     {  325, 'B', " === ",          "РАСПЫЛЯЕШЬ НА АТОМЫ",      "РАСПЫЛЯ%2$nЕТ|ЮТ НА АТОМЫ"         },
     {  400, 'R', " <*> <*> ",      "АННИГИЛИРУЕШЬ",            "АННИГИЛИРУ%2$nЕТ|ЮТ"               },
     {  500, 'R', " <*>!<*> ",      "ВЫРЫВАЕШЬ С КОРНЕМ",       "ВЫРЫВА%2$nЕТ|ЮТ С КОРНЕМ"          },
     {  650, 'R', " <*><*><*> ",    "ПЛЮЩИШЬ",                  "ПЛЮЩ%2$nИТ|АТ"                     },
     {  800, 'R', " (<*>)!(<*>) ",  "РАЗРЫВАЕШЬ НА КУСКИ",      "РАЗРЫВА%2$nЕТ|ЮТ НА КУСКИ"         },
     { 1000, 'R', " (*)!(*)!(*) ",  "ТРАНКЛЮКИРУЕШЬ",           "ТРАНКЛЮКИРУ%2$nЕТ|ЮТ"              },
     { 1250, 'R', " (*)!<*>!(*) ",  "ШТЫРИШЬ",                  "ШТЫР%2$nИТ|ЯТ"                     },
     { 1500, 'R', " <*>!(*)!<*>> ", "РАСКОЛБАШИВАЕШЬ",          "РАСКОЛБАШИВА%2$nЕТ|ЮТ"             },
     {   -1, 'R', " =<*) (*>= ! ",  "ФИГАЧИШЬ В ЗЮЗЬКУ",        "ФИГАЧ%2$nИТ|АТ В ЗЮЗЬКУ"           },
    };

    int i;

    for (i = 0; msgTable[i].dam >= 0 && dam > msgTable[i].dam; i++)
        ;

    drawRushechki(buf,
            localizeVerb(damageVerbsOld, i, vs, lang, vs ? msgTable[i].vs : msgTable[i].vp),
            msgTable[i].art, msgTable[i].color);
}

/*-----------------------------------------------------------------------------
 * Damage reporting utilities
 *----------------------------------------------------------------------------*/
char Damage::msgPunct( )
{
    return (dam <= victim->getModifyLevel()*4) ? '.' : '!';
}

int Damage::msgNoSpamBit( )
{
    return CONFIG_FIGHTSPAM;
}

bool Damage::canSeeMessage(Character *to)
{
    if (!to->getPC( ))
        return false;

    if (dam == 0
        && !to->is_npc( )
        && !IS_SET(to->getPC( )->config, msgNoSpamBit( )))
        return false;

    // fightspam OFF: an immune hit in combat shows up in the round summary as
    // "[immune: <damtype>]", whatever the skillspam bit says. A Fenia block
    // (blocked) gets no tag: the blocking affect prints its own message.
    if (immune
        && !to->is_npc( )
        && !IS_SET(to->getPC( )->config, CONFIG_FIGHTSPAM)
        && (ch->fighting != 0 || victim->fighting != 0 || fightspam_cast_depth > 0))
        return false;

    // The blow that kills the victim is always shown to them, even when they are
    // stunned or asleep, so a death never comes without its cause.
    bool killsViewer = (to == victim && dam > 0 && victim->hit - dam <= -11);

    // fightspam OFF: suppress the per-hit damage line; violence_update prints
    // one aggregated summary line per participant per round instead. Only in
    // combat: a hit outside any fight (a mine, a trap) gets no round summary,
    // so it keeps its own line.
    if (dam > 0
        && !killsViewer
        && !to->is_npc( )
        && !IS_SET(to->getPC( )->config, CONFIG_FIGHTSPAM)
        && (ch->fighting != 0 || victim->fighting != 0 || fightspam_cast_depth > 0))
        return false;

    if ((!IS_AWAKE(to) && !killsViewer) || !to->can_sense( ch ) || !to->can_sense( victim ))
        return false;

    // Don't show affect damage to affect owners that are not here.
    if (paf && ch == to && ch->in_room != victim->in_room)
        return false;

    return true;
}

// Shared body: `fmt` is already resolved to the recipient's language, `lang`
// selects the spliced damage verbs. Both msgEcho overloads funnel here.
void Damage::msgEchoImpl(Character *to, const DLString &fmt, lang_t lang, va_list va)
{
    ostringstream buf;
    char damVs[256], damVp[256];

    PCharacter *pc = to->getPC();
    bool newdmg = pc && IS_SET(pc->config, CONFIG_NEWDAMAGE);

    if (newdmg) {
        msgNewFormat(true, damVs, lang);
        msgNewFormat(false, damVp, lang);
    } else {
        msgOldFormat(true, damVs, lang);
        msgOldFormat(false, damVp, lang);
    }

    for (const char *f = fmt.c_str(); *f; f++)
        switch (*f) {
        case '\5': buf << damVs; break;
        case '\6': buf << damVp; break;
        default:   buf << *f;
        }

    buf << msgPunct();

    // [N] after each hit is its own toggle ('config numbers'), independent of
    // the damage scale; seeded from the scale once at login (PCharacterManager::load).
    if (pc && IS_SET(pc->config, CONFIG_DAMNUMBERS))
        buf << " {D[{Y%1$d{D]{x";

    to->vpecho(buf.str().c_str(), va);
}

void Damage::msgEcho(Character *to, const char *fmt, va_list va)
{
    if (!canSeeMessage(to))
        return;
    // Verbs still localize to the viewer even for a RU-literal frame.
    msgEchoImpl(to, fmt, viewerLang(to), va);
}

void Damage::msgEcho(Character *to, const MultiMessage &fmt, va_list va)
{
    if (!canSeeMessage(to))
        return;
    lang_t lg = viewerLang(to);
    msgEchoImpl(to, fmt.getMessage(lg), lg, va);
}

void Damage::msgChar( const char *fmt, ... )
{
    va_list va;

    va_start(va, fmt);
    msgEcho(ch, fmt, va);
    va_end(va);
}

void Damage::msgVict( const char *fmt, ... )
{
    va_list va;

    va_start(va, fmt);
    msgEcho(victim, fmt, va);
    va_end(va);
}

void Damage::msgRoom( const char *fmt, ... )
{
    Character *rch;
    va_list va;

    va_start(va, fmt);

    for(rch = ch->in_room->people; rch; rch = rch->next_in_room)
        if(rch != victim && rch != ch)
            msgEcho(rch, fmt, va);

    va_end(va);
}

/* Trilinguality (Trello 2594): MultiMessage twins -- the frame resolves per
 * recipient in msgEcho, so a _()-wrapped message() gets a localized frame and
 * verb. The const char* twins above stay RU-frame (verb still localizes). */
void Damage::msgChar( const MultiMessage &fmt, ... )
{
    va_list va;

    va_start(va, fmt);
    msgEcho(ch, fmt, va);
    va_end(va);
}

void Damage::msgVict( const MultiMessage &fmt, ... )
{
    va_list va;

    va_start(va, fmt);
    msgEcho(victim, fmt, va);
    va_end(va);
}

void Damage::msgRoom( const MultiMessage &fmt, ... )
{
    Character *rch;
    va_list va;

    va_start(va, fmt);

    for(rch = ch->in_room->people; rch; rch = rch->next_in_room)
        if(rch != victim && rch != ch)
            msgEcho(rch, fmt, va);

    va_end(va);
}
