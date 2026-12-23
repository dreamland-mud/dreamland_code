/* $Id: onehit.cpp,v 1.1.2.6 2010/01/01 15:48:15 rufina Exp $
 * 
 * ruffina, 2004
 */
#include "logstream.h"

#include "onehit.h"
#include "onehit_undef.h"

#include "skill.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "object.h"
#include "affect.h"
#include "room.h"

#include "raceflags.h"
#include "magic.h"
#include "fight.h"
#include "loadsave.h"
#include "clanownshook.h"
#include "stats_apply.h"
#include "tohit.h"
#include "immunity.h"
#include "itemflags.h"
#include "weapons.h"
#include "fenia_utils.h"

#include "act.h"

#include "merc.h"
#include "def.h"
#include "debug_utils.h"
#include "math_utils.h"
#include "subclassrules.h"


GSN(shadow_shroud);
GSN(soul_lust);
GSN(armor_use);
GSN(blind_fighting);
GSN(blade_stance);
GSN(spell_stance);
RACE(hobbit);

/*-----------------------------------------------------------------------------
 * One Hit (hit one guy once)
 *----------------------------------------------------------------------------*/
OneHit::OneHit( Character *ch, Character *victim )
            : Damage( ch, victim, 0, 0, DAMF_WEAPON ) 
{
    skill = 0;
    thac0 = 0;
    victim_ac = 0;
    accuracy = 0;
    evasion = 0;
    orig_dam = 0;
    critical = false;
}

bool OneHit::landNext = false;

void OneHit::hit( )
{
    bool sure = landNext;
    landNext = false;

    if (!canHit( ))
        return;
    
    ch->move -= move_dec( ch );

    init( );
    
    bool landed;

    if (to_hit_model( ) == 1) {
        calcAccuracy( );
        calcEvasion( );
        landed = sure || rollToHit( );
    }
    else {
        calcTHAC0( );
        calcArmorClass( );
        landed = sure || diceroll( );
    }

    if (!landed) {
        miss( );
        return;
    }
    
    if (checkShadow( ))
        return;
        
    calcDamage( );

    // The position bonus used to be pasted into eleven separate calcDamage overrides,
    // and every path that forgot it simply did not have it. Applying it here means it
    // lands exactly once, on every melee hit, after all multipliers and protections.
    damApplyPosition( );
    damApplyStance( );

    if (!canDamage( ))
        return;

    priorDamageEffects( );

    // Accumulate for the per-round fightspam-OFF summary, exactly as Damage::hit()
    // does. OneHit reimplements the whole sequence rather than calling it, so
    // without this melee contributes nothing: canSeeMessage suppresses the per-hit
    // line and the summary then skips the attacker for having dealt "no" damage,
    // leaving a fightspam-OFF player watching their hp drop in silence.
    if (dam > 0 && ch != 0 && (ch->fighting != 0 || victim->fighting != 0))
        ch->addRoundDamage( victim, dam );
    if (immune && !blocked && ch != 0 && dam_type >= 0 && dam_type < 32
        && (ch->fighting != 0 || victim->fighting != 0))
        ch->roundImmune |= 1u << dam_type;

    message( );

    if (dam == 0)
        return;

    inflictDamage( );
    round_blow_landed( ch );
    postDamageEffects( );
    mprog_hit();
    handlePosition( );
    checkRetreat( );
}

void OneHit::priorDamageEffects( )
{
}

void OneHit::postDamageEffects( )
{
}

void OneHit::damNormalize( )
{
    dam = std::max( dam, 1 );
    orig_dam = dam;
}

void OneHit::protectShadowShroud( )
{
    if (IS_GOOD(ch) 
        && victim->isAffected( gsn_shadow_shroud ))
    {
        dam -= dam * victim->getModifyLevel( ) / 1200;
    }
}

void OneHit::protectBlow( Object *weapon )
{
    if (ch->is_npc( ) || !victim->is_npc( )
        || !weapon || get_weapon_class( weapon ) != WEAPON_DAGGER
        || !gprog( "onPierceShields", "CCO", ch, victim, weapon ))
    {
        protectAll( );
        return;
    }

    // Keep in step with Damage::protectAll: this is it without the sanctuary
    // family, resistance and protection from alignment. A resist is ignored too.
    // True immunity, a vulnerability and the victim's own scripts still have
    // their say.
    protectTemperature( );
    protectPrayer( );

    if (immune_check( victim, dam_type, dam_flag ) != RESIST_RESISTANT)
        protectImmune( );
    else {
        int old_dam = dam;

        if (mprog_immune( ) && old_dam > 0 && dam == 0)
            immune = blocked = true;
    }

    protectRazer( );
    protectArmor( );
}

void OneHit::calcDamage( )
{
    calcDamageWith( NULL );
}

