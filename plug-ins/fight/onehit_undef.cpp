/* $Id: onehit_undef.cpp,v 1.1.2.18 2010-09-01 21:20:44 rufina Exp $
 * 
 * ruffina, 2004
 */
#include <string.h>

#include "logstream.h"

#include "onehit_undef.h"
#include "fenia_utils.h"
#include "feniamanager.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "skill.h"
#include "skillmanager.h"
#include "skillcommand.h"
#include "affect.h"
#include "affecthandler.h"
#include "race.h"
#include "religion.h"
#include "npcharacter.h"
#include "pcharacter.h"
#include "core/object.h"
#include "room.h"
#include "roomutils.h"
#include "clanreference.h"
#include "areabehaviorplugin.h"
#include "fight_extract.h"
#include "dreamland.h"
#include "debug_utils.h"
#include "fight.h"
#include "weapongenerator.h"
#include "material.h"
#include "immunity.h"
#include "loadsave.h"
#include "skill_utils.h"
#include "clanownshook.h"
#include "weapons.h"
#include "move_utils.h"
#include "string_utils.h"
#include "profflags.h"
#include "act.h"

#include "configurable.h"
#include "subclass.h"
#include "itemflags.h"
#include "chargedprops.h"
#include "magicitemgenerator.h"
#include "spell.h"
#include "spelltarget.h"
#include "magic.h"
#include "fight_exception.h"
#include "multiinflectedstring.h"
#include "merc.h"
#include "vnum.h"
#include "def.h"
#include "l10n.h"

CLAN(shalafi);

PROF(none);
PROF(warrior);
PROF(paladin);
PROF(anti_paladin);
PROF(ninja);
PROF(ranger);
PROF(samurai);
PROF(thief);
PROF(druid);

GSN(axe);
GSN(bash);
GSN(bat_swarm);
GSN(cavalry);
GSN(berserk);
GSN(blind_fighting);
GSN(blood_frenzy);
GSN(blink);
GSN(critical_strike);
GSN(cross_block);
GSN(deathblow);
GSN(dodge);
GSN(forest_fighting);
GSN(flow_stance);
GSN(fudoshin);
GSN(hazukure);
GSN(hand_block);
GSN(iaido);
GSN(katana);
GSN(lance);
GSN(liturgy);
GSN(mastering_pound);
GSN(mastering_sword);
GSN(nerve);
GSN(parry);
GSN(shapeshift);
GSN(shield_block);
GSN(shadow_shroud);
GSN(slice);
GSN(soul_lust);
GSN(staff);
GSN(mastering_staff);
GSN(sword);
GSN(trip);

WEARLOC(tat_wrist_l);
WEARLOC(tat_wrist_r);

RELIG(cradya);
RELIG(phobos);
RELIG(deimos);

/*----------------------------------------------------------------------------
 * Hit by weapon or bare hands
 *---------------------------------------------------------------------------*/
UndefinedOneHit::UndefinedOneHit( Character *ch, Character *victim, bool secondary, string command, bool offEnd )
            : Damage( ch, victim, 0, 0, DAMF_WEAPON ), 
              WeaponOneHit( ch, victim, secondary, command ),
              deathblowStun( false ), charged( false ), stirrups( false ), offEnd( offEnd )
{
    deathReason = offEnd ? "staff offend" : "melee";
}

/*
 * Natural attacks of PC races (fight/natural_attacks.json). Each row names a
 * passive race skill (race-aptitudes/<skill>.xml says which races have it) and an
 * attack: a bare-handed plain swing of a PC who knows the skill may become that
 * attack instead of a punch, e.g. felar sharp claws rake with "claw" (slash).
 * An optional offhand_attack is what the off hand swings instead (the Bruja's
 * claws: slash in the main hand, pierce in the off hand). Only the attack noun
 * and damage type change, the bare-hands dice stay. Skill
 * strikes never roll (they are not UndefinedOneHit), nor do NPCs: they already
 * swing their race attacks (fight_core attacks.cpp mob_index_attacks).
 *
 * Rows are resolved to registry indices once at load, so a swing costs an index
 * lookup per row. A skill not loaded yet keeps its index and fills in when its
 * XML registers; one that never does is logged at the first swing that meets it.
 */
struct NaturalAttack {
    DLString skillName;
    int sn;
    int attack;
    int offhandAttack;
    int chance;
    bool warned;
};
static std::vector<NaturalAttack> naturalAttacks;

CONFIGURABLE_LOADED(fight, natural_attacks)
{
    naturalAttacks.clear( );

    if (!value.isObject( ))
        return;

    // getMemberNames is sorted: rows are tried in alphabetical order.
    for (auto &name: value.getMemberNames( )) {
        if (name.empty( ) || name[0] == '_')
            continue;

        const Json::Value &row = value[name];
        DLString attackName = row["attack"].asString( );
        int attack = weapon_flags.value( attackName );
        int chance = row["chance"].asInt( );

        if (attack == NO_FLAG || attack == DAMW_NONE) {
            LogStream::sendError( ) << "natural_attacks: " << name << ": unknown attack '" << attackName << "'" << endl;
            continue;
        }

        int offhandAttack = attack;
        if (row.isMember( "offhand_attack" )) {
            DLString offhandName = row["offhand_attack"].asString( );
            offhandAttack = weapon_flags.value( offhandName );

            if (offhandAttack == NO_FLAG || offhandAttack == DAMW_NONE) {
                LogStream::sendError( ) << "natural_attacks: " << name << ": unknown offhand_attack '" << offhandName << "'" << endl;
                continue;
            }
        }

        if (chance < 1 || chance > 100) {
            LogStream::sendError( ) << "natural_attacks: " << name << ": chance " << chance << " is outside 1..100" << endl;
            continue;
        }

        naturalAttacks.push_back( { name, skillManager->lookup( name ), attack, offhandAttack, chance, false } );
    }
}

/* The natural attack a bare-handed PC swing becomes, or -1 to punch as usual.
 * The row chance is the odds at 100% learned and scales with the skill. */
static int natural_attack( Character *ch, Character *victim, bool secondary )
{
    for (auto &row: naturalAttacks) {
        Skill *skill = skillManager->find( row.sn );

        if (!skill || !skill->isValid( )) {
            if (!row.warned)
                LogStream::sendError( ) << "natural_attacks: no skill '" << row.skillName << "'" << endl;
            row.warned = true;
            continue;
        }

        int learned = skill->getEffective( ch );
        if (learned <= 1)
            continue;

        if (number_percent( ) > row.chance * learned / 100)
            continue;

        skill->improve( ch, true, victim );
        return secondary ? row.offhandAttack : row.attack;
    }

    return -1;
}

void UndefinedOneHit::init( )
{
    WeaponOneHit::init( );

    if (wield || attackOverride >= 0 || ch->is_npc( ) || naturalAttacks.empty( ))
        return;

    int natural = natural_attack( ch, victim, secondary );
    if (natural < 0)
        return;

    // Swing as the natural attack: init again so its damage class follows the
    // same rule as any other attack.
    setAttack( natural );
    WeaponOneHit::init( );
}

