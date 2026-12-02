/* $Id: class_vampire.cpp,v 1.1.2.25.6.15 2010-09-01 21:20:44 rufina Exp $
 * 
 * ruffina, 2004
 * some commands remained from DreamLand 2.0
 */
#include "class_vampire.h"

#include "skill.h"
#include "spelltemplate.h"
#include "skillcommandtemplate.h"
#include "skillmanager.h"
#include "commandtemplate.h"

#include "affect.h"
#include "pcharacter.h"
#include "room.h"
#include "roomutils.h"
#include "npcharacter.h"
#include "desire.h"
#include "object.h"


#include "movetypes.h"
#include "directions.h"
#include "terrains.h"
#include "move_utils.h"
#include "doors.h"

#include "save.h"
#include "magic.h"
#include "fight.h"
#include "occupations.h"
#include "onehit.h"
#include "onehit_weapon.h"
#include "damage_impl.h"
#include "vnum.h"
#include "tohit.h"
#include "merc.h"
#include "loadsave.h"
#include "act.h"
#include "interp.h"
#include "def.h"
#include "skill_utils.h"
#include "l10n.h"
#include "skill_sound.h"
#include "fenia_utils.h"
#include "logstream.h"

DESIRE(bloodlust);
GSN(bloodlet);
GSN(corruption);
GSN(grave);
GSN(vampiric_bite);

#define ROOM_VNUM_GRAVE         5

/*----------------------------------------------------------------------------
 * Vampiric Bite 
 *---------------------------------------------------------------------------*/
class VampiricBiteOneHit: public OneHit, public SkillDamage {
public:
    VampiricBiteOneHit( Character *ch, Character *victim );
    
    virtual void init( );
    virtual void calcTHAC0( );
    virtual double hitrollEff( ) const;
    virtual void calcDamage( );
    void damBase( );
    virtual void postDamageEffects( );

protected:
    virtual bool mprog_immune();    
};

VampiricBiteOneHit::VampiricBiteOneHit( Character *ch, Character *victim )
            : Damage( ch, victim, 0, 0 ), OneHit( ch, victim ),
              SkillDamage( ch, victim, gsn_vampiric_bite, 0, 0, DAMF_WEAPON )
{
}

bool VampiricBiteOneHit::mprog_immune()
{
    return SkillDamage::mprog_immune();
}

void VampiricBiteOneHit::init( )
{
    dam_type = IS_BLOODLESS( victim ) ? DAM_PIERCE : DAM_NEGATIVE;
    skill = 20 + gsn_vampiric_bite->getEffective( ch );
}

void VampiricBiteOneHit::damBase( )
{
    int ave, level = skill_level(*gsn_vampiric_bite, ch);
    
         if (level >= 100) ave = level - 27; // as Tier 1 weapons, sigma distribution TODO: refactor
    else if (level >= 90)  ave = level - 18;
    else if (level >= 80)  ave = level - 12;
    else if (level >= 70)  ave = level - 5;
    else if (level >= 60)  ave = level - 1;
    else if (level >= 50)  ave = level + 3;
    else if (level >= 45)  ave = level + 4;
    else if (level >= 40)  ave = level + 9;
    else if (level >= 30)  ave = level + 10;
    else if (level >= 20)  ave = level + 11;
    else                   ave = level + 9;;
    
    dam = ave * skill / 100;                   // as weapon with skill bonus

    if (number_percent( ) <= skill / 8)        // as sharpness
        dam = 2 * dam + (dam * 2 * number_percent( ) / 100); 

    if (IS_BLOODLESS(victim)) {
        dam = dam/2;
    }
}


void VampiricBiteOneHit::calcDamage( )
{
    damBase( ); 
    damapply_class(ch, dam);

    int slevel = skill_level(*gsn_vampiric_bite, ch);    
    dam = ( slevel / 15 + 1 ) * dam + slevel;

    damApplyDamroll( );
    
    OneHit::calcDamage( );
}

double VampiricBiteOneHit::hitrollEff( ) const
{
    return to_hit_skill_eff( OneHit::hitrollEff( ), 20, gsn_vampiric_bite->getEffective( ch ) );
}

void VampiricBiteOneHit::calcTHAC0( )
{
    thacBase( );
    thacApplyHitroll( );
    thacApplySkill( );
    thac0 -= 10 * (100 - gsn_vampiric_bite->getEffective( ch ));
}