void OneHit::calcDamageWith( Object *weapon )
{
    damNormalize( );
    protectBlow( weapon );

    if (IS_GOOD( victim ) && ch->isAffected( gsn_soul_lust ) && clan_char_owns( ch, "soul-lust" ))
        dam += dam * ch->getModifyLevel( ) / 1200;

    protectShadowShroud( );
}

void OneHit::miss( )
{
    dam = 0;

    if (canDamage( ))
        message( );
}


/*----------------------------------------------------------------------------
 * The moment of excitement!
 *---------------------------------------------------------------------------*/
bool OneHit::diceroll()
{
    Debug d(ch, "debug_onehit", "diceroll");
    int dice;

    dice = number_range( 0, 19 );
    d.log(thac0, "thac0");
    d.log(victim_ac, "victim_ac");

    // critical miss
    // lucky little hobbits do not miss critically. for them, critical miss is treated as a critical hit instead
    if(dice == 0){
        if (ch->getRace() == race_hobbit) {
            critical = true;
            return true;
        }
        else
            return false;
    }

    // critical hit
    if(dice == 19) {
        critical = true;
        return true;
    }

    d.log(dice, "dice");
    d.log(thac0-victim_ac, "thac0 - victim_ac");
    return dice >= thac0 - victim_ac;
}

/*
 * The d20 still decides fumbles and crits, the 5% at each end. The rest of the
 * roll is rescaled so that the total chance to hit stays exactly to_hit_chance(),
 * the number the armor curves were tuned on. A plain "percent < P" after the d20
 * would squeeze 95% down to 90.5%.
 */
bool OneHit::rollToHit( )
{
    Debug d(ch, "debug_onehit", "rollToHit");
    double chance = to_hit_chance( accuracy, evasion );
    int dice = number_range( 0, 19 );

    d.log(accuracy, "accuracy");
    d.log(evasion, "evasion");
    d.log(chance * 100, "chance%");

    if (dice == 0) {
        if (ch->getRace() == race_hobbit) {
            critical = true;
            return true;
        }
        return false;
    }

    if (dice == 19) {
        critical = true;
        return true;
    }

    return number_range( 1, 10000 ) <= (chance - 0.05) / 0.9 * 10000;
}

bool OneHit::checkShadow( )
{
    if (SHADOW(ch)) {
        msgFightChar( "Ты со всей дури лупишь свою тень." );
        msgFightVict( "%1$^C1 со всей дури лупит свою тень." );
        msgFightRoom( "%1$^C1 со всей дури лупит свою тень." );
        return true;
    }
    return false;
}

/*----------------------------------------------------------------------------
 * 
 *---------------------------------------------------------------------------*/
bool OneHit::canHit( )
{
    // just in case
    if ( ch == 0 || victim == 0 || victim == ch )
        return false;

    // ghosts can't fight
    if ( ( !victim->is_npc() && IS_GHOST( victim ) )
        || ( !ch->is_npc() && IS_GHOST( ch ) ) )
        return false;
    
    //
    // Can't beat a dead char!
    // Guard against weird room-leavings.
    //
    if ( victim->position == POS_DEAD || ch->in_room != victim->in_room )
        return false;

    if ( !ch->is_npc() && !ch->move )
        return false;

    return true;
}

/*----------------------------------------------------------------------------
 * Calculate to-hit-armor-class-0 versus armor.
 *---------------------------------------------------------------------------*/
#define OLD_THAC 1

void OneHit::calcTHAC0( )
{
    thacBase( );
    thacApplyHitroll( );
#if OLD_THAC  
    thacApplySkill( );
#endif    
}

void OneHit::thacBase( )
{
    Debug d(ch, "debug_onehit", "thacBase");
    int thac0_00, thac0_32;

    thac0_00 = ch->getProfession( )->getThac00( ch );
    thac0_32 = ch->getProfession( )->getThac32( ch );

#if OLD_THAC
    thac0  = interpolate( ch->getModifyLevel(), thac0_00, thac0_32 );
#else    
    thac0 = linear_interpolation(ch->getModifyLevel(), 1, 103, thac0_00, thac0_32);
#endif    
    d.log(thac0_00, "thac0_00");
    d.log(thac0_32, "thac0_32");
    d.log(thac0, "thac0");

#if OLD_THAC
    if (thac0 < 0) {
        thac0 = thac0 / 2;
        d.log(thac0, "thac0/2");
    }

    if (thac0 < -5) {
        thac0 = -5 + ( thac0 + 5 ) / 2;
        d.log(thac0, "thac0<-5");
    }
#endif    
}