bool UndefinedOneHit::canDamage( )
{
    // Read before Damage::canDamage: its adjustFighting() puts the victim into the
    // fight on this very blow, so afterwards every opener looks like a fight in progress.
    bool opener = (victim->fighting == 0);
    int openerPos = victim->position;

    if (!OneHit::canDamage( ))
        return false;

    if (!dam) 
        return true;

    if (ch != victim) {
        if (victim->is_mirror( )) {
            oldact(_("$c1 разбивается на мелкие осколки."),victim,0,0,TO_ROOM);
            extract_char(victim);
            return false;
        }
                
        // A samurai caught outside a fight may draw and cut before the blow lands
        // (Fenia skillcommand/iaido/apply), on the engagement's first landed blow.
        if (opener) {
            if (gsn_iaido->getCommand()->apply(ch, victim, secondary))
                return false;

            // A samurai feigning sleep springs up even when the draw fails: the
            // blow lands on a standing man, so take back damApplyPosition's bonus.
            if (openerPos < POS_FIGHTING && victim->position >= POS_FIGHTING) {
                int num = 3, den = 2;
                if (openerPos <= POS_SLEEPING) {
                    num = 2;
                    den = 1;
                }
                dam = dam * den / num;
                orig_dam = orig_dam * den / num;
            }
        }

        // Outermost first: the bat cloud, the shield held out in front, the blink,
        // then the weapons and hands, and the last-ditch dodge.
        if (gsn_bat_swarm->getCommand()->apply(ch, victim, secondary)
            || gsn_shield_block->getCommand()->apply(ch, victim, secondary)
            || gsn_blink->getCommand()->apply(ch, victim, secondary)
            || gsn_cross_block->getCommand()->apply(ch, victim, secondary)
            || gsn_parry->getCommand()->apply(ch, victim, secondary)
            || gsn_hand_block->getCommand()->apply(ch, victim, secondary)
            || gsn_dodge->getCommand()->apply(ch, victim, secondary))
        {
            return false;
        }
    }

    return true;
}

void UndefinedOneHit::protectPrayer( )
{
    if (victim->isAffected( gsn_liturgy )) 
        dam -= dam * (3 + victim->getModifyLevel( ) / 10) / 100;
}

/** Prevent attacks with chopped upper limbs. */
bool UndefinedOneHit::checkHands( )
{
    //TO-DO: provide better logic later, allow blobs, beasts etc. to hit without hands
    if (Char::lostWearloc(ch, wear_hands))
        return false;

    WearlocationReference &attackingHand = secondary ? wear_wrist_l : wear_wrist_r;
    if (Char::lostWearloc(ch, attackingHand))
        return false;

    return true;
}

bool UndefinedOneHit::canHit()
{
    if (!OneHit::canHit( ))
        return false;

    if (!checkHands( ))
        return false;
    
    return true;
}

void UndefinedOneHit::calcDamage( )
{
    damBase( );
    damApplyMasterHand( );
    damapply_class(ch, dam);
    damApplyMasterSword( );
    damApplyMasterStaff( );
    damApplyDamroll( );
    damApplyLowHp( );
    damApplyAttitude( );
    damApplyDeathblow( );
    damApplySoulLust( );
    damApplyMounted( );
    damApplyCounter( );
    damApplyReligion();
    damApplySubclass( );

    damNormalize( );

    protectBlow( wield );

    // Normal hits get the shroud only from a clan that bought it; skill hits always did.
    if (IS_GOOD( ch ) && victim->isAffected( gsn_shadow_shroud ) && clan_char_owns( victim, "shadow-shroud" ))
        protectShadowShroud( );

    if (wield)
        protectMaterial( wield );
}

void UndefinedOneHit::priorDamageEffects( )
{
    damEffectMasterHand( );
    damEffectMasterSword( );
    damEffectCriticalStrike( );
    msgOpeners( );
}

bool UndefinedOneHit::mprog_hit()
{
    DLString damType = damage_table.name( dam_type );
    
    FENIA_CALL( victim, "Hit", "CisO", ch, dam, damType.c_str( ), wield );
    FENIA_NDX_CALL( victim->getNPC( ), "Hit", "CCisO", victim, ch, dam, damType.c_str( ), wield );

    for (auto &paf: victim->affected.findAllWithHandler())
        if (paf->type->getAffect() && paf->type->getAffect()->onHit(SpellTarget::Pointer(NEW, victim), paf, ch, dam, damType.c_str(), wield))
            return true;

    return false;
}

void UndefinedOneHit::postDamageEffects( )
{
    damEffectDeathblowStun( );
    damEffectDestroyEquipment( );
    damEffectFeeble( );
    damEffectFunkyWeapon( );
    damEffectMasterStaff( );
    gsn_slice->getCommand()->apply(ch, victim, secondary);
    damEffectCriticalWound( );
    damEffectVorpal();
}

/**
 * A critical slash or pierce opens a bleeding wound. What the wound does
 * (who bleeds, how long, how much) lives in the onWeaponCrit Fenia trigger
 * (dreamland_fenia global/onWeaponCrit/bleed). wield is null for natural
 * attacks: claws and fangs bleed too.
 */
void UndefinedOneHit::damEffectCriticalWound( )
{
    if (!critical || dam <= 0)
        return;

    if (dam_type != DAM_SLASH && dam_type != DAM_PIERCE)
        return;

    if (victim->in_room != ch->in_room)
        return;

    try {
        gprog_nocatch("onWeaponCrit", "CCOi", ch, victim, wield, dam);
    }
    catch (const VictimDeathException &) {
        throw;
    }
    catch (const ::Exception &e) {
        FeniaManager::getThis()->croak(
            0, Scripting::Register("onWeaponCrit"), e);
    }
}

/**
 * One, two! One, two! and through and through
 * The vorpal blade went snicker-snack!
 * He left it dead, and with its head
 * He went galumphing back.
 * 
 * Раз-два, раз-два! Горит трава,
 * Взы-взы — стрижает меч,
 * Ува! Ува! И голова
 * Барабардает с плеч!
 */ 