/*
 * A vampire is about to heal on victim's blood. The Fenia global trigger
 * onBloodDrink (dreamland_fenia global/onBloodDrink: alcohol in the blood)
 * may take the feeding over: true means the blood does not heal. The handler
 * can kill the vampire: fDead is set then, and the vampire must not be touched.
 */
static bool blood_drink_trigger( Character *ch, Character *victim, bool &fDead )
{
    fDead = false;

    try {
        return gprog_nocatch( "onBloodDrink", "CC", ch, victim );
    }
    catch (const VictimDeathException &) {
        fDead = true;
        return true;
    }
    catch (const ::Exception &e) {
        LogStream::sendError( ) << "onBloodDrink: " << e.what( ) << endl;
        return false;
    }
}

void VampiricBiteOneHit::postDamageEffects( )
{

    if(!IS_BLOODLESS (victim)){

    bool fDead;
    if (blood_drink_trigger( ch, victim, fDead )) {
        if (fDead)
            throw VictimDeathException( );
    }
    else {
        // vampiric bite gives hp/mana to ch from victim
        int hit_ga, mana_ga;

        if ( !IS_COLD_BLOODED( victim ) ) {
            hit_ga = min( (orig_dam / 2 ), (int)victim->max_hit );
            mana_ga = min( (orig_dam / 2 ), (int)victim->max_mana );
        ch->pecho(_("Твое здоровье и энергия восполняются, когда ты высасываешь кровь из противника."));
        }
        else {
            hit_ga = min( (orig_dam / 10 ), (int)victim->max_hit );
            mana_ga = min( (orig_dam / 10 ), (int)victim->max_mana );
        ch->pecho(_("Ты с отвращением высасываешь кровь, {cхолодную{x как сердца разработчиков."));
        }

        ch->hit   += hit_ga;
        ch->hit   =  min( ch->hit , ch->max_hit);
        ch->mana  += mana_ga;
        ch->mana  =  min( ch->mana , ch->max_mana);
        update_pos( ch );
    }

    // corrupt victim
    Affect af;
    int level = skill_level(*gsn_vampiric_bite, ch);
    if ( (level > number_percent()) && (!IS_AFFECTED(victim,AFF_CORRUPTION)) ) {
        af.bitvector.setTable(&affect_flags);
        af.sources.add(ch);
        af.type      = gsn_corruption;
        af.level     = level;
        af.duration  = level / 10;
        af.location = APPLY_HITROLL;
        af.modifier  = - (level / 10);
        af.bitvector.setValue(AFF_CORRUPTION);
        affect_join( victim, &af );
        achievement( ch, "rotten_bite" );

        oldact_p(_("Ты вскрикиваешь от боли, когда рана от клыков $c2 начинает гнить!"), ch, 0, victim, TO_VICT, POS_DEAD);
        oldact(_("Рана от твоих клыков на шее $C2 начинает гноиться."), ch, 0, victim, TO_CHAR);
    }
    }

    else{
       ch->pecho(_("Ты не ощущаешь ни капли крови в этом существе. Брррр...")); 
    }
}


/*
    * 'earthquake' open graves
    * get_char_room: digged are invis for each other
    * act_p: digged cannot see each other's actions
    * do_say, do_yell, do_shout: nobody hears
    * do_wake==do_rest for digged
    * char_from_room, damage, commands with SKILL_NODIG: remove DIGGED flags 
    * digged are 'nogate', but can be summoned
    * light in room doesnt hurt
    * 'eyes of intrigue/tiger' doesnt work
*/

/*
 * 'grave' skill command
 */

