/* $Id$
 *
 * ruffina, 2004
 */

#include "save.h"
#include "fread_utils.h"
#include "loadsave.h"
#include "dlfile.h"
#include "dlfileop.h"
#include "commonattributes.h"
#include "xmlkillingattribute.h"
#include "alignment.h"
#include "logstream.h"
#include "profiler.h"
#include "dreamland.h"
#include "pcrace.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "pcharactermanager.h"
#include "object.h"
#include "wearlocation.h"
#include "affect.h"
#include "skillreference.h"
#include "spell.h"
#include "room.h"
#include "tohit.h"

#include "merc.h"

#include "vnum.h"
#include "def.h"

WEARLOC(none);

GSN(sanctuary);
GSN(stardust);
GSN(spell_resistance);
GSN(magic_resistance);
GSN(dispel_affects);
GSN(dispel_magic);
GSN(bat_sworm);
GSN(bat_swarm);
GSN(manacles);
GSN(jail);
GSN(ground_strike);
GSN(critical_strike);
GSN(dominate);
GSN(control_animal);
GSN(harm);
GSN(heal);
GSN(cause_light);
GSN(cause_serious);
GSN(cause_critical);
GSN(cure_light);
GSN(cure_serious);
GSN(cure_critical);
GSN(unholy_word);
GSN(holy_word);
GSN(heat_metal);
GSN(heating);
GSN(lightning_shield);
GSN(lightning_ward);
GSN(prayer);
GSN(liturgy);
GSN(etheral_fist);
GSN(ethereal_fist);
GSN(magnetic_trust);
GSN(magnetic_thrust);
GSN(sulfurus_spray);
GSN(sulfuric_spray);
GSN(power_word_stun);
GSN(paralysis);
GSN(know_persone);
GSN(personal_id);
GSN(riding);
GSN(cavalry);
GSN(tame);
GSN(soothe);
GSN(digging);
GSN(grave);
GSN(throw);
GSN(grab);
GSN(make_shield);
GSN(broom_ritual);
GSN(mysterious_dream);
GSN(narcotic_mist);
GSN(create_spring);
GSN(spring);
GSN(weapon_morph);
GSN(compound);
GSN(enchant_sword);
GSN(temper);
GSN(explode);
GSN(tameshigiri);
GSN(counter);
GSN(iaido);
GSN(riposte);

static void skill_exchange( PCharacter *ch, SkillReference &skill1, SkillReference &skill2 )
{
    int &learn1 = ch->getSkillData( skill1 ).learned;
    int &learn2 = ch->getSkillData( skill2 ).learned;
    
    if (learn1 > 1 && !skill1->visible( ch ) && skill2->visible( ch )) {
        learn2 = learn1;
        learn1 = 1;
    }
}

static void skill_merge(
    PCharacter *ch, 
    SkillReference &target, 
    SkillReference &sk1, SkillReference &sk2, SkillReference &sk3)
{
    int &l0 = ch->getSkillData(target).learned;
    int &l1 = ch->getSkillData(sk1).learned;
    int &l2 = ch->getSkillData(sk2).learned;
    int &l3 = ch->getSkillData(sk3).learned;

    if (target->visible(ch)) {
        int old_value = l0;
        int new_value = max(
                max(l0, l1),
                max(l2, l3)
        );

        if (new_value > old_value) { 
            l0 = new_value;
            notice("Fixing skills for %s: skill %s set to %d (best of %d, %d, %d, %d)",
                ch->getName().c_str(), target->getName().c_str(), l0,
                old_value, l0, l1, l2, l3);
        }
    }

    l1 = 1;
    l2 = 1;
    l3 = 1;
}

static void update_exp( PCharacter *ch ) 
{
    int exp_tonl = ch->getExpToLevel( );
    int exp_perlvl = ch->getExpPerLevel( );
    
    if (exp_tonl < 0) {
        notice("Fixing exp for %s: exp_tonl=%d exp_perlvl=%d exp=%d", 
                ch->getName( ).c_str( ), exp_tonl, exp_perlvl, ch->exp);
        ch->exp = exp_perlvl;
    }
}    

static void update_stats( PCharacter *ch )
{
    int i, max_stat;

    for (i = 0; i < stat_table.size; i++) {        
        max_stat = ch->getMaxTrain( i );

        if (ch->perm_stat[i] > max_stat) {
            int diff = ch->perm_stat[i] - max_stat;
            notice("Fixing stats for %s: %s %d -> %d",
                ch->getName().c_str(), stat_table.name(i).c_str(), ch->perm_stat[i], max_stat);

            ch->train += diff;
            ch->perm_stat[i] = max_stat;
        }
    }
}