void UndefinedOneHit::damEffectVorpal()
{
    // Will work for both first and second wield, if worn.
    if (!wield || ch->fighting != victim)
        return;

    if (!IS_WEAPON_STAT(wield, WEAPON_VORPAL))
        return;

    // No vorpal from mobs: repeats sun sword logic, can be easily changed if needed.
    if (ch->is_npc())
        return;

    if (victim->is_immortal())
        return;

    // Chances are 1% for goods and 0.5% for others. Generic 'vorpal' warning is shown more often.
    if (!chance(5)) 
        return;

    MultiMessage msgAll;

    if (get_weapon_class(wield) == WEAPON_SWORD)
        msgAll = _("{mРаз-два, раз-два! Горит трава, взы-взы стрижает меч!{x");
    else if (get_weapon_class(wield) == WEAPON_AXE)
        msgAll = _("{mРаз-два! Раз-два! Горит трава, взы-взы свирчит топор!{x");
    else if (get_weapon_class(wield) == WEAPON_POLEARM)
        msgAll = _("{mРаз-два! Раз-два! Горит трава, взы-взы свирчит бердыш!{x");
    else if (get_weapon_class(wield) == WEAPON_WHIP)
        msgAll = _("{mРаз-два! Раз-два! Горит трава, взы-взы стрижает плеть!{x");
    else if (get_weapon_class(wield) == WEAPON_DAGGER)
        msgAll = _("{mРаз-два! Раз-два! Горит трава, взы-взы стрижает нож!{x");
    else
        msgAll = _("{mРаз-два! Раз-два! Горит трава, взы-взы свирчит клинок!{x");

    ch->in_room->echo(POS_RESTING, msgAll);

    if (!chance(IS_GOOD(ch) ? 20 : 10))
        return;

    // Legends and bosses (mob tiers 1-2) keep their heads; the verse still
    // rings out above (docs/plans/tier-audit.md M4).
    if (victim->is_npc( )) {
        int tier = victim->getNPC( )->getTier( );
        if (tier >= 1 && tier <= 2)
            return;
    }

    MultiMessage msgVict, msgOther;
    if (get_weapon_class(wield) == WEAPON_SWORD) {
        msgOther = _("{mУва! Ува! И %1$C2 голова барабардает с плеч!{x");
        msgVict = _("{mУва! И твоя голова барабардает с плеч!{x");
    } else if (get_weapon_class(wield) == WEAPON_AXE) {
        msgOther = _("{mУва! %1$^C1 без головы остал%1$Gось|ся|ась|ись с этих пор!{x");
        msgVict = _("{mУва! И ты без головы остал%1$Gось|ся|ась|ись с этих пор!{x");
    } else if (get_weapon_class(wield) == WEAPON_POLEARM) {
        msgOther = _("{mУва! %1$C2 котелок скосило как камыш!{x");
        msgVict = _("{mУва! Ува! Твой котелок скосило как камыш!{x");
    } else if (get_weapon_class(wield) == WEAPON_WHIP) {
        msgOther = _("{mУва! %1$C3 с головой не подружиться впредь!{x");
        msgVict = _("{mУва! И тебе с головой не подружиться впредь!{x");
    } else if (get_weapon_class(wield) == WEAPON_DAGGER) {
        msgOther = _("{mУва! Ты голову %1$C2 у ног своих найдешь!{x");
        msgVict = _("{mУва! Ты голову свою у ног своих найдешь!{x");
    } else {
        msgOther = _("{mУва! %1$C2 голова лежит у твоих ног!{x");
        msgVict = _("{mУва! И твоя голова лежит у твоих ног!{x");
    }

    victim->pecho(msgVict, victim);
    if (!sandbox_actor( victim )) {
        victim->recho(msgOther, victim);
        victim->recho(_("%^C1 уже ТРУП!!"), victim);
    }
    victim->pecho(_("Тебя УБИЛИ!"));

    eventBus->publish(CharDeathEvent(victim, ch, 0, "vorpal", dam_type));
    throw VictimDeathException( );
}

/*-----------------------------------------------------------------------------
 * Trilingual attack nouns (Trello 2594)
 *
 * attack_table keeps the RU noun (byte-identical); the en/ua forms live in
 * config/fight/attack_nouns.json and are loaded + exposed by fight_core
 * (attacks.cpp: attack_noun_en/attack_noun_ua), shared with the Fenia
 * ObjectWrapper identify bindings. A RU viewer -- or any viewer with a missing
 * en/ua cell -- gets the RU InflectedString exactly as before (zero-regression).
 *----------------------------------------------------------------------------*/
void UndefinedOneHit::message( )
{
    DLString ru = attack_table[attack].noun;
    DLString en = attack_noun_en(attack);
    DLString ua = attack_noun_ua(attack);
    Grammar::MultiGender gender = attack_table[attack].gender;

    // A staff's other end (fight.cpp staff_offend_hit) has a noun of its own. Never the
    // bare "other end": the room line would read as the striker's own other end.
    if (offEnd) {
        ru = "удар другим концом посоха";
        en = "strike with the other end";
        ua = "удар іншим кінцем посоха";
        gender = Grammar::MultiGender::MASCULINE;
    }

    MultiInflectedString noun(ru, en, ua, gender);

    if (immune) {
        if (ch == victim) {
            msgRoom(_("%2$^O1 %3$C2 бессил%2$Gьно|ен|ьна|ьны против %3$P4 сам%3$Gого|ого|ой|их"), dam, &noun, ch);
            msgChar(_("Тебе повезло, у тебя иммунитет к этому"), dam);
        }
        else {
            msgRoom(_("%2$^O1 %3$C2 бессил%2$Gьно|ен|ьна|ьны против %4$C2"), dam, &noun, ch, victim);
            msgChar(_("%2$^T1 %2$O1 бессил%2$Gьно|ен|ьна|ьны против %3$C2"), dam, &noun, victim);
            msgVict(_("Против тебя %3$O1 %2$C2 бессил%3$Gьно|ен|ьна|ьны"), dam, ch, &noun);
        }
    }
    else {
        if (ch == victim) {
            msgRoom( _("%2$^O1 %3$C2\6себя"), dam, &noun, ch );
            msgChar( _("%2$^T1 %2$O1\6тебя"), dam, &noun );
        }
        else {
            if ( dam == 0 )
            {
                msgRoom( _("%2$^O1 %3$C2\6%4$C2"), dam, &noun, ch, victim );
                msgChar( _("%2$^T1 %2$O1\6%3$C2"), dam, &noun, victim );
            }
            else {
                msgRoom( _("%2$^O1 %3$C2\6%4$C4"), dam, &noun, ch, victim );
                msgChar( _("%2$^T1 %2$O1\6%3$C4"), dam, &noun, victim );
            }
            msgVict( _("%2$^O1 %3$C2\6тебя"), dam, &noun, ch );
        }
    }
}



/*----------------------------------------------------------------------------
 * Damage increasing skills
 *---------------------------------------------------------------------------*/

/*
 * critical strike
 */
