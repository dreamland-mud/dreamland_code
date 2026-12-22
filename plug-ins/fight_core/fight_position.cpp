/* $Id$
 *
 * ruffina, 2004
 */
#include <map>

#include "fight_position.h"

#include "commonattributes.h"
#include "playerattributes.h"
#include "skill.h"
#include "skillreference.h"
#include "clanreference.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "room.h"

#include "dreamland.h"
#include "wiznet.h"
#include "interp.h"
#include "loadsave.h"
#include "act.h"
#include "occupations.h"

#include "fenia_utils.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"
#include "msp.h"

GSN(cavalry);
CLAN(none);

static Character *stop_fighting_dying = 0;

void stop_fighting_death( Character *victim )
{
    stop_fighting_dying = victim;
    try {
        stop_fighting( victim, true );
    }
    catch (...) {
        stop_fighting_dying = 0;
        throw;
    }
    stop_fighting_dying = 0;
}

/*
 * Stop fights.
 */
void stop_fighting( Character *ch, bool fBoth )
{
    Character *fch;

    for( fch = char_list; fch; fch = fch->next )
    {
        if( fch == ch || ( fBoth && fch->fighting == ch ) )
        {
            bool wasFighting = fch->fighting != 0;

            fch->fighting    = 0;
            if (wasFighting)
                fch->fight_end = dreamland->getCurrentTime( );
            // A follower (charmie, pet) stays on its feet for its master; only
            // free mobs fall back to their area default, which can be sleeping.
            fch->position    = fch->is_npc() && !fch->master ? fch->getNPC()->default_pos : POS_STANDING;

            if (IS_AFFECTED(fch, AFF_SLEEP)) {
                REMOVE_BIT(fch->affected_by, AFF_SLEEP);
                affect_bit_strip(fch, &affect_flags, AFF_SLEEP);
            }

            update_pos( fch );
            
            if (!fch->is_npc()) {
                fch->getPC()->getAttributes().handleEvent(StopFightArguments(fch->getPC()));

                // Walked out of a fight on the last hit point.
                if (wasFighting && fch->hit == 1 && fch->position > POS_DEAD
                    && fch != stop_fighting_dying)
                    achievement( fch, "by_a_hair" );
            }
        }
  }
}

static bool dismount_attacked( Character *ch )
{
    if (RIDDEN(ch)) {
        if (!ch->is_npc( ))
            return true;

        if (!gsn_cavalry->available( RIDDEN(ch) )) 
            return true;

        return false;
    }

    if (MOUNTED(ch)) {
        if (!ch->mount->is_npc( ))
            return true;

        if (!gsn_cavalry->available( ch ))
            return true;

        return false;
    }

    return false;
}

void stand_up_to_fight( Character *ch )
{
    ch->position = POS_FIGHTING;

    // Whoever is on their feet is no longer using the furniture they rested on.
    // update_pos states the same rule, but it only runs on the character taking
    // damage, so nothing released the bench for the one who stood up to attack.
    ch->on = 0;
}

void stand_up_after_round( Character *victim )
{
    if (victim->fighting == 0)
        return;

    // Already up, or too badly hurt to get up at all.
    if (victim->position > POS_SITTING || victim->position <= POS_STUNNED)
        return;

    if (IS_AFFECTED(victim, AFF_SLEEP)) {
        REMOVE_BIT(victim->affected_by, AFF_SLEEP);
        affect_bit_strip(victim, &affect_flags, AFF_SLEEP);
        victim->pecho(_("Ты просыпаешься от внезапной боли."));
    }

    stand_up_to_fight( victim );
}

/*
 * MSP sound when a player enters a fight, at most once a minute: a brawl that
 * stops and restarts every round (flee, a new target) is still one fight.
 */
static std::map<long long, time_t> lastFightStart;

static bool fight_sound_due( std::map<long long, time_t> &last, Character *ch )
{
    if (ch->is_npc( ) || !ch->desc)
        return false;

    time_t &t = last[ch->getID( )];
    if (dreamland->getCurrentTime( ) - t < 60)
        return false;

    t = dreamland->getCurrentTime( );
    return true;
}

static void sound_fight_start( Character *ch )
{
    if (fight_sound_due( lastFightStart, ch ))
        msp_sound( ch, "combat/start", 100, 1, 50 );
}

/*
 * A player attacked by another player hears an alarm instead of
 * combat/start: it means a possible death with loot at stake, not another
 * mob. Its own minute is kept apart so a mob fight a moment ago can't swallow
 * it, and it stamps the combat/start minute too, so the victim's own entry
 * into the fight right after doesn't add a second cue.
 */
void sound_pk_attacked( Character *ch, Character *victim )
{
    static std::map<long long, time_t> lastPk;

    // A spirit's attack is its rider's: the victim hears the PK alarm.
    if (PCharacter *rider = mob_rider( ch ))
        ch = rider;

    if (ch == victim || ch->is_npc( ) || victim->is_npc( ))
        return;

    if (fight_sound_due( lastPk, victim )) {
        lastFightStart[victim->getID( )] = dreamland->getCurrentTime( );
        msp_sound( victim, "alert/pk", 100, 1, 80 );
    }
}

void stamp_fight_start( Character *ch )
{
    if (dreamland->getCurrentTime( ) - ch->fight_end >= FIGHT_DELAY_TIME)
        ch->fight_start = dreamland->getCurrentTime( );
}