/** Move old mob kill statistics to the new fields */
static void update_killed(PCharacter *pc)
{
    // Work with PCharacterMemory attributes rather than pc ones,
    // because any attr we set on the pc will be overriden by PCharacterMemory attribtes
    // during PCharacterManager::update() call from nanny.
    PCMemoryInterface *mem = PCharacterManager::find(pc->getName());
    auto killingAttr = mem->getAttributes().getAttr<XMLKillingAttribute>("killed");
    int myAlign = ALIGN_NUMBER(pc->alignment);

    if (pc->has_killed > 0) {
        // Opposite align
        int oppAlign = myAlign == N_ALIGN_EVIL ? N_ALIGN_GOOD : N_ALIGN_EVIL;
        killingAttr->align[oppAlign] = pc->has_killed;
        notice("Converted %d has_killed for player %s", pc->has_killed.getValue(), pc->getNameC());
        pc->has_killed = 0;
    }

    if (pc->anti_killed) {
        // Same align
        killingAttr->align[myAlign] = pc->anti_killed;
        notice("Converted %d anti_killed for player %s", pc->anti_killed.getValue(), pc->getNameC());
        pc->anti_killed = 0;
    }
}

static void clear_fenia_skills( PCharacter *ch )
{
    PCSkills &skills = ch->getSkills();
    PCSkills::iterator s;
    
    for (s = skills.begin(); s != skills.end(); s++) {
        if (s->origin == SKILL_FENIA)
            s->clear();
        s->feniaFloor = 0;
    }
}

void PCharacter::updateSkills( )
{
    for (int sn = 0; sn < SkillManager::getThis( )->size( ); sn++) {
        Skill *skill = SkillManager::getThis( )->find( sn );
        PCSkillData &data = getSkillData(sn);

        // Ensure skill learned percentage is always within limits.
        if (skill->visible( this )) {
            int &percent = data.learned;

            percent = std::max( 1, percent );

            if (skill->getCategory( ) == SKILL_CAT_LANGUAGE) {
                // Language::getLearned adds worn +learned gear: taking the max
                // with it baked the bonus into the stored value at every login.
                // Clamp to the race maximum instead, which also heals values
                // that ratchet already inflated.
                if (!is_immortal( ))
                    percent = std::min( percent, std::max( 1, skill->getMaximum( this ) ) );
            }
            else
                percent = std::max( skill->getLearned( this ), percent );
        }

        // For historical 'temporary' skills, set up proper skill origin value.
        if (data.temporary) {
            data.temporary = false;
            data.origin.setValue(SKILL_DREAM);
        }
    }
}                        

// Defined in plug-ins/loadsave/creation.cpp. Installs/strips perma-affects
// granted by the player's learned passive skills (perception -> detect trap).
void passive_refresh( Character *ch, bool verbose );

/*-------------------------------------------------------------------------
 *  work with profiles
 *------------------------------------------------------------------------*/

// A negative room spell (narcotic mist, cursed lands) leaves on its caster
// only the recast cooldown, of the spell's own type. That is not a debuff:
// it must run out offline like any other timer.
static bool affect_is_frozen_debuff( Affect *paf )
{
    if (paf->type == gsn_manacles || paf->type == gsn_jail)
        return true;

    if ((int)paf->type < 0 || !paf->type->isNegative( ))
        return false;

    Spell::Pointer spell = paf->type->getSpell( );
    return !spell || !spell->targetIsRoom( );
}

// Affect durations count ticks (one tick is a minute). An expired affect is left
// at 0: the first tick after login removes it through the usual onRemove path.
// Debuffs on a character stay frozen, so quitting does not wait out a curse,
// the ruler manacles or a jail term (onUpdate damage is not replayed either).
static void affects_charge_offline_time( AffectList &affects, long minutes, bool keepDebuffs )
{
    for (auto &paf: affects) {
        if (paf->duration <= 0)
            continue;

        if (keepDebuffs && affect_is_frozen_debuff( paf ))
            continue;

        paf->duration = max( 0L, paf->duration - minutes );
    }
}

// obj_update only ticks objects in the world, so item timers and enchantments froze
// while the owner was offline. Charge the offline minutes on load so they run on
// real time, like limited items do. An expired item is left at 1 minute: it
// crumbles on the first tick after login, with the usual message.
static void obj_charge_offline_time( Object *list, long minutes )
{
    for (Object *obj = list; obj; obj = obj->next_content) {
        if (obj->timer > 0)
            obj->timer = max( 1L, obj->timer - minutes );

        affects_charge_offline_time( obj->affected, minutes, false );
        obj_charge_offline_time( obj->contains, minutes );
    }
}