void OneHit::thacApplyHitroll( )
{
    Debug d(ch, "debug_onehit", "thacHitroll");

#if OLD_THAC
    int hr;

    hr = ch->hitroll - ch->getRealLevel( ) / 2;
    hr += hr * get_str_app(ch).hit / 100;

    if (IS_GOOD(victim) && ch->isAffected( gsn_soul_lust ))
        hr += 1 + hr / 100;

    thac0 -= hr * skill/100;

    d.log(hr, "hr");
    d.log(skill, "skill");
    d.log(hr*skill/100, "sub");
    d.log(thac0, "thac0");
#else    
    int hr, mod;

    hr = ch->hitroll;
    hr += hr * get_str_app(ch).hit / 100;

    if (IS_GOOD(victim) && ch->isAffected( gsn_soul_lust ))
        hr += 1 + hr / 100;

    mod = hr * skill / 100;
    mod = mod / ch->getModifyLevel();
    mod = min(mod, 3);

    thac0 -= mod;

    d.log(hr, "hr");
    d.log(mod, "mod");
    d.log(thac0, "thac0");
#endif     
}

void OneHit::thacApplySkill( )
{
    Debug d(ch, "debug_onehit", "thacSkill");
    thac0 += 5 * (100 - skill) / 100;
    d.log(skill, "skill");
    d.log(5 * (100 - skill) / 100, "plus");
    d.log(thac0, "thac0");
}


/*----------------------------------------------------------------------------
 * Calculate victim armor class
 *---------------------------------------------------------------------------*/
void OneHit::calcArmorClass( )
{
    acBase( );
    acApplyArmorUse( );
    acApplyBlindFighting( );
    acApplyPosition( );
}

void OneHit::acBase( )
{
    Debug d(ch, "debug_onehit", "acBase");

    switch ( dam_type )
    {
        case(DAM_PIERCE):   victim_ac = GET_AC(victim,AC_PIERCE)/10;    break;
        case(DAM_BASH):     victim_ac = GET_AC(victim,AC_BASH)/10;        break;
        case(DAM_SLASH):    victim_ac = GET_AC(victim,AC_SLASH)/10;        break;
        default:            victim_ac = GET_AC(victim,AC_EXOTIC)/10;    break;
    };
    
    d.log(victim_ac, "GET_AC");
    if (victim_ac < -20) {
        victim_ac = ( ( victim_ac + 20 ) * 2 ) / 3 - 20;
        d.log(victim_ac, "ac<-20");        
    }
}

void OneHit::acApplyArmorUse( )
{
    int sk_armor_use = gsn_armor_use->getEffective( victim );

    if ( sk_armor_use > 1 )
    {
        if ( number_percent() < sk_armor_use )
        {
            gsn_armor_use->improve( victim, true, ch );
            victim_ac -= ( victim->getModifyLevel() ) / 2;
        }
        else
        {
            gsn_armor_use->improve( victim, false, ch );
        }
    }

}

void OneHit::acApplyBlindFighting( )
{
    if ( !ch->can_see( victim ) )
    {
        if (number_percent() < gsn_blind_fighting->getEffective( ch ))
        {
            gsn_blind_fighting->improve( ch, true, victim );
        }
        else
            victim_ac -= 4;
    }

    // The mirror: a victim who can't see its attacker defends worse. A
    // sleeper's position bonus already covers not seeing.
    if ( IS_AWAKE(victim) && !victim->can_see( ch ) )
    {
        if (number_percent() < gsn_blind_fighting->getEffective( victim ))
        {
            gsn_blind_fighting->improve( victim, true, ch );
        }
        else
            victim_ac += 4;
    }
}

void OneHit::acApplyPosition( )
{
    if ( victim->position < POS_FIGHTING )
        victim_ac += 4;

    if (victim->position < POS_RESTING)
        victim_ac += 6;

    if ( !victim->move )
        victim_ac += 10;
}

/*----------------------------------------------------------------------------
 * Armor model: accuracy against evasion
 *----------------------------------------------------------------------------*/
double OneHit::hitrollEff( ) const
{
    double eff = to_hit_hitroll_eff( ch, skill );

    if (IS_GOOD(victim) && ch->isAffected( gsn_soul_lust ))
        eff += 1 + eff / 100;

    return eff;
}

void OneHit::calcAccuracy( )
{
    int classBase = 20 - interpolate( ch->getModifyLevel( ),
                                      ch->getProfession( )->getThac00( ch ),
                                      ch->getProfession( )->getThac32( ch ) );

    accuracy = to_hit_accuracy( std::max( 1, classBase ), hitrollEff( ) );
}