SKILL_RUNP( grave )
{
    Object *grave;
    int chance;
    Room *room = ch->in_room;

    chance = gsn_grave->getEffective( ch );

   
    if (RoomUtils::isWater( room )) {
        ch->pecho(_("Ты же не хочешь промокнуть?"));
        return;
    }

    if (room->getSectorType() == SECT_AIR) {
        ch->pecho(_("Копать в воздухе? И как ты себе это представляешь?"));
        return;
    }

    if (room->getSectorType() == SECT_CITY) {
        ch->pecho(_("Здесь слишком твердая почва."));
        return;
    }
    
    if (room->getSectorType() == SECT_INSIDE || IS_SET(room->room_flags, ROOM_PRIVATE|ROOM_SOLITARY|ROOM_LAW|ROOM_SAFE))
    {
        ch->pecho(_("Здесь неподходящее место для копания могилы."));
        return;
    }
    
    if (get_obj_room_vnum( room, OBJ_VNUM_GRAVE )) {
        ch->pecho(_("Упс, похоже, этот участок уже занял твой коллега."));
        return;
    }

    if (IS_VIOLENT( ch )) {
        oldact_p(_("Ты слишком возбужде$gно|н|на, чтобы копать."), ch, 0, 0, TO_CHAR, POS_STANDING);
        return;
    }

    if (number_percent( ) > chance) {
        oldact(_("$c1 предпринимает попытку закопать себя."), ch, 0, 0, TO_ROOM);
        oldact(_("Ты старательно ковыряешься в земле, но ничего не выходит."), ch, 0, 0, TO_CHAR);
        gsn_grave->improve( ch, false );
        return;
    }

    oldact(_("$c1 выкапывает себе могилку и устраивается в ней со всеми удобствами."), ch, 0, 0, TO_ROOM);
    oldact(_("Ты выкапываешь себе могилку и устраиваешься в ней со всеми удобствами."), ch, 0, 0, TO_CHAR);
    skill_sound( ch, 0, "skill/dig", true );
    gsn_grave->improve( ch, true );

    if (number_percent( ) < 2) {
        oldact(_("Откуда-то сверху раздается громовой голос: \"ЛОПАТУ ВЕРНИ!\""), ch, 0, 0, TO_ALL);
        achievement( ch, "return_the_shovel" );
    }
    
    ch->dismount( );
    char_from_room( ch );
    char_to_room( ch, get_room_instance( ROOM_VNUM_GRAVE ) );
    ch->was_in_room = room;
    SET_BIT(ch->act, PLR_DIGGED);
    ch->position = POS_RESTING;
    
    grave = create_object( get_obj_index( OBJ_VNUM_GRAVE ), ch->getRealLevel( ) );
    grave->setOwner( ch->getNameC() );
    obj_to_room( grave, room );
}


/*
 * 'vampiric bite' skill command: checks and the success roll live in
 * dreamland_fenia/skillcommand/vampiric bite/run, which calls the apply below.
 */
SKILL_DECL(bite);


/*
 * 'vampiric bite' apply: the draining hit. The Fenia 'run' calls it once the
 * bite has landed and the vampire's hunger chose the hit over a sip (the sip is
 * Fenia, utils/vampire). The hit math stays here because Fenia has no one-hit
 * with this THAC0 and damage table.
 */
SKILL_APPLY( bite )
{
    try {
        VampiricBiteOneHit vb( ch, victim );
        vb.hit( );
    }
    catch (const VictimDeathException &) {
    }

    return true;
}


/*
 * 'bloodlet' skill command
 */

SKILL_RUNP( bloodlet )
{
    Affect af;
    int dam;
    int chance = gsn_bloodlet->getEffective( ch );
    
    if (ch->isAffected(gsn_bloodlet )) {
        ch->pecho(_("У тебя еще не зажили старые раны."));
        return;
    }
    
    if (IS_VAMPIRE( ch )) {
        ch->pecho(_("Сначала детрансформируйся. Кровь упыря тебя не возбудит."));
        return;
    }

    dam = ch->getModifyLevel( );
    
    if (number_percent( ) < chance) {
        oldact(_("Ты перерезаешь себе вены.\r\nВид собственной {Rкрови{x возбуждает тебя!"), ch, 0, 0, TO_CHAR);
        oldact(_("$c1 разрезает свою руку и жадно смотрит на капающую кровь."), ch, 0, 0, TO_ROOM);
        ch->getPC( )->desires[desire_bloodlust] = 0;
        gsn_bloodlet->improve( ch, true );

    } else {
        oldact(_("Упс! Кажется, ты потеря$gло|л|ла СЛИШКОМ много крови!"), ch, 0, 0, TO_CHAR);
        oldact(_("$c1 слишком сильно ранит свою руку и не может остановить кровь."), ch, 0, 0, TO_ROOM);
        ch->getPC( )->desires[desire_bloodlust] = -6;
        dam *= 2;
        gsn_bloodlet->improve( ch, false );
    }

    rawdamage(ch, ch, DAM_OTHER, dam, true, "vampire");
    
    postaffect_to_char( ch, gsn_bloodlet, 5 );
}