/*
 * Start fights, configuring ch to attack victim and adjusting positions.
 */
void set_fighting( Character *ch, Character *victim, bool standUp )
{
    if (ch->fighting != 0)
        return;

    if (ch->position <= POS_INCAP)
        return;

    if (standUp && IS_AFFECTED(ch, AFF_SLEEP)) {
        REMOVE_BIT(ch->affected_by, AFF_SLEEP);
        affect_bit_strip(ch, &affect_flags, AFF_SLEEP);
    }

    if (dismount_attacked( ch ))
        interpret_raw( ch, "dismount" );

    if (dismount_attacked( victim ))
        interpret_raw( victim, "dismount" );

    if (ch->in_room == victim->in_room)
    {
        ch->fighting = victim;
        stamp_fight_start( ch );
        sound_fight_start( ch );

        if (standUp)
            stand_up_to_fight( ch );
    }
}


/*
 * Set position of a victim.
 */
void update_pos( Character *victim )
{
    if (victim->position > POS_SITTING)
        victim->on = 0;

    if ( victim->hit > 0 )
    {
        if ( victim->position <= POS_STUNNED ) {
            if(IS_AFFECTED(victim, AFF_SLEEP)) 
                victim->position = POS_SLEEPING;
            else 
                victim->position = POS_STANDING;
        }

        return;
    }

    if ( victim->is_npc() && victim->hit < 1 )
    {
        victim->position = POS_DEAD;
        return;
    }

    if ( victim->hit <= -11 )
    {
        victim->position = POS_DEAD;
        return;
    }

    if ( victim->hit <= -6 )
        victim->position = POS_MORTAL;
    else
    if ( victim->hit <= -3 )
        victim->position = POS_INCAP;
    else
        victim->position = POS_STUNNED;

    return;
}


void set_violent( Character *ch, Character *victim, bool fAlways )
{
    ostringstream buf;

    // A spirit's attack makes its rider violent, as their own would.
    if (PCharacter *rider = mob_rider( ch ))
        ch = rider;

    if (ch == victim || ch->is_npc( ))
        return;
        
    if (victim->is_npc() ) {
        if (victim->master && !victim->master->is_npc() && ch != victim->master) {
            victim = victim->master;
            buf << ch->getNameC() << " атакует чармиса " << victim->getNameC();
        } else if (victim->in_room->pIndexData->clan != clan_none && 
                   ch->getClan( ) != victim->in_room->pIndexData->clan && ( 
            mob_has_occupation( victim->getNPC( ), OCC_CLANGUARD ) ||
            mob_has_occupation( victim->getNPC( ), OCC_HEALER ) ||
            mob_has_occupation( victim->getNPC( ), OCC_SHOPPER ) ) ) {
            buf << ch->getNameC() << " атакует моба на территории " << victim->in_room->pIndexData->clan->getRussianName().ruscase('2') ;
        } else return;
    } else buf << ch->getNameC() << " атакует " << victim->getNameC();

    if (victim->is_mirror( ) )
        buf <<  "зеркало " << victim->getNameC() ;

    buf << " в " << ch->in_room->getName() << "[" << ch->in_room->vnum << "]" << endl;

    if (!IS_VIOLENT(ch))
        wiznet( WIZ_FLAGS, 0, 0, buf.str( ).c_str( ) );
    
    set_violent( ch );

    if (fAlways || !IS_VIOLENT(victim)) {
        set_violent( victim );
    }
}

void set_violent( Character *ch )
{
    if (ch->is_npc( ) || ch->is_immortal( ))
        return;
    
    SET_BIT( ch->getPC( )->PK_flag, PK_VIOLENT ); 
    REMOVE_SLAIN( ch ); 
    ch->getPC( )->PK_time_v = PK_TIME_VIOLENT; 
}

void set_killer( Character *ch )
{
    if (ch->is_npc( ) || ch->is_immortal( ))
        return;

    SET_BIT( ch->getPC( )->PK_flag, PK_KILLER ); 
    set_violent( ch ); 
    ch->getPC( )->PK_time_sk = PK_TIME_KILLER;
}

void set_slain( Character *ch )
{
    if (ch->is_npc( ) || ch->is_immortal( ))
        return;

    REMOVE_KILLER( ch ); 
    REMOVE_VIOLENT( ch ); 
    REMOVE_THIEF( ch ); 
    
    SET_BIT( ch->getPC( )->PK_flag, PK_SLAIN );

    ch->getPC( )->PK_time_sk = PK_TIME_SLAIN;
}

void set_ghost( Character *ch )
{
    if (ch->is_npc( ))
        return;

    SET_BIT( ch->getPC( )->PK_flag, PK_GHOST ); 

    REMOVE_VIOLENT( ch ); 
    REMOVE_KILLER( ch ); 
    REMOVE_THIEF( ch ); 
    
    ch->getPC( )->ghost_time = GHOST_TIME;
    SET_DEATH_TIME(ch);
}

void set_thief( Character *ch )
{
    if (ch->is_npc( ))
        return;

    SET_BIT( ch->getPC( )->PK_flag, PK_THIEF ); 
    REMOVE_SLAIN( ch ); 
    ch->getPC( )->PK_time_t = PK_TIME_THIEF;
}

void do_visible(Character *ch)
{
    strip_hide_and_fade(ch);

    strip_invisibility(ch);

    strip_camouflage(ch);

    strip_sneak(ch);
}