void UndefinedOneHit::damEffectCriticalStrike( )
{
    Debug d(ch, "debug_critical", "critical");
    int diceroll, chance, skill, stun_chance, blind_chance;
    Affect baf;

    skill = gsn_critical_strike->getEffective( ch );
    stun_chance = 75; // base thresholds
    blind_chance = 95;
    chance = 0;        
            
    //////////////// ELIGIBILITY CHECKS ////////////////
            
    if ( ch == victim )
        return;

    if ( skill <= 1)
        return;

    if ( dam == 0 )
        return;

    if ( SHADOW(ch) )
        return;
            
    // bare hands messages
    MultiMessage msgVictBasic = _("$c1 наносит тебе предательский удар в печень!");
    MultiMessage msgCharBasic = _("Ты наносишь $C3 предательский удар в печень!");
    MultiMessage msgVictStun = _("{W$c1 обездвиживает тебя предательским ударом по печени!{x");
    MultiMessage msgCharStun = _("{WТы обездвиживаешь $C4 предательским ударом по печени!{x");
    MultiMessage msgVictBlind = _("{y$c1 внезапно ослепляет тебя, ткнув пальцем прямо в глаз!{x");
    MultiMessage msgCharBlind = _("{yТы внезапно ослепляешь $C4, ткнув пальцем прямо в глаз!{x");
    MultiMessage msgVictHeart = _("{RНеожиданно изловчившись, $c1 наносит мощнейшую серию ударов тебе ПРЯМО В СЕРДЦЕ!!!{x");
    MultiMessage msgCharHeart = _("{RНеожиданно изловчившись, ты наносишь мощнейшую серию ударов $C3 ПРЯМО В СЕРДЦЕ!!!{x");

    if (wield) {        
            switch( get_weapon_class(wield) ) {
            case WEAPON_SWORD:
                        msgVictBasic = _("$c1 наносит тебе внезапный удар мечом в печень!");
                        msgCharBasic = _("Ты наносишь $C3 внезапный удар мечом в печень!");
                        msgVictStun = _("{W$c1 обездвиживает тебя внезапным ударом меча в печень!{x");
                        msgCharStun = _("{WТы обездвиживаешь $C4 внезапным ударом меча в печень!{x");
                        msgVictBlind = _("{y$c1 наносит тебе удар мечом в голову!{/Кровь заливает тебе глаза, ты ничего не видишь!{x");
                        msgCharBlind = _("{yТы ослепляешь $C4, нанеся удар мечом в голову!{x");
                        msgVictHeart = _("{RНеожиданно изловчившись, $c1 вонзает тебе меч ПРЯМО В СЕРДЦЕ!!!{x");
                        msgCharHeart = _("{RНеожиданно изловчившись, ты вонзаешь $C3 меч ПРЯМО В СЕРДЦЕ!!!{x");
                        break;
            case WEAPON_DAGGER:
                        msgVictBasic = _("$c1 внезапно всаживает тебе кинжал в печень!");
                        msgCharBasic = _("Ты внезапно всаживаешь $C3 кинжал в печень!");
                        msgVictStun = _("{W$c1 обездвиживает тебя, внезапно всаживая кинжал в печень!{x");
                        msgCharStun = _("{WТы обездвиживаешь $C4, внезапно всаживая кинжал в печень!{x{x");
                        msgVictBlind = _("{y$c1 внезапно ослепляет тебя, ткнув кинжалом прямо в глаз!{x");
                        msgCharBlind = _("{yТы внезапно ослепляешь $C4, ткнув кинжалом прямо в глаз!{x");
                        msgVictHeart = _("{RНеожиданно изловчившись, $c1 вонзает тебе кинжал ПРЯМО В СЕРДЦЕ!!!{x");
                        msgCharHeart = _("{RНеожиданно изловчившись, ты вонзаешь $C3 кинжал ПРЯМО В СЕРДЦЕ!!!{x");
                        break;
            default:
                        msgVictBlind = _("{y$c1 наносит тебе удар в голову!{/Кровь заливает тебе глаза, ты ничего не видишь!{x");
                        msgCharBlind = _("{yТы ослепляешь $C4 быстрым ударом в голову!{x");
                        msgVictHeart = _("{RНеожиданно изловчившись, $c1 наносит тебе удар ПРЯМО В СЕРДЦЕ!!!{x");
                        msgCharHeart = _("{RНеожиданно изловчившись, ты наносишь $C3 удар ПРЯМО В СЕРДЦЕ!!!{x");
                        break;
            }
    }            
    // thieves/druids have +10% to blind:       65 / 95 / 100  
    // ninjas and rangers have +10% to stun:    85 / 95 / 100
    // samurai have +10% to strike heart:       75 / 85 / 100
    // everyone else:                           75 / 95 / 100 
    
    if ( ch->getProfession( ) == prof_ranger ) {                    
            if (!RoomUtils::isNature(ch->in_room))
                return;
            msgVictBasic = _("$c1 внезапно сотрясает землю мощным ударом!");
            msgCharBasic = _("Ты сотрясаешь землю мощным ударом, заставая врасплох $C4!");
            msgVictStun = _("{W$c1 сотрясает землю мощным ударом, обездвиживая тебя!{x");
            msgCharStun = _("{WТы сотрясаешь землю мощным ударом, обездвиживая $C4!{x");
            msgVictBlind = _("{y$c1 внезапной серией ударов поднимает вихрь листьев, ослепляя тебя!{x");
            msgCharBlind = _("{yТы внезапной серией ударов поднимаешь вихрь листьев, ослепляя $C4!{x");
            msgVictHeart = _("{R$c1 призывает силу Природы, нанося тебе мощнейший удар прямо в сердце!{x");
            msgCharHeart = _("{RТы призываешь силу Природы, нанося $C3 мощнейший удар прямо в сердце!{x");

            stun_chance = 85;
    }
    if ( ch->getProfession( ) == prof_druid ) {
            if (!ch->isAffected(gsn_shapeshift))
                return;
            msgVictBasic = _("$c1 внезапно всаживает тебе когти в печень!");
            msgCharBasic = _("Ты внезапно всаживаешь $C3 когти в печень!");
            msgVictStun = _("{W$c1 разрывает когтями печень, обездвиживая тебя!{x");
            msgCharStun = _("{WТы разрываешь когтями печень, обездвиживая $C4!{x");
            msgVictBlind = _("{y$c1 царапает когтями глаза, ослепляя тебя!{x");
            msgCharBlind = _("{yТы царапаешь когтями глаза, ослепляя $C4!{x");
            msgVictHeart = _("{R$c1 всаживает острые когти тебе прямо в сердце!{x");
            msgCharHeart = _("{RТы всаживаешь острые когти прямо в сердце $C2!{x");

            stun_chance = 65;
    }

    if ( ch->getProfession( ) == prof_thief ) {
            if ( (!wield) || (get_weapon_class(wield) != WEAPON_DAGGER) )
                        return;                
            stun_chance = 65;        
    }
    if ( ch->getProfession( ) == prof_ninja ) {
            stun_chance = 85;
    }   
    if ( ch->getProfession( ) == prof_samurai ) {
            if ( (wield) && (get_weapon_class(wield) == WEAPON_SWORD) ) {
                    msgVictBlind = _("{yИспользуя технику кирикаэси, $c1 наносит серию ударов в голову!{/Кровь заливает тебе глаза, ты ничего не видишь!{x");
                    msgCharBlind = _("{yИспользуя технику кирикаэси, ты ослепляешь $C4. Мэн!{x");
                    msgVictHeart = _("{RИспользуя технику кацуги-вадза, $c1 внезапно наносит удар особой силы!!!{x");
                    msgCharHeart = _("{RИспользуя технику кацуги-вадза, ты внезапно наносишь $C3 удар особой силы!!!{x");
            }
            if (!wield) {
                    msgVictBasic = _("$c1 наносит тебе внезапный удар пяткой в печень!");
                    msgCharBasic = _("Ты наносишь $C3 внезапный удар пяткой в печень!");
                    msgVictStun = _("{W$c1 обездвиживает тебя внезапным ударом пяткой в печень!{x");
                    msgCharStun = _("{WТы обездвиживаешь $C4 внезапным ударом пяткой в печень!{x");
            }            
            blind_chance = 85;
    }
                            
    d.log(stun_chance, "stun_chance");
    d.log(blind_chance, "blind_chance");
    d.log(chance, "chance");

    //////////////// PROBABILITY CHECKS ////////////////
        
    chance += skill / 10;
    d.log(chance, "skill");
    chance += skill_level_bonus(*gsn_critical_strike, ch);    
    d.log(chance, "bonus");

    if ( victim->getModifyLevel() > ch->getModifyLevel() ) {
        chance -= ( victim->getModifyLevel() - ch->getModifyLevel() );
        d.log(chance, "lvl");
    }

    if ( victim->getModifyLevel() < ch->getModifyLevel() ) {
        chance += ( ch->getModifyLevel() - victim->getModifyLevel() );
        d.log(chance, "lvl");
    }

    if ( IS_AFFECTED(ch,AFF_WEAK_STUN) ) {
        chance = chance / 2;
        d.log(chance, "stun");
    }

    if (IS_QUICK(ch)) {
        chance += 5;
        d.log(chance, "quick");
    }

    if (IS_QUICK(victim)) {
        chance -= 5;
        d.log(chance, "quick");
    }

    // The fencer's flow stance, the daring one: points added to the chance
    // (fight/subclasses.json fencer.stance.flow.crit), scaled from
    // stance.payoff_floor percent unlearned to the full bonus mastered.
    if (!ch->is_npc( ) && ch->isAffected( gsn_flow_stance )) {
        const Json::Value &st = subclass_rules( "fencer" )["stance"];
        int floor = st.isMember( "payoff_floor" ) ? st["payoff_floor"].asInt( ) : 100;
        int pct = floor + (100 - floor) * gsn_flow_stance->getEffective( ch ) / 100;
        chance += st["flow"]["crit"].asInt( ) * pct / 100;
        d.log(chance, "flow stance");
    }
    
    d.log(chance, "final chance");

    if ( number_percent() > chance ) {
        gsn_critical_strike->improve( ch, false, victim );        
        return;
    }
        
    //////////////// SUCCESS: CALCULATING EFFECT ////////////////
        
    gsn_critical_strike->improve( ch, true, victim );        
    diceroll = number_percent( );
    d.log(diceroll, "diceroll");

    // requires according body parts: guts (liver), eye, heart
    if (diceroll < stun_chance) {
        if (IS_SET(victim->parts, PART_GUTS)) {
            // stun only in 15-35% chance, otherwise just damage
            if (diceroll >= 50) {
                victim->setWaitViolence( 2 );
                oldact( msgVictStun, ch, 0, victim, TO_VICT);
                oldact( msgCharStun, ch, 0, victim, TO_CHAR);
            } 
            else {
                oldact( msgVictBasic, ch, 0, victim, TO_VICT);
                oldact( msgCharBasic, ch, 0, victim, TO_CHAR);
            }
            dam += (dam * number_range( 2, 5 )) / 5;  // +40-100% damage   
        }
        else dam += (dam * number_range( 1, 4 )) / 10;  // +10-40% damage if no body parts
    }
    else if (diceroll < blind_chance) {
        if (!IS_AFFECTED(victim,AFF_BLIND) && IS_SET(victim->parts, PART_EYE))
        {
            oldact( msgVictBlind, ch, 0, victim, TO_VICT);
            oldact( msgCharBlind, ch, 0, victim, TO_CHAR);

            baf.bitvector.setTable(&affect_flags);
            baf.type     = gsn_critical_strike;
            baf.level    = ch->getModifyLevel();
            baf.location = APPLY_HITROLL;
            baf.modifier     = -1 * ch->getModifyLevel() / 10;
            baf.duration     = number_range(1,5);
            baf.bitvector.setValue(AFF_BLIND);
            affect_to_char( victim, &baf );

            dam += dam * number_range( 1, 2 );  // +100-200% damage 
        }
        else dam += (dam * number_range( 1, 4 )) / 10;  // +10-40% damage if no body parts
    }
    else {
        if (IS_SET(victim->parts, PART_HEART)) {
            oldact( msgVictHeart, ch, 0, victim, TO_VICT);
            oldact( msgCharHeart, ch, 0, victim, TO_CHAR);
            dam += dam * number_range( 2, 5 ); // +200-500% damage
        }
        else dam += (dam * number_range( 1, 4 )) / 10;  // +10-40% damage if no body parts
    }
}