bool PCharacter::load( )
{
    static const char * METHOD = "PCharacter::load( )";
//    ProfilerBlock be(METHOD);
    
    DLFileRead profile( dreamland->getPlayerDir( ), 
                        getName( ).toLower( ), 
                        PCharacterManager::ext );

    if (!profile.open( )) {
        LogStream::sendError( ) << METHOD << " bad profile for " << getName( ) << endl;
        return false;
    }

    FILE *fp = profile.getFP( );
    
    for (int iNest = 0; iNest < MAX_NEST; iNest++ )
        rgObjNest[iNest] = 0;

    // Put player to a room, so that onEquip mobprog that send messages or spellbane won't crash
    char_to_room(this, get_room_instance(ROOM_VNUM_LIMBO));

    // The pet is the last section before #END: every object after it is
    // what the pet wears (fwrite_pet).
    bool petRead = false, petKept = true;
   
    for ( ; ; ) {
        char letter;
        char *word;

        letter = fread_letter( fp );
        if ( letter == '*' ) {
            fread_to_eol( fp );
            continue;
        }

        if ( letter != '#' ) {
            LogStream::sendError( ) 
                << METHOD <<  ": found [" << letter << "], not #" << endl;
            break;
        }

        word = fread_word( fp );
        if ( !strcmp( word, "PLAYER" ) ) {
            PCharacterManager::load( this );
            fread_char( this, fp );
        }
        else if ( !strcmp( word, "OBJECT" ) || !strcmp( word, "O" ) ) {
            if (petRead && pet)
                fread_obj( pet, NULL, fp );
            else
                fread_obj( this, NULL, fp );
        }
        else if ( !strcmp( word, "PET"    ) ) {
            petKept = fread_pet( this, fp );
            petRead = true;
        }
        else if ( !strcmp( word, "MLT"    ) ) fread_mlt  ( this, fp );
        else if ( !strcmp( word, "END"    ) ) break;
        else
        {
            LogStream::sendError( ) 
                << METHOD << ": bad section " << word << endl;
            break;
        }
    }

    // Numbers re-derived from the prototype hold nothing the pet wore, so
    // its gear goes to the owner's pack, unworn and marked: the login trigger
    // (Fenia global/onConnect/petreconfig) tries to put it back on the pet
    // for real, and says so when it no longer fits. In the owner's pack the
    // collar is saved whatever happens before that.
    if (pet && !petKept) {
        Object *obj, *obj_next;
        for (obj = pet->carrying; obj != 0; obj = obj_next) {
            obj_next = obj->next_content;
            obj->wear_loc.assign( wear_none );
            obj_from_char( obj );
            obj_to_char( obj, this );
            obj->setProperty( "petGear", "1" );
        }
    }

    // lastAccessTime is stamped on every save, so this is the time since the profile was written.
    time_t lastSave = getLastAccessTime( ).getTime( );
    if (lastSave > 0) {
        long minutes = (dreamland->getCurrentTime( ) - lastSave) / Date::SECOND_IN_MINUTE;
        if (minutes > 0) {
            obj_charge_offline_time( carrying, minutes );
            affects_charge_offline_time( affected, minutes, true );

            if (pet) {
                affects_charge_offline_time( pet->affected, minutes, true );
                obj_charge_offline_time( pet->carrying, minutes );
            }
        }
    }

    if (!get_room_instance( start_room )) {
        if (is_immortal( ))
            start_room = ROOM_VNUM_CHAT;
        else
            start_room = ROOM_VNUM_TEMPLE;
    }
                
    /* now restore the character to his/her true condition */
    mod_stat.clear( );
    mod_skills.clear();
    mod_skill_groups.clear();
    mod_skill_all = 0;
    mod_level_all = 0;
    mod_level_spell = 0;
    mod_level_skills.clear();
    mod_level_groups.clear();
    max_hit         = perm_hit;
    max_mana        = perm_mana;
    max_move        = perm_move;
    armor.clear( );
    armor.fill( 100 );
    hitroll                = 0;
    damroll                = 0;
    saving_throw        = 0;

    size        = getRace( )->getSize( );
    detection   = getRace( )->getDet( );
    affected_by = getRace( )->getAff( );
    imm_flags   = getRace( )->getImm( );
    res_flags   = getRace( )->getRes( );
    vuln_flags  = getRace( )->getVuln( );
    form        = getRace( )->getForm() ;
    parts       = getRace( )->getParts( );
    wearloc.set(getRace()->getWearloc());

    LogStream::sendNotice( ) << getName( ) << " has race " << getRace( )->getName( ) << " and level " << getLevel( ) << endl;

    clear_fenia_skills( this );
    
    /* Now add back spell effects. */
    for (auto &af: affected)
        affect_modify( this, af, true );
    
    /* Now start adding back the effects from items. Some of the items may add their own affects via onEquip progs,
     * so it's important to execute these two loops in this particular order, to avoid calling affect_modify twice.
     */
    for (Object *obj = carrying; obj != 0; obj = obj->next_content) 
        obj->wear_loc->reset( obj );

    recalc_armor_if_stale( this );

    position = (position == POS_FIGHTING ? POS_STANDING: position);
    REMOVE_BIT(act, PLR_NO_EXP|PLR_DIGGED); 
    update_stats(this);
    updateSkills( );
    update_exp( this );
    update_killed(this);

    /* fix renamed skills */
    skill_exchange( this, gsn_sanctuary, gsn_stardust );
    skill_exchange( this, gsn_magic_resistance, gsn_spell_resistance );
    skill_exchange( this, gsn_dispel_magic, gsn_dispel_affects );
    skill_exchange( this, gsn_bat_sworm, gsn_bat_swarm );
    skill_exchange( this, gsn_ground_strike, gsn_critical_strike );
    skill_exchange( this, gsn_control_animal, gsn_dominate );
    skill_exchange( this, gsn_unholy_word, gsn_holy_word );
    skill_exchange( this, gsn_heat_metal, gsn_heating );
    skill_exchange( this, gsn_lightning_shield, gsn_lightning_ward);
    skill_exchange( this, gsn_prayer, gsn_liturgy);
    skill_exchange( this, gsn_etheral_fist, gsn_ethereal_fist);
    skill_exchange( this, gsn_magnetic_trust, gsn_magnetic_thrust);
    skill_exchange( this, gsn_sulfurus_spray, gsn_sulfuric_spray);
    skill_exchange( this, gsn_power_word_stun, gsn_paralysis);
    skill_exchange( this, gsn_know_persone, gsn_personal_id);
    skill_exchange( this, gsn_riding, gsn_cavalry);
    skill_exchange( this, gsn_tame, gsn_soothe);
    skill_exchange( this, gsn_digging, gsn_grave);
    skill_exchange( this, gsn_throw, gsn_grab);
    skill_exchange( this, gsn_make_shield, gsn_broom_ritual);
    skill_exchange( this, gsn_mysterious_dream, gsn_narcotic_mist);
    skill_exchange( this, gsn_create_spring, gsn_spring);
    skill_exchange( this, gsn_weapon_morph, gsn_compound);
    skill_exchange( this, gsn_enchant_sword, gsn_temper);
    skill_exchange( this, gsn_explode, gsn_tameshigiri);
    skill_exchange( this, gsn_counter, gsn_iaido);
    // A fencer's counter turns into riposte (subclass ban/gain, GenericSkill).
    skill_exchange( this, gsn_counter, gsn_riposte);

    skill_merge(this, gsn_harm, gsn_cause_critical, gsn_cause_light, gsn_cause_critical);
    skill_merge(this, gsn_heal, gsn_cure_critical, gsn_cure_light, gsn_cure_critical);

    // Install passive-skill perma-affects at login instead of waiting a tick.
    // Silent: the isAffected guard in each onRefresh makes this a no-op for a
    // grant already restored from the pfile, so no flavor line on every login.
    passive_refresh( this, false );

    // Move player out of the room, to be placed to the start room correctly further down the way.
    char_from_room(this);
    return true;
}