void OneHit::calcEvasion( )
{
    const ToHitConfig &cfg = to_hit_config( );
    int victimLevel = victim->getModifyLevel( );

    evasion = to_hit_evasion( victimLevel, IS_AWAKE(victim) ? get_dex_app( victim ).defensive : 0 );

    if (victim->position < POS_FIGHTING || !victim->move)
        evasion /= 2;

    int sk_armor_use = gsn_armor_use->getEffective( victim );

    if (sk_armor_use > 1) {
        if (number_percent( ) < sk_armor_use) {
            gsn_armor_use->improve( victim, true, ch );
            defenseBonus = (int)(cfg.armor_use_bonus * victimLevel);
        }
        else
            gsn_armor_use->improve( victim, false, ch );
    }

    if (!ch->can_see( victim )) {
        if (number_percent( ) < gsn_blind_fighting->getEffective( ch ))
            gsn_blind_fighting->improve( ch, true, victim );
        else
            evasion *= cfg.blind_factor;
    }

    // The mirror: a victim who can't see its attacker evades worse. A
    // sleeper's evasion is already halved for position.
    if (IS_AWAKE(victim) && !victim->can_see( ch )) {
        if (number_percent( ) < gsn_blind_fighting->getEffective( victim ))
            gsn_blind_fighting->improve( victim, true, ch );
        else
            evasion /= cfg.blind_factor;
    }
}

/*-----------------------------------------------------------------------------
 * Damage modifiers 
 *----------------------------------------------------------------------------*/
void OneHit::damApplyPosition( )
{
    int num = 1, den = 1;

    if ( !IS_AWAKE(victim) ) {
        num = 2;
    }
    else if (victim->position < POS_FIGHTING) {
        num = 3;
        den = 2;
    }

    dam = dam * num / den;

    // orig_dam is the pre-protection damage the vampire's life drain is based on.
    // damNormalize sets it and has already run by the time we get here, so it takes
    // the same multiplier -- otherwise a bite on a sleeper deals double and drains single.
    orig_dam = orig_dam * num / den;
}

/*
 * A fencer in the blade or the spell stance, the safe ones, hits softer: every
 * melee blow of his (auto-attacks, riposte, lunge and the other thrusts alike)
 * changes by dam_out percent of fight/subclasses.json fencer.stance.<name>,
 * a negative number. After all multipliers, like the position bonus.
 */
void OneHit::damApplyStance( )
{
    if (!ch || ch->is_npc( ) || dam <= 0)
        return;

    const char *name;
    if (ch->isAffected( gsn_blade_stance ))
        name = "blade";
    else if (ch->isAffected( gsn_spell_stance ))
        name = "spell";
    else
        return;

    int pct = subclass_rules( "fencer" )["stance"][name]["dam_out"].asInt( );
    if (pct == 0)
        return;

    dam = std::max( 1, dam * (100 + pct) / 100 );
    orig_dam = std::max( 1, orig_dam * (100 + pct) / 100 );
}

void OneHit::damApplyDamroll( )
{
    dam += ch->damroll * min(100, skill) / 100;
    dam += dam * get_str_app(ch).damage / 100;
}

void OneHit::damApplyAttitude( )
{
    Flags att = ch->getRace( )->getAttitude( *victim->getRace( ) );

    if (att.isSet( RACE_HATES ))
        dam = dam * 120 / 100;
}


/*----------------------------------------------------------------------------
 * message output with spam-control
 *----------------------------------------------------------------------------*/
void OneHit::msgOutput( Character *wch, const char *msg )
{
    wch->pecho( msg, ch, victim );
}

void OneHit::msgEchoNoSpam( Character *wch, const char *msg, int bit, bool fInvert )
{
    if (!wch->is_npc( )) 
        if (fInvert == !!IS_SET( wch->getPC( )->config, bit ))
            return;
    
    if (wch->position < POS_RESTING)
        return;
    
    msgOutput( wch, msg );
}

void OneHit::msgWeaponVict( const char *msg )
{
    msgEchoNoSpam( victim, msg, CONFIG_WEAPONSPAM, true );
}

void OneHit::msgWeaponChar( const char *msg )
{
    msgEchoNoSpam( ch, msg, CONFIG_WEAPONSPAM, true );
}

void OneHit::msgWeaponRoom( const char *msg )
{
    Character *wch;

    for (wch = victim->in_room->people; wch; wch = wch->next_in_room) 
        if (wch != victim && wch != ch)
            msgEchoNoSpam( wch, msg, CONFIG_WEAPONSPAM, true );
}

void OneHit::msgFightVict( const char *msg )
{
    msgEchoNoSpam( victim, msg, CONFIG_FIGHTSPAM, false );
}

void OneHit::msgFightChar( const char *msg )
{
    msgEchoNoSpam( ch, msg, CONFIG_FIGHTSPAM, false );
}

void OneHit::msgFightRoom( const char *msg )
{
    Character *wch;

    for (wch = victim->in_room->people; wch; wch = wch->next_in_room) 
        if (wch != victim && wch != ch)
            msgEchoNoSpam( wch, msg, CONFIG_FIGHTSPAM, false );
}