void UndefinedOneHit::damApplyMasterSword( )
{
    if (weapon_sn != gsn_sword)
        return;

    // The mastery is the samurai's bond with the katana: other swords get nothing.
    if (!IS_WEAPON_STAT(wield, WEAPON_KATANA))
        return;

    if (number_percent( ) > gsn_mastering_sword->getEffective( ch ))
        return;

    gsn_mastering_sword->improve( ch, true, victim );
    dam = dam * 150 /100;
}

/*
 * Shalafi staff mastery, part one: a staff hits harder for any class, so the
 * order's warriors get something out of it too.
 */
void UndefinedOneHit::damApplyMasterStaff( )
{
    if (weapon_sn != gsn_staff || ch->is_npc( ))
        return;

    if (!gsn_mastering_staff->usable( ch, false ))
        return;

    if (number_percent( ) > gsn_mastering_staff->getEffective( ch ))
        return;

    gsn_mastering_staff->improve( ch, true, victim );
    dam = dam * 125 / 100;
}

/*
 * Shalafi staff mastery, part two: an imbued staff sometimes casts its offensive
 * spell at the foe by itself, about 1 hit in 20 at full mastery. The charge is
 * not spent, but an empty staff stays silent.
 */
void UndefinedOneHit::damEffectMasterStaff( )
{
    if (!wield || weapon_sn != gsn_staff || ch->is_npc( ))
        return;

    if (ch->fighting != victim || victim->in_room != ch->in_room)
        return;

    if (!gsn_mastering_staff->usable( ch, false ))
        return;

    int skill = gsn_mastering_staff->getEffective( ch );
    if (skill <= 1 || number_range( 1, 2000 ) > skill)
        return;

    const Json::Value *c = charged_props( wield );
    if (!c || !charged_wielded( *c ) || charged_charges( *c ) <= 0)
        return;

    DLString spellName = (*c).isMember( "spell" ) && (*c)["spell"].isString( ) ? (*c)["spell"].asString( ) : "";
    if (magic_item_autocast_blocked( spellName ))
        return;

    Skill *spellSkill = skillManager->findExisting( spellName );
    Spell::Pointer spell;
    if (!spellSkill || !( spell = spellSkill->getSpell( ) ))
        return;

    if (spell->getSpellType( ) != SPELL_OFFENSIVE)
        return;

    SpellTarget::Pointer target;
    int t = spell->getTarget( );
    if (IS_SET( t, TAR_CHAR_ROOM ))
        target = SpellTarget::Pointer( NEW, victim );
    else if (IS_SET( t, TAR_ROOM|TAR_PEOPLE ))
        target = SpellTarget::Pointer( NEW, ch->in_room );
    else
        return;

    int level = std::min( (int)ch->getModifyLevel( ), charged_int( *c, "level", wield->level ) );

    oldact(_("$o1 в твоих руках отзывается на удар, и с навершия срывается заклинание!"), ch, wield, 0, TO_CHAR);
    oldact(_("$o1 в руках $c2 отзывается на удар, и с навершия срывается заклинание!"), ch, wield, 0, TO_ROOM);

    // A kill travels on as VictimDeathException, like a WEAPON_SPELL kill.
    spell_nocatch( spell, level, ch, target, 0 );
}