void PCharacter::save( )
{
    static const char * METHOD = " PCharacter::save()";
    ProfilerBlock profiler(getName() + METHOD, 100);

    // Synthetic API actors (/api/exec, /api/sandbox) must never leave a pfile.
    if (getAttributes( ).isAvailable( "nosave" ))
        return;

    DLFileWrite tmpfile( dreamland->getBasePath( ), dreamland->getTempFile( ) );

    if (!tmpfile.open( )) {
        LogStream::sendError( ) << getName() << METHOD << " bad tmp file" << endl;
        return;
    }

    FILE *fp = tmpfile.getFP( );

    fwrite_char( this, fp );

    fwrite_obj( this, carrying, fp, 0 );

    if (pet) {
        LogStream::sendNotice() << "SAVE " << getName() << " pet " << pet->getID() << " [" << pet->pIndexData->vnum << "]" << endl;
        fwrite_pet( pet, fp );
    }

    fprintf( fp, "#END\n" );

    if (!tmpfile.close( ))
        return;
    
    DLFile profile( dreamland->getPlayerDir( ), 
                    getName( ).toLower( ), 
                    PCharacterManager::ext );

    if (!tmpfile.rename( profile )) 
        return;


    if (!in_room || IS_SET(in_room->room_flags, ROOM_NOQUIT)) 
        start_room = ROOM_VNUM_TEMPLE;
    else
        start_room = in_room->vnum;

    setLastAccessTime( );
    PCharacterManager::save( this );

    for (Character *ch = char_list; ch; ch = ch->next)
        // The pet is already written into the profile above.
        if (IS_CHARMED(ch) && ch->master == this && ch->is_npc( ) && ch != pet)
            if (ch->getNPC( )->behavior)
                ch->getNPC( )->behavior->save( );
}