// Does ch hold the weapons of the berserker right now: a fitting main hand
// and, when the record says dual, a fitting second weapon too. Read at every
// hit, so a weapon swap mid-rage drops the band at once.
static bool berserker_weapons_ok( Character *ch )
{
    const Json::Value &rules = subclass_rules( "berserker" );
    if (!rules.isObject( ))
        return false;

    if (!subclass_weapon_fits( rules, get_eq_char( ch, wear_wield ), ch ))
        return false;

    Object *second = get_eq_char( ch, wear_second_wield );
    if (second)
        return subclass_weapon_fits( rules, second, ch );

    return !rules["dual"].asBool( );
}

/*
 * Wounded fighters hit harder: the samurai with fudoshin below half health,
 * the berserker in a blood frenzy below full health (blood_frenzy.band_from
 * and band_cap, fight/subclasses.json). The frenzy also adds
 * blood_frenzy.dam_pct percent at any health. Shame (hazukure) switches fudoshin off; the
 * frenzy counts only while the frenzy marker and berserk are both on and
 * the berserker weapons are in hand.
 */
void UndefinedOneHit::damApplyLowHp( )
{
    if (ch->is_npc( ) || ch->max_hit <= 0)
        return;

    int pct = ch->hit * 100 / ch->max_hit;

    if (pct < 50 && gsn_fudoshin->usable( ch, false ) && !ch->isAffected( gsn_hazukure ))
        damApplyLowHpBand( &*gsn_fudoshin, pct, 50, 20 );

    // The frenzy marker counts only while the rage itself is on: fear or
    // calm can end berserk before the marker runs out.
    if (!ch->isAffected( gsn_blood_frenzy ) || !ch->isAffected( gsn_berserk )
            || !gsn_blood_frenzy->usable( ch, false )
            || !berserker_weapons_ok( ch ))
        return;

    const Json::Value &frenzy = subclass_rules( "berserker" )["blood_frenzy"];
    int flat = frenzy["dam_pct"].asInt( );
    if (flat > 0)
        dam += (int)( (long long)dam * flat * gsn_blood_frenzy->getEffective( ch ) / 10000 );

    int from = frenzy["band_from"].asInt( );
    if (pct < from)
        damApplyLowHpBand( &*gsn_blood_frenzy, pct, from, frenzy["band_cap"].asInt( ) );
    else
        gsn_blood_frenzy->improve( ch, true, victim );
}

/*
 * The low health band: nothing at from% hp, growing linearly to +cap percent
 * at 10% hp and flat below, scaled by how well the skill is learned.
 */
void UndefinedOneHit::damApplyLowHpBand( Skill *skill, int pct, int from, int cap )
{
    long long span = from - 10;
    if (span <= 0 || cap <= 0)
        return;

    long long band = from - max( pct, 10 ); // 0..span
    dam += (int)( (long long)dam * band * skill->getEffective( ch ) * cap / ( span * 10000 ) );
    skill->improve( ch, true, victim );
}

void UndefinedOneHit::damEffectMasterSword( ) 
{
    Object *katana = wield;

    if (weapon_sn != gsn_sword)
        return;

    if (!IS_WEAPON_STAT(katana, WEAPON_KATANA))
        return;
    
    if (katana->extraDescriptions.empty())
        return;
    
    // TODO check all descriptions or make it an owner
    DLString edText = katana->extraDescriptions.front()->description.get(LANG_DEFAULT);
    if (!String::contains(edText, ch->getNameC()) && !String::contains(edText, ch->getNameP('2')))
        return;

    if (immune_check( victim, dam_type, dam_flag ) == RESIST_IMMUNE)
        return;
     
    if (ch->getModifyLevel( ) - victim->getModifyLevel( ) > 10)
        return;

    // Mastery counts every hit it lands on; without it the blade still
    // grows, three times slower.
    if (number_percent( ) > gsn_mastering_sword->getEffective( ch ) && number_range( 1, 3 ) != 1)
        return;

    katana->cost++;
    
    if (katana->cost <= 249)
        return;
            
    katana->cost = 0;

    // The blade grows with its owner: dice are cut for the blade's level, so a
    // katana forged at 60 catches up with a samurai who has outgrown it. Done
    // before the hr/dr step so their caps also follow the new level. Exact
    // owner only: the ED check above is a substring match. Tier 2 mirrors the
    // forge in dreamland_fenia craft/blacksmith craftKatanaMakeFn.
    if (katana->hasOwner( ch ) && katana->level < ch->getRealLevel( )) {
        katana->level = ch->getRealLevel( );
        WeaponGenerator()
            .item(katana)
            .valueTier(2)
            .assignValues();
    }

    WeaponGenerator()
        .item(katana)
        .skill(gsn_katana)
        .hitrollTier(1)
        .damrollTier(1)
        .incrementHitroll()
        .incrementDamroll();

    oldact(_("$o1 $c2 загорается {Cголубым светом{x."), ch, katana, 0, TO_ROOM);
    if (secondary)
        oldact(_("$o1 в твоей левой руке загорается {Cголубым светом{x."), ch, katana, 0, TO_CHAR);
    else
        oldact(_("$o1 в твоей правой руке загорается {Cголубым светом{x."), ch, katana, 0, TO_CHAR);
}

void UndefinedOneHit::damApplyDeathblow( ) 
{
    int chance;
    
    if (ch->is_npc( ) || !gsn_deathblow->usable( ch, false ))
        return;
    
    chance = gsn_deathblow->getEffective( ch );
    bool upgraded = chance > 0 && clan_char_owns( ch, "deathblow+" );

    if (victim->is_npc( ) && victim->getNPC( )->behavior && !victim->getNPC( )->behavior->isAfterCharm( )) {
        if (victim->getProfession( )->getFlags( victim ).isSet(PROF_MAGIC))
            chance /= (upgraded ? 7 : 8);
        else
            chance /= (upgraded ? 8 : 10);
    }
    else
        chance /= (upgraded ? 5 : 6);
    
    if (number_percent( ) < chance) {
        int clevel = max( (short)2, ch->getPC( )->getClanLevel( ) );
        int mlevel = ch->getModifyLevel( );
        int min_dam = dam + dam * 2 * clevel * mlevel / (600);
        int max_dam = dam + dam * 4 * clevel * mlevel / (600);

        dam = number_range( min_dam, max_dam );

        oldact(_("Твои руки наполняются смертоносной силой!"),ch,0,0,TO_CHAR);
        oldact(_("Руки $c2 наполняются смертоносной силой!"),ch,0,0,TO_ROOM);
        gsn_deathblow->improve( ch, true, victim );

        // Upgrade: a short stun, applied once the hit lands (damEffectDeathblowStun).
        if (upgraded && number_percent( ) < 25)
            deathblowStun = true;
    }
    else
        gsn_deathblow->improve( ch, false, victim );
}

void UndefinedOneHit::damApplySoulLust( )
{
    if (IS_GOOD( victim ) && ch->isAffected( gsn_soul_lust ) && clan_char_owns( ch, "soul-lust" ))
        dam += dam * ch->getModifyLevel( ) / 1200;
}

Character *charge_attacker = 0;

OpenerGuard::OpenerGuard( Character *charge )
{
    charge_attacker = charge;
}

OpenerGuard::~OpenerGuard( )
{
    charge_attacker = 0;
}

static Character *round_striker = 0;
static int round_landed = 0;

RoundGuard::RoundGuard( Character *striker )
{
    round_striker = striker;
    round_landed = 0;
}

RoundGuard::~RoundGuard( )
{
    round_striker = 0;
    round_landed = 0;
}

void round_blow_landed( Character *ch )
{
    if (ch == round_striker && ++round_landed == 11)
        achievement( ch, "eleven_strikes" );
}

// Mounted fighting from the clan catalog: cavalry, a lance, and the lance charge.
void UndefinedOneHit::damApplyMounted( )
{
    if (!MOUNTED( ch ) || !ch->mount->is_npc( ))
        return;

    int cavalry = 0;
    if (gsn_cavalry->usable( ch, false ) && clan_char_owns( ch, "cavalry" )) {
        cavalry = gsn_cavalry->getEffective( ch );
        dam += dam * cavalry * 15 / 10000;
    }

    if (wield && get_weapon_class( wield ) == WEAPON_LANCE
        && gsn_lance->usable( ch, false ) && clan_char_owns( ch, "lance" ))
    {
        dam += dam / 5;

        if (charge_attacker == ch && !secondary) {
            charge_attacker = 0;
            charged = true;
            dam *= 2;
            // A kill by this blow reads "lance" in onDeath (achievement lanced).
            deathReason = "lance";
        }
    }

    // Rising in the stirrups: a weapon blow now and then lands harder. Never on top of the charge.
    if (cavalry > 0 && wield && !charged && number_percent( ) <= cavalry / 10) {
        stirrups = true;
        dam = dam * 3 / 2;
    }
}

// After canDamage: only a hit that got past parry and dodge announces its opener.
void UndefinedOneHit::msgOpeners( )
{
    if (charged) {
        oldact(_("Ты на полном скаку таранишь $C4 копьем!"), ch, 0, victim, TO_CHAR);
        oldact(_("$c1 на полном скаку таранит тебя копьем!"), ch, 0, victim, TO_VICT);
        oldact(_("$c1 на полном скаку таранит $C4 копьем!"), ch, 0, victim, TO_NOTVICT);
    }

    if (stirrups) {
        ch->pecho(POS_RESTING, _("Ты привстаешь в стременах и обрушиваешь удар на %2$C4!"), ch, victim);
        victim->pecho(POS_RESTING, _("%1$^C1 привста%1$nет|ют в стременах и обрушива%1$nет|ют на тебя удар!"), ch, victim);
    }
}

// deathblow+: never extends a stun already running. Mobs lose a round, players are dazed.
void UndefinedOneHit::damEffectDeathblowStun( )
{
    if (!deathblowStun)
        return;

    if (victim->is_npc( )) {
        if (victim->wait > 0)
            return;
        victim->setWaitViolence( 1 );
        oldact(_("Твой смертельный удар оглушает $C4!"), ch, 0, victim, TO_CHAR);
        oldact(_("Смертельный удар $c2 оглушает $C4!"), ch, 0, victim, TO_NOTVICT);
    }
    else {
        if (victim->daze > 0)
            return;
        victim->setDazeViolence( 1 );
        oldact(_("Твой смертельный удар ошеломляет $C4!"), ch, 0, victim, TO_CHAR);
        oldact(_("Смертельный удар $c2 ошеломляет тебя!"), ch, 0, victim, TO_VICT);
        oldact(_("Смертельный удар $c2 ошеломляет $C4!"), ch, 0, victim, TO_NOTVICT);
    }
}

void UndefinedOneHit::damEffectMasterHand()
{
    Debug d(ch, "debug_ninja", "stun");
    int diceroll, skill, level;
    float chance, skill_mod, stat_mod, level_mod, quick_mod;
    Affect af;

    skill = gsn_mastering_pound->getEffective(ch);
    level = skill_level(*gsn_mastering_pound, ch);

    chance = 0;
    diceroll = number_percent();

    //////////////// BASE MODIFIERS //////////////// TODO: add this to XML
    skill_mod = 0.1;
    stat_mod = 0.01;
    level_mod = 0.01;
    quick_mod = 0.05;

    //////////////// ELIGIBILITY CHECKS ////////////////

    if (skill <= 1)
        return;

    if (dam == 0)
        return;

    if (SHADOW(ch))
        return;

    if (wield)
        return;

    if (diceroll > skill)
        return;

    //////////////// SUCCESS: CALCULATING EFFECT ////////////////

    chance += skill * skill_mod;
    d.log(chance, "skill");
    chance += (ch->getCurrStat(STAT_STR) - victim->getCurrStat(STAT_CON)) * stat_mod * 100;
    d.log(chance, "stats");
    chance += (level - victim->getModifyLevel()) * level_mod * 100;
    d.log(chance, "lvl");

    if ( victim->isAffected(gsn_nerve) ) {
        chance = chance + 5;        
        d.log(chance, "nerve");         
    }
            
    if (IS_AFFECTED(ch, AFF_WEAK_STUN)) {
        chance = chance / 2;
        d.log(chance, "stun");        
    }

    if (IS_QUICK(ch)) {
        chance += quick_mod * 100;
        d.log(chance, "quick");
    }
    if (IS_QUICK(victim)) {
        chance -= quick_mod * 100;
        d.log(chance, "quick");
    }
    // normalize chance, maxed at 15%
    chance = (int)URANGE(1, (int)chance, 15);
    d.log(chance, "final");

    if (diceroll > chance)
        return;

    if ( (victim->isAffected(gsn_nerve)) && (number_percent() < 15) )
        ch->pecho(_("С ослабленными нервными окончаниями оглушить противника становится легче."));        
                
    if (!IS_AFFECTED(victim, AFF_WEAK_STUN)) {
        SET_BIT(victim->affected_by, AFF_WEAK_STUN);
        if (ch != victim) {
            oldact(_("{rТвой удар в голову слегка оглушает $C4!{x"), ch, 0, victim, TO_CHAR);
            oldact(_("{r$c1 слегка оглушает тебя ударом в голову!{x"), ch, 0, victim, TO_VICT);
            oldact(_("{r$c1 слегка оглушает $C4 ударом в голову!{x"), ch, 0, victim, TO_NOTVICT);
        } else {
            oldact(_("{rТвой удар отклонен тебе ж в голову! Ты слегка оглушаешь СЕБЯ!{x"), ch, 0, victim, TO_CHAR);
            oldact(_("{r$c1 слегка оглушает СЕБЯ ударом в голову!{x"), ch, 0, victim, TO_NOTVICT);
        }
    } else if (diceroll < (chance / 2) && !IS_AFFECTED(victim, AFF_STUN)) {
        if (ch != victim) {

            if(IS_AFFECTED(victim, AFF_WEAK_STUN)){
                REMOVE_BIT(victim->affected_by,AFF_WEAK_STUN);
            }

            SET_BIT(victim->affected_by, AFF_STUN);

            oldact(_("{rМощной серией ударов в голову ты сильно оглушаешь $C4!{x"), ch, 0, victim, TO_CHAR);
            oldact(_("{r$c1 сильно оглушает тебя мощной серией ударов в голову!{x"), ch, 0, victim, TO_VICT);
            oldact(_("{r$c1 оглушает $C4 мощной серией ударов в голову!{x"), ch, 0, victim, TO_NOTVICT);
        }
    }

    gsn_mastering_pound->improve(ch, true, victim);
}

void UndefinedOneHit::damApplyMasterHand()
{
    Debug d(ch, "debug_mpound", "mpound");
    int diceroll, skill;
    float dam_bonus, stat_mod, level_mod;
    Affect af;

    d.log(dam, "orig damage");

    skill = gsn_mastering_pound->getEffective(ch);
    dam_bonus = 0;
    diceroll = number_percent();

    //////////////// BASE MODIFIERS //////////////// TODO: add this to XML
    stat_mod = 0.01;
    level_mod = 0.01;

    if (wield)
        return;

    if (diceroll > skill)
        return;

    //////////////// SUCCESS: CALCULATING EFFECT ////////////////

    dam_bonus += (ch->getCurrStat(STAT_STR) - victim->getCurrStat(STAT_CON)) * stat_mod * 100;
    d.log(dam_bonus, "stats");
    dam_bonus += (skill_level(*gsn_mastering_pound, ch) - victim->getModifyLevel()) * level_mod * 100;
    dam_bonus += skill_level(*gsn_mastering_pound, ch) / 10;
    d.log(dam_bonus, "lvl");
    dam_bonus = (int)URANGE(1, (int)dam_bonus, 20);
    d.log(dam_bonus, "final");

    int bonus_dice = dice(dam_bonus, 10) * skill / 100;
    d.log(bonus_dice, "damage bonus");
    dam += bonus_dice;

    int old_bonus_dice = dice( 3 + ch->getModifyLevel() / 10, 10 ) * skill / 100;
    d.log(old_bonus_dice, "{yold damage bonus{x");
}

/*
 * A subclass whose plain blows of some damage type are weak: blow_pct on its
 * fight/subclasses.json record, damage type -> percent of the damage kept. The
 * fencer slashes at half strength whatever the blade, riposte and lunge are skill
 * hits and never come here. The last multiplier, so it takes in the damroll too.
 */
void UndefinedOneHit::damApplySubclass( )
{
    const Json::Value &blows = subclass_rules( ch )["blow_pct"];
    if (!blows.isObject( ))
        return;

    const Json::Value &pct = blows[damage_table.name( dam_type )];
    if (pct.isInt( ))
        dam = dam * pct.asInt( ) / 100;
}

void UndefinedOneHit::damApplyReligion()
{
    // Cradya followers get more damage from their pets, clan pets excluded.
    // x1.6 lands the mark in the 4.5-5.5 M band with a tier 7 rat pup.
    if (ch->is_npc() 
            && ch->leader 
            && ch->leader->getReligion() == god_cradya
            && get_eq_char(ch->leader, wear_tattoo) != 0)
    {
        if (!area_is_clan(ch->getNPC()->pIndexData->area)) {         
            dam = dam * 160 / 100;
        }
        return;
    }

    // Phobos and Deimos followers work well together.
    if (get_eq_char(ch, wear_tattoo) != 0) {
        for (Character *rch = ch->in_room->people; rch; rch = rch->next_in_room) {
            if (rch == ch)
                continue;
            if (!is_same_group(ch, rch))
                continue;
            if (get_eq_char(rch, wear_tattoo) == 0)
                continue;

            if ((ch->getReligion() == god_deimos && rch->getReligion() == god_phobos)
                || (ch->getReligion() == god_phobos && rch->getReligion() == god_deimos))
            {           
                if (chance(1)) {
                    ch->recho(rch, _("%^C1 и %C1 наводят {Rстрах и ужас{x на противников, нанося дополнительный урон!"), ch, rch);
                    ch->pecho(_("Ты и %C1 наводите {Rстрах и ужас{x на противников, нанося дополнительный урон!"), rch);
                    rch->pecho(_("Ты и %C1 наводите {Rстрах и ужас{x на противников, нанося дополнительный урон!"), ch);
                }

                dam = dam * 110 / 100;
                return;
            }
        }
    }
}

/*----------------------------------------------------------------------------
 * Destroy equipment, shield, weapon 
 *---------------------------------------------------------------------------*/
void UndefinedOneHit::damEffectDestroyEquipment( )
{
    Object *destroy = NULL, *obj;
    int count = 0;
    int chances;
    
    if (!wield || victim->is_npc( ) || ch == victim)
        return;

    if (!chance( 6 ))
        return;

    for (obj = victim->carrying; obj; obj = obj->next_content) 
        if (chance( obj->wear_loc->getDestroyChance( ) ))
            if (canDestroy( obj ))
                if (number_range( 0, count++ ) == 0) 
                    destroy = obj;

    if (!destroy)
        return;
        
    chances = getDestroyChance( destroy );

    if (number_percent( ) < chances && chances > 50)
        damage_to_obj( ch, wield, destroy, chances / 5 );
}

bool UndefinedOneHit::canDestroy( Object *obj )
{
    if (chance( 11 ))
        return false;
    if (ch->getModifyLevel( ) < victim->getModifyLevel( ) - 10)
        return false;
    if (obj->pIndexData->limit != -1)
        return false;
    if (number_percent( ) > skill)
        return false;
    if (material_is_flagged( obj, MAT_INDESTR ))
        return false;
    return true;
}


int UndefinedOneHit::getDestroyChance( Object *destroy )
{
    int chance;
    
    if (!wield)
        return 0;

    if (material_is_typed( wield, MAT_METAL )) {
        chance = 35;

        if (material_is_flagged( wield, MAT_TOUGH ))
            chance += 15;

        if (material_is_typed( destroy, MAT_METAL ))  
            chance -= 20;
        else
            chance += 35; 
    }
    else {
        chance = 25;

        if (material_is_typed( destroy, MAT_METAL ))  
            chance -= 20;
    }

    chance += (ch->getModifyLevel( ) - victim->getModifyLevel( )) / 5;
    chance += (wield->level - destroy->level) / 2;

    if (weapon_sharp_now(wield))
        chance += 20;

    if (weapon_sn == gsn_axe) 
        chance += 20;
        
    if (IS_OBJ_STAT( destroy, ITEM_BLESS)) 
        chance -= 10;
    if (IS_OBJ_STAT( destroy, ITEM_MAGIC)) 
        chance -= 20;
        
    chance += skill - 85 ;
    chance += ch->getCurrStat(STAT_STR);
    return chance;
}

void UndefinedOneHit::destroyShield( )
{
    Object *shield;
    int chances;
    
    if (!wield || victim->is_npc( ) || ch == victim)
        return;

    if (!chance( 6 ))
        return;
        
    if (!( shield = wear_shield->find( victim ) ))
        return;

    if (!canDestroy( shield ))
        return;

    chances = getDestroyChance( shield );

    if (number_percent( ) < chances && chances > 20)
        damage_to_obj( ch, wield, shield, chances / 4 );
}

void UndefinedOneHit::destroyWeapon( )
{
    Object *weapon;
    int chances;
    
    if (!wield || victim->is_npc( ) || ch == victim)
        return;

    if (!chance( 6 ))
        return;
        
    if (!( weapon = wear_wield->find( victim ) ))
        return;

    if (!canDestroy( weapon ))
        return;

    chances = getDestroyChance( weapon );

    if (number_percent( ) < chances / 2 && chances > 20)
        damage_to_obj( ch, wield, weapon, chances / 4 );
}
