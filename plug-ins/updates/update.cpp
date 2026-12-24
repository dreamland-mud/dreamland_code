/* $Id$
 *
 * ruffina, 2004
 */
/***************************************************************************
 * Все права на этот код 'Dream Land' пренадлежат Igor {Leo} и Olga {Varda}*
 * Некоторую помощь в написании этого кода, а также своими идеями помогали:*
 *    Igor S. Petrenko     {NoFate, Demogorgon}                            *
 *    Koval Nazar          {Nazar, Redrum}                                 *
 *    Doropey Vladimir     {Reorx}                                         *
 *    Kulgeyko Denis       {Burzum}                                        *
 *    Andreyanov Aleksandr {Manwe}                                         *
 *    и все остальные, кто советовал и играл в этот MUD                    *
 ***************************************************************************/
/***************************************************************************
 *     ANATOLIA 2.1 is copyright 1996-1997 Serdar BULUT                           *        
 *     ANATOLIA has been brought to you by ANATOLIA consortium                   *
 *         Serdar BULUT {Chronos}                bulut@rorqual.cc.metu.edu.tr       *
 *         Ibrahim Canpunar  {Mandrake}        canpunar@rorqual.cc.metu.edu.tr    *        
 *         Murat BICER  {KIO}                mbicer@rorqual.cc.metu.edu.tr           *        
 *         D.Baris ACAR {Powerman}        dbacar@rorqual.cc.metu.edu.tr           *        
 *     By using this code, you have agreed to follow the terms of the      *
 *     ANATOLIA license, in the file Anatolia/anatolia.licence             *        
 ***************************************************************************/

/***************************************************************************
 *  Original Diku Mud copyright (C) 1990, 1991 by Sebastian Hammer,        *
 *  Michael Seifert, Hans Henrik St{rfeldt, Tom Madsen, and Katja Nyboe.   *
 *                                                                         *
 *  Merc Diku Mud improvments copyright (C) 1992, 1993 by Michael          *
 *  Chastain, Michael Quan, and Mitchell Tse.                              *
 *                                                                         *
 *  In order to use any part of this Merc Diku Mud, you must comply with   *
 *  both the original Diku license in 'license.doc' as well the Merc       *
 *  license in 'license.txt'.  In particular, you may not remove either of *
 *  these copyright notices.                                               *
 *                                                                         *
 *  Much time and thought has gone into this software and you are          *
 *  benefitting.  We hope that you share your changes too.  What goes      *
 *  around, comes around.                                                  *
 ***************************************************************************/

/***************************************************************************
*        ROM 2.4 is copyright 1993-1995 Russ Taylor                           *
*        ROM has been brought to you by the ROM consortium                   *
*            Russ Taylor (rtaylor@pacinfo.com)                                   *
*            Gabrielle Taylor (gtaylor@pacinfo.com)                           *
*            Brian Moore (rom@rom.efn.org)                                   *
*        By using this code, you have agreed to follow the terms of the           *
*        ROM license, in the file Rom24/doc/rom.license                           *
***************************************************************************/
#include <sys/time.h>
#include <algorithm>
#include <jsoncpp/json/json.h>

#include "lastlogstream.h"
#include "logstream.h"
#include "profiler.h"
#include "grammar_entities_impl.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"
#include "fenia_utils.h"

#include "commonattributes.h"
#include "core/behavior/behavior_utils.h"
#include "../loadsave/behavior_utils.h"
#include "mobilebehavior.h"
#include "affecthandler.h"
#include "spelltarget.h"
#include "skillmanager.h"
#include "skill.h"
#include "skillcommand.h"
#include "clanreference.h"
#include "pcharactermanager.h"
#include "room.h"
#include "roomutils.h"
#include "race.h"
#include "affect.h"
#include "pcharacter.h"
#include "msp.h"
#include "npcharacter.h"
#include "core/object.h"
#include "liquid.h"
#include "desire.h"
#include "player_account.h"
#include "update.h"
#include "update_areas.h"
#include "instancelife.h"
#include "resume.h"
#include "weather.h"

#include "configurable.h"
#include "dreamland.h"
#include "interp.h"
#include "stats_apply.h"
#include "fight_extract.h"
#include "movetypes.h"
#include "directions.h"
#include "terrains.h"
#include "move_utils.h"
#include "doors.h"
#include "descriptor.h"
#include "nannyhandler.h"
#include "fight.h"
#include "damage_impl.h"
#include "multiinflectedstring.h"
#include "magic.h"
#include "loadsave.h"
#include "save.h"
#include "wiznet.h"
#include "act.h"
#include "material.h"
#include "merc.h"

#include "vnum.h"
#include "def.h"
#include "messengers.h"
#include "l10n.h"

CLAN(battlerager);
PROF(vampire);
GSN(ambush);
GSN(arrow);
GSN(caltraps);
GSN(chill_touch);
GSN(dark_shroud);
GSN(protection_heat);
GSN(spear);
GSN(spellbane);
GSN(stardust);
GSN(sanctuary);
GSN(protection_evil);
GSN(haste);
GSN(fade);
GSN(invisibility);
GSN(improved_invis);

#define PULSE_SAVING                  ( 5 * dreamland->getPulsePerSecond( ))
#define PULSE_WATER_FLOAT          ( 4 * dreamland->getPulsePerSecond( ))
#define PULSE_RAFFECT                  ( 3 * PULSE_MOBILE + 1)
#define PULSE_AREA                  (110 * dreamland->getPulsePerSecond( )) /* 97 saniye */
#define PULSE_TRACK                  ( 7 * dreamland->getPulsePerSecond( ))
#define PULSE_PERFDUMP              (600 * dreamland->getPulsePerSecond( )) /* cumulative perf stats to log, every 10 min */


// A set of update settings defined in config/update.json.
Json::Value config;
CONFIGURABLE_LOADED(config, update)
{
    config = value;
}

/*
 * Local functions.
 */
void aggr_update( );
void room_affect_update( );
void check_reboot( );

void light_update( PCharacter * );
void wield_update( Character *ch );
void lantern_update( Character *ch );
void idle_update( PCharacter *ch );
void char_update_affects( Character *ch );

// Defined in plug-ins/loadsave/creation.cpp. Installs the affects a character's
// race (and, for a mob, its prototype) grants but is currently missing.
void afprog_refresh( Character *ch, bool verbose );

// Defined in plug-ins/loadsave/creation.cpp. Installs/strips the perma-affects
// a player's learned passive skills grant (perception -> detect trap). Players only.
void passive_refresh( Character *ch, bool verbose );

// Defined in plug-ins/loadsave/creation.cpp. Installs/strips the affect that owns an
// item-granted stealth bit (sneak/hide/fade/invis from worn gear), so it survives
// combat's do_visible strip like a racial trait does. Players only.
void item_stealth_refresh( Character *ch, bool verbose );


/* used for saving */

//#define MAX_VNUM ( 0x08000 )
#define MAX_VNUM ( 110000 )

static Room * saving_table[MAX_VNUM];
static int saving_size = 655;   // because 10 savings per tick.
// 10 * 5 ticks - full saving
static int saving_position = 0;

// Permanently owned items (no decay timer, owner set) survive environmental
// destruction. Mirrors .tmp.object.permanentlyOwned on the Fenia side.
static bool obj_permanently_owned( Object *obj )
{
    return obj->timer <= 0 && !obj->getOwner( ).empty( );
}

// How long a sunk item waits on the bottom for a diver, in seconds.
static const int SUNK_LIFETIME = 24 * 60 * 60;

void room_to_save( Room * room )
{
    if ( room == 0 )
        return;

    if ( room->vnum < 0
            || room->vnum >= MAX_VNUM )
    {
        bug( "Saving utility: vnum %d over save space!" , room->vnum );
        return;
    }

    saving_table[room->vnum] = room;
}

void room_to_save( Character *ch )
{
    if (ch->is_npc( ) && !IS_CHARMED(ch))
        room_to_save( ch->in_room );
}

void room_to_save( Object *obj )
{
    Character *carrier = obj->getCarrier( );
    Room *room = obj->getRoom( );

    if (carrier)
        room_to_save( carrier );
    else
        room_to_save( room );
}


void room_saving( void )
{
    ProfilerBlock profiler("room_saving", 100);

    if ( saving_position >= MAX_VNUM )
        saving_position = 0;

    int i_max = min( saving_position + saving_size, MAX_VNUM );

    for ( int i = saving_position; i < i_max; i++ )
        if ( saving_table[i] != 0 )
        {
            save_items( saving_table[i] );
            save_mobs( saving_table[i] );

            saving_table[i] = 0;
        }

    saving_position = i_max;
}

static void reboot_anatolia( void )
{
        Descriptor *d,*d_next;
        
        LogStream::sendNotice( ) << "Rebooting DREAM LAND." << endl;

        for ( d = descriptor_list; d != 0; d = d_next )
        {
                d_next = d->next;
                // Login-screen descriptors have no character, hence no language yet.
                if (d->character)
                    d->send(lmsg(viewerLang(d->character),
                        "Dreamland is rebooting RIGHT NOW!\n",
                        "Мир Мечты уходит на перезагрузку ПРЯМО СЕЙЧАС!\n",
                        "Світ Мрії йде на перезавантаження ПРЯМО ЗАРАЗ!\n"));
                else
                    d->send("Dreamland is rebooting RIGHT NOW! / Мир Мечты уходит на перезагрузку ПРЯМО СЕЙЧАС! / Світ Мрії йде на перезавантаження ПРЯМО ЗАРАЗ!\n");

                if (d->character && d->connected == CON_PLAYING) {
                        // Same leave-world hook as quit, before the save.
                        gprog("onLeaveWorld", "Cs", d->character, "reboot");
                        d->character->getPC( )->save();
                }

                d->close();
        }
        dreamland->shutdown( );

        return;
}


bool is_bright_for_vampire( Character *ch )
{
    if (weather_info.sunlight == SUN_DARK)
        return false;
        
    if (IS_SET(ch->in_room->room_flags, ROOM_DARK))
        return false;

    if (!RoomUtils::isOutside(ch))
        return false;

    if(ch->in_room->getSectorType() == SECT_UNDERWATER)
        return false;
        
    if (ch->isAffected(gsn_dark_shroud)) 
        return false;
    return true;
}

bool is_room_saving( Room * room )
{
    if ( room == 0 )
        return false;

    if ( room->vnum < 0
            || room->vnum >= MAX_VNUM )
    {
        bug( "Saving utility: checking vnum %d over save space!" , room->vnum );
        return false;
    }

    return saving_table[room->vnum] != 0;
}

void remove_room_saving( Room * room )
{
    if ( room == 0 )
        return;

    if ( room->vnum < 0
            || room->vnum >= MAX_VNUM )
    {
        bug( "Saving utility: remove vnum %d over save space!" , room->vnum );
        return ;
    }

    saving_table[room->vnum] = 0;
}

static bool afprog_spec(Character *ch)
{
    bool rc = false;

    for (auto &paf: ch->affected.findAllWithHandler())
        if (paf->type->getAffect())
            if (paf->type->getAffect( )->onSpec(SpellTarget::Pointer(NEW, ch), paf))
                rc = true;

    return rc;
}

// Diagnostic (2026-09-08, Trello xgKK38m6): attribute per-tick mobile_update cost
// across the unconditional per-char phases -- wield_update, the layer-1 behavior
// trigger, the Fenia instance/proto dispatch, the C++ BEHAVIOR_CALL AI tick, and the
// tail (afprog/spec_fun/gprog) -- to decide whether the 228ms is a gateable dispatch
// wall or irreducible per-mob work. Reset in mobile_update, accumulated here, snapshot
// logged every 150 calls (~10min). Lightweight: gettimeofday is a vDSO read, no syscall.
static long g_ms_wield = 0, g_ms_btrig = 0, g_ms_fenia = 0, g_ms_behavior = 0, g_ms_tail = 0;
static long g_ms_chars = 0, g_ms_npc = 0, g_ms_specmobs = 0;

// Delta microseconds since t0, and advance t0 to now for the next sequential section.
static inline long ms_us_since( struct timeval &t0 )
{
    struct timeval t1;
    gettimeofday( &t1, 0 );
    long d = (t1.tv_sec - t0.tv_sec) * 1000000L + (t1.tv_usec - t0.tv_usec);
    t0 = t1;
    return d;
}

static bool mprog_special( Character *ch )
{
    // ~3k mobs carry a behavior with an onSpec handler (poison/cityguard/thief/fido --
    // migrated ROM classics); each runs the Fenia interpreter every pulse, and that was
    // ~85% of mobile_update (MobileStat btrig ~200ms, boot 19:16). A presence-gate alone
    // (behaviors_have_trigger) is a no-op here: those mobs really define onSpec, so it
    // passes and they still invoke. But the work is player-facing, so skip it for a mob in
    // an empty (player-less) zone -- the same area->empty gate aggr_update (update.cpp:1671)
    // and doWander already use; empty is set on a player-less reset and cleared on entry, so
    // there is a grace period, not an instant cutoff. behaviors_have_trigger still narrows
    // populated-zone mobs to the onSpec carriers. The FENIA_NDX layer below (per-vnum area
    // scripts that may carry cross-zone quest timers) is deliberately NOT gated. in_room is
    // guarded because mobile_update, unlike char_update, does not pre-skip room-less chars.
    static Scripting::IdRef onSpecId("onSpec");
    static Scripting::IdRef postSpecId("postSpec");

    // Affects first: every mob has a behavior, and one that acts this pulse
    // (a fighting pet always does) returns early below, which would freeze
    // its bleeding wound and the like. A wound can kill: then nothing else.
    bool afFired = afprog_spec(ch);
    if (ch->extracted || ch->isDead( ))
        return true;
    if (afFired)
        return true;

    struct timeval tv;
    gettimeofday( &tv, 0 );

    bool btrigFired = false;
    if (ch->is_npc( ) && ch->in_room != 0 && !ch->in_room->area->empty
            && behaviors_have_trigger(ch->getNPC( )->pIndexData->behaviors, onSpecId, postSpecId)) {
        g_ms_specmobs++;
        btrigFired = behavior_trigger(ch, "Spec", "C", ch);
    }
    g_ms_btrig += ms_us_since( tv );
    if (btrigFired)
        return true;

    // NB: FENIA_*_CALL and BEHAVIOR_CALL are macros that `return` from inside when a
    // handler fires, so the accumulator right after is skipped on the rare fire path.
    // The common (no-fire) path -- the vast majority of mobs -- reaches every section,
    // so steady-state attribution is accurate.
    FENIA_CALL( ch, "Spec", "" );
    FENIA_NDX_CALL( ch->getNPC( ), "Spec", "C", ch );
    g_ms_fenia += ms_us_since( tv );

    BEHAVIOR_CALL( ch->getNPC( ), spec );
    g_ms_behavior += ms_us_since( tv );

    if (ch->is_npc( ) && !IS_CHARMED(ch)) {
        if (*(ch->getNPC( )->spec_fun) != 0
            && (*(ch->getNPC( )->spec_fun))( ch->getNPC( ) )) {
            g_ms_tail += ms_us_since( tv );
            return true;
        }
    }

    if (!ch->is_npc())
        gprog("onSpec", "C", ch);

    g_ms_tail += ms_us_since( tv );
    return false;
}

/* 
 * Autonomous mobile action 
 */
void mobile_update( )
{
    ProfilerBlock profiler("mobile_update", 100);
    Character *ch, *ch_next;

    // Diagnostic accumulators (Trello xgKK38m6) -- see ms_us_since / mprog_special above.
    g_ms_wield = g_ms_btrig = g_ms_fenia = g_ms_behavior = g_ms_tail = 0;
    g_ms_chars = g_ms_npc = g_ms_specmobs = 0;
    struct timeval wtv;

    for (ch = char_list; ch; ch = ch_next) {
        ch_next = ch->next;

        try {
            g_ms_chars++;
            if (ch->is_npc( ))
                g_ms_npc++;

            gettimeofday( &wtv, 0 );
            wield_update( ch );
            g_ms_wield += ms_us_since( wtv );

            // A mob spec fired here (mobile_update) can cast a damage spell --
            // e.g. spec_breath_gas -- OUTSIDE the violence_update round loop. Its
            // damage lands on roundDamage, but the next violence_update zeroes
            // roundDamage before the fightspam-OFF round summary runs, so a
            // fightspam-OFF victim sees the hit with no number. Baseline and flush
            // around the spec, the same way ccast.cpp does for the in-combat
            // player cast (bug 13343: gas breath dealt damage with no number).
            bool wasFighting = ( ch->fighting != 0 );
            if (wasFighting) {
                ch->clearRoundDamage( );
            }

            mprog_special( ch );

            if (wasFighting && !ch->extracted && ch->fighting)
                fightspam_flush_between_rounds( ch, ch->fighting );
        } catch (const VictimDeathException &) {
        }
    }

    // Snapshot one call every ~10min so the log isn't spammed every 4s.
    static int g_ms_logcount = 0;
    if (++g_ms_logcount % 150 == 0)
        LogStream::sendNotice( ) << "MobileStat: chars=" << g_ms_chars
            << " npc=" << g_ms_npc
            << " specmobs=" << g_ms_specmobs
            << " wield=" << (g_ms_wield / 1000) << "ms"
            << " btrig=" << (g_ms_btrig / 1000) << "ms"
            << " fenia=" << (g_ms_fenia / 1000) << "ms"
            << " behavior=" << (g_ms_behavior / 1000) << "ms"
            << " tail=" << (g_ms_tail / 1000) << "ms" << endl;
}

static bool mprog_area( Character *ch )
{
    if (behavior_trigger(ch, "Area", "C", ch))
        return true;
        
    FENIA_CALL( ch, "Area", "" );
    FENIA_NDX_CALL( ch->getNPC( ), "Area", "C", ch );
    BEHAVIOR_CALL( ch->getNPC( ), area );
    return false;
}

// Trying to catch "You are 100500 years old" bug 
// by checking and reporting player ages outside of reasonable limits.
static void debug_player_age(PCharacter *ch)
{
    int age = ch->age.getTrueYears();

    if (age < 17) {
        LogStream::sendWarning() << "AGE_DEBUG: Low age for " << ch->getName() << " true_years=" << age
            << " years="  << ch->age.getYears() << " played=" << ch->age.played << " true_played=" << ch->age.true_played << " logon=" << ch->age.logon
            << " time=" << ch->age.getTime() << " true_time=" << ch->age.getTrueTime() 
            << " current_time=" << dreamland->getCurrentTime() << " " << Date::getCurrentTimeAsString() << endl;
        return;
    }

    if (age > 30 && ch->get_trust() < LEVEL_IMMORTAL) {
        LogStream::sendWarning() << "AGE_DEBUG: High age for " << ch->getName() << " true_years=" << age
            << " years="  << ch->age.getYears() << " played=" << ch->age.played << " true_played=" << ch->age.true_played << " logon=" << ch->age.logon
            << " time=" << ch->age.getTime() << " true_time=" << ch->age.getTrueTime() 
            << " current_time=" << dreamland->getCurrentTime() << " " << Date::getCurrentTimeAsString() << endl;
        return;
    }
}

/*
 * Prototype buffs the bitmask gate in char_update cannot see: their affect
 * sets no bit of affect_trait_table (race.cpp), so a dispelled one used to come
 * back only through the one-shot paths (the post-fight calm-down, ai_refresh).
 * Each handler's onRefresh refuses while its owner is in a fight or, on a
 * re-arm, inactive (asleep, stunned, afraid, lagged), so the retry has to be
 * every tick or a refusal drops the buff for good. No race grants any of them,
 * so this is NPC-only. 'glow': sanctuary, dark shroud and stardust exclude one
 * another (checkActors), so any one of them satisfies the others.
 */
static const struct {
    SkillReference *skill;
    bool glow;
} proto_buff_table[] = {
    { &gsn_sanctuary,       true },
    { &gsn_dark_shroud,     true },
    { &gsn_stardust,        true },
    { &gsn_protection_evil, false },
    { &gsn_haste,           false },
    { &gsn_fade,            false },
    { &gsn_invisibility,    false },
    { &gsn_improved_invis,  false },
};

static void proto_buff_refresh( NPCharacter *mob )
{
    const GlobalBitvector &affects = mob->pIndexData->affects;
    bool glow = mob->isAffected( gsn_sanctuary )
             || mob->isAffected( gsn_dark_shroud )
             || mob->isAffected( gsn_stardust );
    SpellTarget::Pointer target;

    for (auto &row: proto_buff_table) {
        int sn = *row.skill;

        if (!affects.isSet( sn ) || mob->isAffected( sn ))
            continue;
        if (row.glow && glow)
            continue;

        AffectHandler::Pointer ah = skillManager->find( sn )->getAffect( );
        if (!ah)
            continue;

        if (!target)
            target = SpellTarget::Pointer( NEW, mob );

        if (ah->onRefresh( target, true ) && row.glow)
            glow = true;
    }
}

/*
 * Update all chars, including mobs.
 */
void char_update( )
{
    ProfilerBlock profiler("char_update", 100);
    Character *ch;
    Character *ch_next;

    for ( ch = char_list; ch != 0; ch = ch_next )
    {
        ch_next = ch->next;

        if (ch->in_room == 0)
            continue;

        // Special mobs don't get their HP or position updated automatically.
        bool noupdate = ch->is_npc() && IS_SET(ch->getNPC()->act, ACT_NOUPDATE);

        // Race traits are affects now. This used to be two announce blocks for
        // sneak and hide plus a blanket SET_BIT of the whole race mask, and the
        // blanket set was the pump behind the sneak spam: combat strips the bit
        // through do_visible, the next tick put it straight back, and the next
        // damage event stripped and announced it again.
        //
        // afprog_refresh installs whatever the race grants and the character is
        // missing, and each affect's own onRefresh decides whether it may come
        // back right now -- the stealth traits refuse while their owner is not in
        // control of themselves, the passive ones do not care. Every legacy <aff>
        // bit on all 75 races is covered by that race's <affects> list and has a
        // handler, so nothing is lost by no longer setting the mask by hand.
        //
        // Gated on the cheap bitmask test so the common case -- every racial bit
        // already present -- costs one AND instead of a walk over every skill
        // with a Fenia call per granted affect.
        bitstring_t raceAff = ch->getRace( )->getAff( ).getValue( );

        // A prototype's own <affects> traits re-arm the same way, and a
        // prototype that removed a race bit from its body (reviewed aff del)
        // must not trip the refresh on every tick for the bit it gave up.
        if (ch->is_npc( )) {
            MOB_INDEX_DATA *pMobIndex = ch->getNPC( )->pIndexData;
            raceAff |= affect_trait_bits( pMobIndex->affects );
            raceAff &= ~pMobIndex->honouredAffDel( );
        }

        // A mob in or just out of a fight waits: otherwise a dispelled racial
        // buff comes back on the next tick and dispel/cancel is futile. The
        // "calmed down" branch of violence_update re-arms it once adrenaline
        // settles; a re-arm refused then (the owner asleep or lagged) is
        // retried here on later ticks.
        bool mobInFight = ch->is_npc( ) && (ch->fighting || ch->is_adrenalined( ));

        if (!mobInFight && (ch->affected_by.getValue( ) & raceAff) != raceAff)
            afprog_refresh( ch, true );

        if (!mobInFight && ch->is_npc( ))
            proto_buff_refresh( ch->getNPC( ) );

        // Perma-affects granted by a player's learned passive skills (perception
        // -> detect trap). Cheap: a walk over a tiny precomputed pair list, with
        // a Fenia call only on the tick a grant actually appears or disappears.
        if (!ch->is_npc( ))
            passive_refresh( ch, true );

        // Item-granted stealth (sneak/hide/fade/invis from worn gear) as a real
        // affect, so it re-arms after do_visible strips it in combat -- same tiny,
        // per-tick shape as passive_refresh above.
        if (!ch->is_npc( ))
            item_stealth_refresh( ch, true );

        // Recover from 'stunned' state if HP is ok.
        if (ch->position == POS_STUNNED && !noupdate) {
            update_pos( ch );
            room_to_save( ch );
        }
        
        if (!ch->is_npc( ))
            lantern_update( ch );

        if (!ch->is_npc( ) && !dreamland->hasOption( DL_BUILDPLOT ))
            try {
                for (int i = 0; i < desireManager->size( ); i++)
                    desireManager->find( i )->update( ch->getPC( ) );
            } catch (const VictimDeathException &) {
                continue;
            }
        
        if (!ch->is_npc( ) && !ch->is_immortal( ) && !ch->getPC( )->switchedTo) {
            if (++ch->timer == 12)
                idle_update( ch->getPC( ) );
        }

        if (ch->is_npc( ) && ch->timer > 0) {
            if (--ch->timer == 0) {
                if (IS_SET(ch->act, ACT_UNDEAD))
                    oldact(_("$c1 развалил$gось|ся|ась на куски."), ch, 0, 0, TO_ROOM);
                else
                    oldact(_("$c1 исчезает."), ch, 0, 0, TO_ROOM);
                // extract_char drops a timer-limited mob's gear only while
                // its timer is positive: a summon running out drops it too.
                ch->timer = 1;
                extract_char( ch );
                continue;
            }
        }

        if (!ch->isDead() && !noupdate)
            char_update_affects( ch );

        if (!ch->is_npc( )
                && ch->getClan( ) == clan_battlerager
                && !ch->isAffected( gsn_spellbane ))
        {
            interpret_raw( ch, "spellbane" );
        }
        // Left or kicked out of the clan: the gods of Rage take the aura back.
        else if (!ch->is_npc( )
                && ch->getClan( ) != clan_battlerager
                && ch->isAffected( gsn_spellbane ))
        {
            affect_strip( ch, gsn_spellbane, true );
        }

        // Coup de grace.
        if ((ch->position == POS_INCAP && number_range(0, 1) == 0)
            || ch->position == POS_MORTAL
            || (ch->position == POS_DEAD && !ch->isDead()))
        {
            if (!noupdate) {
                room_to_save( ch );
                ch->pecho(_("Ты умираешь от неизлечимых ран."));
                ch->recho(_("%^C1 умирает от неизлечимых ран."), ch);
                rawdamage( ch, ch, DAM_NONE, 1, false, "wounds" );
            }
        }

        // Wtf?
        if (ch->position <= POS_STUNNED && ch->hit > 0 && !noupdate) {
            room_to_save( ch );
            update_pos( ch );
        }
    }
}

void char_update_prog( )
{
    ProfilerBlock profiler("char_update_prog", 100);
    Character *ch;
    Character *ch_next;

    for ( ch = char_list; ch != 0; ch = ch_next )
    {
        ch_next = ch->next;

        if (ch->in_room == 0)
            continue;

        if (mprog_area( ch ))
            continue;
    }
}

void char_update_lostlink()
{
    list<Character *> newbiesToQuit;
    for (Character *ch = newbie_list; ch; ch = ch->next) {
        if (ch->desc == 0)
            newbiesToQuit.push_back(ch);
    }

    for (auto &ch: newbiesToQuit)
        NannyHandler::extractNewbie(ch);

    int lostlink_timer = config["lostlink"].asInt();

    if (lostlink_timer < 0)
        return;

    list<Character *> playersToQuit;
    for (Character *ch = char_list; ch != 0; ch = ch->next) {
        if (ch->desc)
            continue;

        if (ch->is_npc() || ch->getPC()->switchedTo)
            continue;

        if (ch->getPC()->isCoder())
            continue;

        /* A playtest character (attribute "tester") keeps its body over a lost
         * link, so a private copy run can wait for the tester overnight. */
        if (ch->getPC()->getAttributes().isAvailable("tester"))
            continue;

        /* A web session that can still be resumed keeps its body: with
         * `lostlink: 0` this sweep runs every pulse and would quit the player
         * out a quarter of a second after their phone suspended the tab,
         * leaving the returning client nothing to attach to. The token expires
         * on its own (resume.h), so this holds for at most that window.
         *
         * Not in a fight, though. A body left standing can be attacked, and
         * the one moment where that reliably costs the player something is the
         * one where someone is already swinging at them -- so a link lost mid
         * fight still quits out at once, the way it always has. */
        if (ch->fighting == 0 && resume_pending(ch->getPC()))
            continue;

        if (lostlink_timer == 0) {
            playersToQuit.push_back(ch);
            continue;
        }

        if (ch->timer > lostlink_timer) {
            playersToQuit.push_back(ch);
            continue;
        }
    }

    for (auto &ch: playersToQuit)
        Player::quit(ch->getPC());
}

void char_update_autosave()
{
    ProfilerBlock profiler("char_update_autosave", 100);

    static time_t last_save_time = -1;
    int autoquit_timer = config["autoquit"].asInt();

    if (last_save_time == -1 || dreamland->getCurrentTime( ) - last_save_time > 60)
    {
        Character *ch, *ch_next;

        last_save_time = dreamland->getCurrentTime( );

        for (ch = char_list; ch != 0; ch = ch_next)
        {
            ch_next = ch->next;
            if (ch->is_npc())
                continue;

            PCharacter *pch = ch->getPC();
            pch->save();
            debug_player_age(pch);

            if (pch->isCoder())
                continue;

            if (autoquit_timer > 0 && pch->timer > autoquit_timer)
                Player::quit(pch);
        }
    }
}

static void rafprog_spec(Room *room)
{
    for (auto &paf: room->affected.findAllWithHandler())
        if (paf->type->getAffect())
            paf->type->getAffect()->onSpec(SpellTarget::Pointer(NEW, room), paf);
}

// Classify a room's diving responders, reading the same guts the dispatch fires
// from (triggerFunction / behaviors_have_trigger) so the registry can never disagree
// with what would run. Returns whether the room responds at all; sets *occupantGated
// true iff its ONLY responder is a trap/deathtrap-style onDiveUpdate behavior (no
// instance wrapper handler, no room Spec behavior). Those handlers do all their work
// inside room.ppl.forEach -- an empty room is a pure no-op -- so an occupant-gated
// room can be skipped while nobody is present. (Only trap/deathtrap define
// onDiveUpdate today, and both are occupant-driven; a future occupant-INDEPENDENT
// onDiveUpdate behavior must not rely on this gate.)
static bool room_diving_class( Room *r, bool &occupantGated )
{
    static Scripting::IdRef onDiveUpdateId("onDiveUpdate"), postDiveUpdateId("postDiveUpdate");
    static Scripting::IdRef onSpecId("onSpec"), postSpecId("postSpec");

    bool instance = false;
    WrapperBase *base = r->getWrapper( );
    if (base) {
        Scripting::Register prog;
        instance = base->triggerFunction(onDiveUpdateId, prog) || base->triggerFunction(postDiveUpdateId, prog)
                || base->triggerFunction(onSpecId, prog)       || base->triggerFunction(postSpecId, prog);
    }

    bool behDive = behaviors_have_trigger(r->pIndexData->behaviors, onDiveUpdateId, postDiveUpdateId);
    bool behSpec = behaviors_have_trigger(r->pIndexData->behaviors, onSpecId, postSpecId);

    occupantGated = behDive && !instance && !behSpec;
    return instance || behDive || behSpec;
}

// Two responder sets, rebuilt on the first pulse and every ~10 min (self-heal for a
// live 'cs post' bind; a reboot rebuilds on pulse 1). roomDivingAlways: instance
// handlers or room Spec behaviors, which can do room-level work with nobody present,
// so they run every pulse. roomDivingOccupant: pure trap/deathtrap rooms, dispatched
// only when actually occupied.
static RoomSet roomDivingAlways;
static RoomSet roomDivingOccupant;

static void rebuild_diving_registry( )
{
    roomDivingAlways.clear( );
    roomDivingOccupant.clear( );
    for (auto &r: roomInstances) {
        bool occupantGated = false;
        if (!room_diving_class(r, occupantGated))
            continue;
        if (occupantGated)
            roomDivingOccupant.insert(r);
        else
            roomDivingAlways.insert(r);
    }
}

void diving_update( )
{
    ProfilerBlock profiler("diving_update", 100);
    static long dv_calls = 0;
    // A private copy opened or closed since the last build: rebuild now, so
    // its traps work at once and closed rooms leave the sets.
    static size_t dv_rooms = 0;
    static int dv_copies = 0;

    if (dv_calls % 150 == 0 || dv_rooms != roomInstances.size( ) || dv_copies != top_instance_id) {
        rebuild_diving_registry( );
        dv_rooms = roomInstances.size( );
        dv_copies = top_instance_id;
    }

    // Dispatch domain = always-responders + rooms with a live affect (roomAffected,
    // for the rafprog_spec onSpec branch) + only those trap/deathtrap rooms that hold
    // someone this pulse -- a cheap C++ people-list check, no Fenia entry. Copy the
    // union so a dispatch mutating the live sets can't invalidate the iterator.
    RoomSet todo(roomDivingAlways);
    todo.insert(roomAffected.begin( ), roomAffected.end( ));
    long occupied = 0;
    for (auto &r: roomDivingOccupant)
        if (r->people != 0) {
            todo.insert(r);
            occupied++;
        }

    if (dv_calls % 150 == 0)
        LogStream::sendNotice( ) << "DivingStat: always=" << roomDivingAlways.size( )
            << " occupant=" << roomDivingOccupant.size( )
            << " occupied=" << occupied
            << " affected=" << roomAffected.size( )
            << " dispatched=" << todo.size( )
            << " (was walking " << roomInstances.size( ) << ")" << endl;
    dv_calls++;

    for (auto &r: todo) {
        try {
            FENIA_VOID_CALL(r, "DiveUpdate", "");

            behavior_trigger(r, "DiveUpdate", "R", r);

            if (behavior_trigger(r, "Spec", "R", r))
                continue;

            rafprog_spec(r);

            FENIA_VOID_CALL(r, "Spec", "");

        } catch (const VictimDeathException &ex) {
            // DO NOTHING
        }
    }
}

static bool oprog_spec( Object *obj )
{
    if (behavior_trigger(obj, "Spec", "O", obj))
        return true;
        
    FENIA_CALL(obj, "Spec", "");
    FENIA_NDX_CALL(obj, "Spec", "O", obj);

    for (auto &paf: obj->affected.findAllWithHandler())
        if (paf->type->getAffect() && paf->type->getAffect( )->onSpec(SpellTarget::Pointer(NEW, obj), paf))
            return true;

    return false;
}

void water_float_update( )
{
    ProfilerBlock profiler("water_float_update", 100);
    Object *obj_next;
    Object *obj;
    list<Object *> extracted; // Keep track of all items that are about to die this round.
    list<Object *> sinking;   // Going down this round: moved after the walk, too.

    for (obj = object_list; obj != 0; obj = obj_next) {
        obj_next = obj->next;

        if (!obj->pIndexData) {
            LogStream::sendError() << "water_float_update aborted" << endl;
            continue;
        }

        try {
            if (oprog_spec( obj ))
                continue;
        } catch (const VictimDeathException &) {
            // DO NOTHING
        }
        
        if (!obj->in_room)
            continue;
        
        DLString hiding = obj->getHiding( );
        if (!hiding.empty( )) {
            if (hiding != "sunk")
                continue;

            // The flood is gone or the water turned shallow: it lies in the open.
            if (!RoomUtils::isWater( obj->in_room ) || obj->in_room->getSectorType( ) == SECT_WATER_SWIM) {
                obj->unhide( );
                room_to_save( obj );
            }
            else if (dreamland->getCurrentTime( ) - obj->getSunkTime( ) > SUNK_LIFETIME)
                extracted.push_back( obj );

            continue;
        }

        if (!RoomUtils::isWater( obj->in_room ))
            continue;

        // Shallow water: items rest on the bottom and can be picked up.
        if (obj->in_room->getSectorType( ) == SECT_WATER_SWIM)
            continue;

        if (obj_never_sinks( obj ))
            continue;

        // Don't drown items that reset in this location.
        if (obj->reset_room == obj->in_room->vnum)
            continue;
        
        if (obj->water_float == -2) {
            if (obj->may_float( ) || material_swims( obj ) == SWIM_ALWAYS)
                obj->water_float = -1;
            else
                obj->water_float = obj->floating_time( );
        }
        
        if (obj->item_type == ITEM_DRINK_CON && !IS_SET(obj->value4(), DRINK_CLOSED)) {
            obj->in_room->echo( POS_RESTING, _("%1$^O1 дела%1$nет|ют пузыри на поверхности %2$N2."), obj, obj->in_room->getLiquid()->getShortDescr( ).c_str( ) );

            obj->value1(URANGE( 1, obj->value1() + 8, obj->value0() ));
            obj->water_float = obj->value0() - obj->value1();
            obj->value2(obj->in_room->getLiquid());
            room_to_save( obj );
        }

        if (obj->water_float > 0)
            obj->water_float--;

        if (obj->water_float == 0) {
            DLString liquid = obj->in_room->getLiquid( )->getShortDescr( );

            if (obj->item_type == ITEM_CORPSE_NPC || obj->item_type == ITEM_CONTAINER)
                obj->in_room->echo( POS_RESTING, MultiMessage(
                    "%1$^O1 sink%1$ns| beneath the surface, leaving only a few bubbles.",
                    "%1$^O1 тон%1$nет|ут в %2$N6, оставляя лишь несколько пузырьков.",
                    "%1$^O1 тон%1$nе|уть, лишаючи по собі лиш кілька бульбашок."), obj, liquid.c_str( ) );
            else
                obj->in_room->echo( POS_RESTING, MultiMessage(
                    "%1$^O1 sink%1$ns| beneath the surface.",
                    "%1$^O1 тон%1$nет|ут в %2$N6.",
                    "%1$^O1 тон%1$nе|уть під воду."), obj, liquid.c_str( ) );

            sinking.push_back(obj);
        }
    }

    for (auto &o: sinking)
        obj_sink( o );

    // Do the extract now that it's safe and we don't have to worry about obj->next->next
    // pointer becoming invalid.
    while (!extracted.empty()) {
        extract_obj(extracted.front());
        extracted.pop_front();
    }
}

/* 
 * check if object is on its reset place
 */
static bool reset_check_obj( Object *obj )
{
    int mobVnum = -1;
    int v = obj->pIndexData->vnum;
    Room * room = obj->getRoom( );
    NPCharacter *mob;

    if (obj->carried_by && obj->carried_by->is_npc( ))
        mob = obj->carried_by->getNPC( );
    else
        mob = NULL;
    
    for (auto &r: room->pIndexData->resets)
        switch (r->command) {
        case 'O':
            if (r->arg1 == v && obj->in_room) 
                return true;
            break;
        case 'P':
            if (r->arg1 == v && obj->in_obj && r->arg3 == obj->in_obj->pIndexData->vnum) 
                return true;
            break;
        case 'M':
            mobVnum = r->arg1;
            break;
        case 'E':
        case 'G':
            if (mob && mob->pIndexData->vnum == mobVnum) 
                return true;
            break;
        }
    
    if (mob && mob->pIndexData->area == obj->pIndexData->area)
        return true;

    return false;
}

/* TODO: make this method of class 'Object' */
static Object * obj_get_container( Object *obj )
{
    Object *o;

    for (o = obj->in_obj; o; o = o->in_obj)
        ;

    return o;
}

/*
 * update progs for key: set rot timers
 * returns true if timer altered
 */
static bool oprog_update_key( Object *obj )
{
    Character *carrier = obj->getCarrier( );
    Object *container = obj_get_container( obj );
    
    /* ground */
    if (carrier == 0) {
        if (obj->value1() == 0) { // 0: never rot
            obj->timer = 0;
            return true;
        }
        
        // always allow keys in the mansions
        if (IS_SET(obj->getRoom( )->room_flags, ROOM_MANSION)) 
            return false;

        // don't touch keys in the pits or corpses or keyrings.
        if (container && IS_PIT(container))
            return false;
        if (container 
                && (container->item_type == ITEM_CORPSE_PC
                    || container->item_type == ITEM_CORPSE_NPC))
            return false;

        if (obj->in_obj && obj->in_obj->item_type == ITEM_KEYRING)
            return false;        

        if (reset_check_obj( obj )) { // object is in reset place
            obj->timer = 0;
            return true;
        }
        
        if (!obj->timer) {
            obj->timer = 60;      // disappear in 60 ticks
            return true;
        }

        return false;
    }

    /* inventory or bags */
    if (obj->value0() == 1) { // 1: never rot        
        obj->timer = 0;
        return true;
    }
    
    if (obj->value0() > 1) {// > 1: means TTL
        if (reset_check_obj( obj )) {
            obj->timer = 0;
            return true;
        }
        
        if (!obj->timer) {
            obj->timer = obj->value0();
            return true;
        }
            
        return false;
    }
    
    // 0: means rot on save, automatic for pc, checked for mobs

    if (carrier->is_npc( ) && !reset_check_obj( obj )) { // rot in wrong hands
        if (!obj->timer) {
            obj->timer = 10;
            return true;
        }
        
        return false;
    }

    return false;
}

/*
 * Stamp a rot timer on a consumable (pill/potion/food) abandoned bare on the
 * ground away from its reset place, so reset litter drains out of object_list
 * over time instead of piling up forever (obj_update cost scales with N).
 * Mirrors oprog_update_key's ground path: ground-only, and never touches owned,
 * limited, protected, contained, keepHere, or reset-place items. The existing
 * obj_update timer decrement extracts it once the clock runs out. Returns true
 * if the timer changed (caller saves the room).
 */
static bool oprog_update_consumable( Object *obj )
{
    // Only bare litter on the floor: never carried/worn, never inside any
    // container (a bag/pit/corpse/keyring all leave in_obj != 0). The cheap
    // carrier/in_obj gate also keeps reset_check_obj off the hot path for the
    // common case of carried consumables.
    if (obj->getCarrier( ) != 0 || obj->in_obj != 0)
        return false;

    Room *room = obj->getRoom( );
    if (room == 0)
        return false;

    // Never rot protected, limited/rare, or owned (bank/quest) property. Mansion
    // floors are handled by the housekeeper sweep just below, leave them be.
    if (IS_SET(obj->extra_flags, ITEM_NOPURGE))
        return false;
    if (obj->pIndexData->limit != -1)
        return false;
    if (!obj->getOwner( ).empty( ))
        return false;
    // keepHere marks a deliberately-placed fixture (honored by lost_and_found_sweep,
    // questbag, vaultmigrate); never rot one, even loose on the floor.
    if (!obj->getProperty( "keepHere" ).empty( ))
        return false;
    if (IS_SET(room->room_flags, ROOM_MANSION))
        return false;

    // Sitting on its own reset spot: this is where it belongs, keep it fresh.
    if (reset_check_obj( obj )) {
        if (obj->timer == 0)
            return false;
        obj->timer = 0;
        return true;
    }

    // Abandoned litter: start the rot clock once. timer==0 means "no active
    // decay" (the decrement below leaves it alone), so this is the only place
    // that arms it; a consumable already ticking down is left untouched.
    if (obj->timer == 0) {
        obj->timer = 60;      // ~60 obj_update ticks, matching the key rot timer
        return true;
    }

    return false;
}

// Socketed gems outlive their setting: Fenia hands them to wherever the
// item was. trigName "onObjDecay" (timer: every stone survives) or
// "onObjBreak" (desert melt: each stone rolls). Called inside the
// object_list walk below: new objects go to the head of the list, so it
// never visits them.
static void obj_spill_stones( Object *obj, const char *trigName )
{
    if (!obj->getProperty("stones").empty())
        gprog(trigName, "O", obj);
}

static bool oprog_area_fenia( Object *obj )
{
    FENIA_CALL( obj, "Area", "" )
    return false;
}

static bool oprog_area_ndx( Object *obj )
{
    FENIA_NDX_CALL( obj, "Area", "O", obj )
    return false;
}

static bool oprog_area_behavior( Object *obj )
{
    BEHAVIOR_CALL( obj, area )
    return false;
}

// Diagnostic (2026-11-05, Trello frsSs5Vw): split oprog_area into its four layers and
// attribute cost per prototype vnum, to tell a per-object dispatch wall (cost spread
// over every object) from a few prototypes running heavy Area handlers.
static long g_os_btrig = 0, g_os_fenia = 0, g_os_ndx = 0, g_os_behavior = 0;
static map<int, long> g_os_byVnum;

static bool oprog_area_layers( Object *obj );

static bool oprog_area( Object *obj )
{
    // The handler may extract obj, so read the vnum first.
    int vnum = obj->pIndexData->vnum;
    struct timeval tv0;
    gettimeofday( &tv0, 0 );
    bool rc = oprog_area_layers( obj );
    g_os_byVnum[vnum] += ms_us_since( tv0 );
    return rc;
}

static bool oprog_area_layers( Object *obj )
{
    // Layer 1 (the proto behaviors' Fenia triggers) builds its whole arg list before it
    // ever checks whether a behavior handles "Area" -- pure per-tick churn for the many
    // objects carrying a behavior with no onArea/postArea (coin piles, bottles, random
    // weapons...). Gate it on the live trigger map: dispatch only if some behavior really
    // has on/postArea. This reads the same guts the dispatch fires from, so there is no
    // cache and nothing to invalidate -- a handler added via 'cs post' is honored the next
    // tick. Layers 2-4 already check presence before building args, so they stay as-is.
    static Scripting::IdRef onAreaId("onArea");
    static Scripting::IdRef postAreaId("postArea");

    struct timeval tv;
    gettimeofday( &tv, 0 );

    if (behaviors_have_trigger(obj->pIndexData->behaviors, onAreaId, postAreaId))
        if (behavior_trigger(obj, "Area", "O", obj)) {
            g_os_btrig += ms_us_since( tv );
            return true;
        }
    g_os_btrig += ms_us_since( tv );

    if (oprog_area_fenia( obj )) {
        g_os_fenia += ms_us_since( tv );
        return true;
    }
    g_os_fenia += ms_us_since( tv );

    if (oprog_area_ndx( obj )) {
        g_os_ndx += ms_us_since( tv );
        return true;
    }
    g_os_ndx += ms_us_since( tv );

    bool rc = oprog_area_behavior( obj );
    g_os_behavior += ms_us_since( tv );
    return rc;
}

/*
 * Personal and quest items left lying around eventually make their way to the
 * Lost and Found office in the capital.
 *
 * The sweep is keyed on the owner field alone. Ownership is handed out from all
 * over the place -- Fenia scripts, clan equipment, area quests, quest traders --
 * and almost none of those attach a C++ behavior, while an object has room for
 * exactly one behavior anyway. Hanging this off a behavior class (as it used to
 * be) therefore missed nearly every owned item in the game.
 *
 * An item moves only after it has lain an hour on one floor without a break
 * (property lostFoundSince, set by the first sweep that sees it, cleared by
 * obj_from_room). Time, not sweeps: the sweep also runs on every load of this
 * plugin, so counting passes let two quick reloads take a weapon disarmed a
 * minute before. Online owners hear about it once per pass (lost_and_found_notify).
 */
bool lost_and_found_sweep( Object *obj, LostFoundMoves &moves )
{
    if (!obj->pIndexData)
        return false;

    if (obj->getOwner( ).empty( ))
        return false;

    if (!obj->in_room)
        return false;

    if (!obj->can_wear( ITEM_TAKE ))
        return false;

    // A player corpse carries its owner's name and has to rot where it fell.
    if (obj->item_type == ITEM_CORPSE_PC || obj->item_type == ITEM_CORPSE_NPC)
        return false;

    // Anything already counting down will be gone before anyone reclaims it.
    if (obj->timer > 0)
        return false;

    if (IS_SET(obj->in_room->room_flags, ROOM_MANSION|ROOM_GODS_ONLY))
        return false;

    if (obj->in_room->vnum == ROOM_VNUM_BUREAU_1
            || obj->in_room->vnum == ROOM_VNUM_BUREAU_2
            || obj->in_room->vnum == ROOM_VNUM_BUREAU_3)
        return false;

    if (!obj->getProperty( "keepHere" ).empty( ))
        return false;

    Room *office = get_room_instance( ROOM_VNUM_BUREAU_2 );
    if (!office)
        return false;

    Room *from = obj->in_room;

    time_t now = dreamland->getCurrentTime( );
    DLString since = obj->getProperty( "lostFoundSince" );
    char *end = 0;
    long long seen = since.empty( ) ? 0 : strtoll( since.c_str( ), &end, 10 );
    if (seen <= 0 || seen > now || !end || *end != '\0') {
        obj->setProperty( "lostFoundSince", DLString( (long long) now ) );
        return false;
    }

    if (now - seen < Date::SECOND_IN_HOUR - Date::SECOND_IN_MINUTE)
        return false;

    notice("[cleanup] Item %d %lld of %s transferred from room [%d] [%s] to lost&found.",
            obj->pIndexData->vnum, obj->getID( ), obj->getOwner( ).c_str( ),
            from->vnum, from->getName( ));

    obj_from_room( obj );
    obj_to_room( obj, office );

    moves[obj->getOwner( )].push_back( obj->getID( ) );

    // Both room snapshots have to reach the disk, otherwise the next reboot
    // loads the item straight back into the room it was swept out of.
    save_items( from );
    save_items( office );
    return true;
}

/*
 * One line per online owner for what a sweep pass moved: the item named when
 * it is the only one, a count otherwise (an autoquest hero's pieces go in
 * batches). The '#' forms name the item even to a blind owner.
 */
void lost_and_found_notify( const LostFoundMoves &moves )
{
    Room *office = get_room_instance( ROOM_VNUM_BUREAU_2 );

    for (auto &m: moves) {
        PCharacter *owner = PCharacterManager::findPlayer( m.first );
        if (!owner)
            continue;

        Object *item = 0;
        if (m.second.size( ) == 1 && office)
            for (Object *o = office->contents; o; o = o->next_content)
                if (o->getID( ) == m.second.front( )) {
                    item = o;
                    break;
                }

        if (item)
            owner->pecho( _("{WТво%1$#Gе|й|я|и %1$#O1 отправля%1$#nется|ются в бюро находок Мидгаарда.{x"), item );
        else
            owner->pecho( _("{WТвои вещи (%1$d) отправлены в бюро находок Мидгаарда.{x"), (int) m.second.size( ) );
    }
}

/*
 * Update all objs.
 * This function is performance sensitive.
 */
void obj_update( void )
{
    ProfilerBlock profiler("obj_update", 100);
    Object *obj;
    Object *obj_next;
    Room *room;
    Character *carrier;
    list<Object *> extracted; // Keep track of all items that are about to die this round.

    // Diagnostic (2026-09-04, Trello xgKK38m6): attribute per-tick obj_update cost to
    // the two uncertain sections -- the Fenia/behavior Area dispatch (oprog_area) and
    // the affect decrement -- to decide whether an oprog_area precompute is worth it.
    // Logged once per call (~60s); lightweight, two gettimeofday() per section.
    struct timeval dtv0, dtv1;
    g_os_btrig = g_os_fenia = g_os_ndx = g_os_behavior = 0;
    g_os_byVnum.clear();
    long usOprog = 0, usAffects = 0, objCount = 0;

    for ( obj = object_list; obj != 0; obj = obj_next )
    {
        const char *message;

        if(!obj->pIndexData) {
            LogStream::sendError() << "obj_update aborted" << endl;
            return;
        }

        obj_next = obj->next;
        objCount++;
        room = obj->getRoom( );
        carrier = obj->getCarrier( );
        
        if (!room)
            continue;

        if (obj->item_type == ITEM_KEY)
            if (oprog_update_key( obj ))
                room_to_save( obj );

        if (obj->item_type == ITEM_PILL
            || obj->item_type == ITEM_POTION
            || obj->item_type == ITEM_FOOD)
            if (oprog_update_consumable( obj ))
                room_to_save( obj );

        /* no limits on the floor inside 'mansions' */
        if (carrier == 0 && room && IS_SET(room->room_flags, ROOM_MANSION)
            && obj->pIndexData->limit != -1) 
        {

            obj->setProperty("extract", "Внезапно появляется злобная домоуправительница и подметает %1$O4 на совок!");
            extracted.push_back(obj);
            continue;
        }

        gettimeofday( &dtv0, 0 );
        bool areaSkip = oprog_area( obj );
        gettimeofday( &dtv1, 0 );
        usOprog += (dtv1.tv_sec - dtv0.tv_sec) * 1000000L + (dtv1.tv_usec - dtv0.tv_usec);

        if (areaSkip)
            continue;

        /* go through affects and decrement.
         * Skip the clone() allocation entirely when there are no affects -- the
         * common case for the vast majority of objects. */
        gettimeofday( &dtv0, 0 );
        if (!obj->affected.empty( )) {
            AffectList affects = obj->affected.clone();
            for (auto paf_iter = affects.cbegin( ); paf_iter != affects.cend( ); paf_iter++) {
                Affect *paf = *paf_iter;

                if ( paf->duration > 0 )
                {
                    paf->duration--;
                    if (number_range(0,4) == 0 && paf->level > 0)
                        paf->level--;  /* spell strength fades with time */

                    // Issue periodic message or action.
                    if (!affects.hasNext(paf_iter) && paf->type->getAffect( ))
                        paf->type->getAffect()->onUpdate(SpellTarget::Pointer(NEW, obj), paf );

                    room_to_save( obj );
                }
                else if ( paf->duration < 0 )
                    ;
                else
                {
                    room_to_save( obj );

                    if (!affects.hasNext(paf_iter))
                        if (paf->type->getAffect())
                            paf->type->getAffect()->onRemove(SpellTarget::Pointer(NEW, obj), paf );


                    affect_remove_obj( obj, paf, false );
                }
            }
        }
        gettimeofday( &dtv1, 0 );
        usAffects += (dtv1.tv_sec - dtv0.tv_sec) * 1000000L + (dtv1.tv_usec - dtv0.tv_usec);

        if (!obj->in_obj 
            && room->getSectorType() == SECT_DESERT
            && material_is_flagged( obj, MAT_MELTING )
            && !obj_permanently_owned( obj ))
        {
            if (obj->isAffected(gsn_protection_heat))
                continue;
            
            if (carrier) {
                if (chance( 40 )) {
                    obj_spill_stones( obj, "onObjBreak" );
                    obj->setProperty("extract", "%1$^O1 та%1$nет|ют от жара.");
                    extracted.push_back(obj);
                    continue;
                }
            }
            else {
                if (chance( 50 )) {
                    obj_spill_stones( obj, "onObjBreak" );
                    obj->setProperty("extract", "%1$^O1 та%1$nет|ют от жара.");
                    extracted.push_back(obj);
                    continue;
                }
            }
        }
        
        // Trello SaCYP8jV: a takeable item resting on the floor of an air room
        // falls through an open down exit to the room below -- one room per tick,
        // so a stack of air rooms drains it to the first solid ground. ITEM_HOVER
        // stays aloft (the isles floating stone, float-slot trinkets); mansion
        // floors are exempt -- that's legit player storage, swept only by the
        // housekeeper block above.
        if (!obj->in_obj
            && !carrier
            && room->getSectorType() == SECT_AIR
            && IS_SET(obj->wear_flags, ITEM_TAKE)
            && !IS_SET(obj->extra_flags, ITEM_HOVER)
            && !IS_SET(room->room_flags, ROOM_MANSION))
        {
            EXIT_DATA *pexit = room->exit[DIR_DOWN];
            if (pexit
                && pexit->u1.to_room
                && pexit->u1.to_room != room
                && !IS_SET(pexit->exit_info, EX_CLOSED))
            {
                Room *below = pexit->u1.to_room;

                room->echo(POS_RESTING, MultiMessage(
                    "%1$^O1 fall%1$ns| down.",
                    "%1$^O1 пада%1$nет|ют вниз.",
                    "%1$^O1 пада%1$nє|ють вниз."), obj);

                obj_from_room( obj );
                obj_to_room( obj, below );

                below->echo(POS_RESTING, MultiMessage(
                    "%1$^O1 fall%1$ns| from above.",
                    "%1$^O1 пада%1$nет|ют сверху.",
                    "%1$^O1 пада%1$nє|ють згори."), obj);

                continue;
            }
        }

        // Time stops for auctioned items.
        if (auction->item == obj)
            continue;
            
        if ( obj->condition > -1
                && ( obj->timer <= 0
                     || --obj->timer > 0 ) )
        {
            if (obj->timer > 0) {
                room_to_save( obj );
            }

            continue;
        }

        switch ( obj->item_type )
        {
        default:
            message = "%1$^O1 превраща%1$nется|ются в пыль.";
            break;
        case ITEM_FOUNTAIN:
            message = "%1$^O1 высыха%1$nет|ют.";
            break;
        case ITEM_CORPSE_NPC:
            message = "%1$^O1 обраща%1$nется|ются в прах.";
            break;
        case ITEM_CORPSE_PC:
            message = "%1$^O1 обраща%1$nется|ются в прах.";
            break;
        case ITEM_FOOD:
            message = "%1$^O1 разлага%1$nется|ются.";
            break;
        case ITEM_POTION:
            message = "%1$^O1 испаря%1$nется|ются.";
            break;
        case ITEM_PORTAL:
            message = "%1$^O1 исчеза%1$nет|ют в дымке.";
            break;
        case ITEM_FURNITURE:
        case ITEM_TATTOO:
        case ITEM_CRAFT_TATTOO:
            message = "%1$^O1 исчеза%1$nет|ют.";
            break;
        case ITEM_CONTAINER:
            if (obj->contains)
                message = "%1$^O1 исчеза%1$nет|ют, рассыпая все содержимое.";
            else
                message = "%1$^O1 обраща%1$nется|ются в прах.";
            break;
        }

        /* Save the contents of the decaying obj. Always preserve everything inside
         * PC corpses and carried containers. In other cases, only save undestructible items.
         * TODO: this code, unlike 'sacrifice' command, is not recursive, so items 
         * within containers within containers are not rescued.
         */
        if (obj->contains) {
            Object *t_obj, *next_obj;
            Object *pit = find_pit_for_obj(obj);
            bool saveAll;

            if (obj->item_type == ITEM_CORPSE_PC)
                saveAll = true;
            else if (obj->item_type == ITEM_CONTAINER && obj->getCarrier())
                saveAll = true;
            else
                saveAll = false;

            for (t_obj = obj->contains; t_obj != 0; t_obj = next_obj) {
                next_obj = t_obj->next_content;

                if (!saveAll && !IS_OBJ_STAT(t_obj, ITEM_NOPURGE) && !IS_OBJ_STAT(t_obj, ITEM_NOSAC))
                    continue;

                obj_from_obj(t_obj);

                if (obj->in_obj) { /* in another object */
                    obj_to_obj(t_obj, obj->in_obj);
                } else if (obj->carried_by) { /* carried */
                    obj_to_char(t_obj, obj->carried_by);
                } else if (obj->in_room == 0) { /* destroy it */
                    extracted.push_back(t_obj);
                } else { /* to the pit */
                    if (pit == 0)
                        obj_to_room(t_obj, obj->in_room);
                    else
                        obj_to_obj(t_obj, pit);
                }
            }
        }

        obj_spill_stones( obj, "onObjDecay" );

        // What rots on the bottom or in the ground goes unseen.
        if (obj->getHiding( ).empty( ))
            obj->setProperty("extract", message);
        extracted.push_back(obj);
    }

    // Do the extract now that it's safe and we don't have to worry about obj->next->next
    // pointer becoming invalid.
    while (!extracted.empty()) {
        extract_obj(extracted.front());
        extracted.pop_front();
    }

    LogStream::sendNotice( ) << "ObjStat: objs=" << objCount
        << " oprog_area=" << (usOprog / 1000) << "ms"
        << " affects=" << (usAffects / 1000) << "ms"
        << " btrig=" << (g_os_btrig / 1000) << "ms"
        << " fenia=" << (g_os_fenia / 1000) << "ms"
        << " ndx=" << (g_os_ndx / 1000) << "ms"
        << " behavior=" << (g_os_behavior / 1000) << "ms" << endl;

    vector<pair<long, int> > top;
    for (auto &v: g_os_byVnum)
        top.push_back(make_pair(v.second, v.first));
    size_t n = min<size_t>(10, top.size());
    partial_sort(top.begin(), top.begin() + n, top.end(), greater<pair<long, int> >());
    ostringstream buf;
    for (size_t i = 0; i < n; i++)
        buf << " " << top[i].second << "=" << top[i].first << "us";
    LogStream::sendNotice( ) << "ObjStatTop:" << buf.str() << endl;
}


/*
 * Handle all kinds of updates.
 * Called once per pulse from game loop.
 * Random times to defeat tick-timing clients and players.
 */
void update_handler( void )
{
    ProfilerBlock profiler("update_handler", 200);
    static  int     pulse_area;           // 110 sec
    // The three ~200ms 4s sweeps run on SEPARATE offset pulses so they never stack
    // on one pulse: each fits the 250ms budget alone, together (~424ms+) they blow it.
    // Residues mod 16 are distinct (mobile 3 / diving 7 / player 11) and none is a tick
    // residue (1 = char tick, 15 = obj tick); all are 3 mod 4 so they never align with
    // violence (6 = 2 mod 4). water_float (8) is likewise distinct and off the violence class.
    static  int     pulse_mobile = 3;     // 4 sec
    static  int     pulse_player = 11;    // 4 sec (split off the mobile pulse)
    static  int     pulse_diving = 7;     // 4 sec (split off the mobile pulse)
    static  int     pulse_violence = 6;   // 3 sec; offset to de-phase off the 4s mobile pulse
    static  int     pulse_point;          // 60 sec
    static  int     pulse_water_float = 8; // 4 sec; offset to de-phase off the 4s mobile pulse
    static  int     pulse_perfdump = 120 * dreamland->getPulsePerSecond( ); // first perf dump ~2 min after boot
    static  int     pulse_raffect;        // 13 sec
    static  int     pulse_saving;         // 5 sec
    static  int     pulse_track;          // 7 sec
    static  int     pulse_ambience = 4;   // 1 sec; MSP background loops, cheap per player

    bool heavy = false; // Did we have a time-consuming update this pulse?

    LastLogStream::send( ) <<  "Start handler"  << endl;

    // Private copies scripts asked to close: here, outside every loop and trigger.
    instance_close_pending( );

    // Players who stepped out of a copy since the last pulse, evictions above included.
    instance_leave_pending( );

    LastLogStream::send( ) <<  "Erase dead NPC handler"  << endl;

    {
        Character *ch_next;

        for (Character* ch = char_list; ch != 0; ch = ch_next)
        {
            ch_next = ch->next;

            if( ch->isDead( ) )
                extract_char( ch );
        }
    }

    if ( --pulse_player   <= 0 )
    {
        pulse_player        = PULSE_MOBILE;

        LastLogStream::send( ) <<  "Player update"  << endl;
        player_update( );

        heavy = true;
    }

    if ( --pulse_mobile   <= 0 )
    {
        pulse_mobile        = PULSE_MOBILE;

        LastLogStream::send( ) <<  "Mobile update"  << endl;
        mobile_update( );

        heavy = true;
    }

    if ( --pulse_diving   <= 0 )
    {
        pulse_diving        = PULSE_MOBILE;

        LastLogStream::send( ) <<  "Diving update"  << endl;
        diving_update( );

        heavy = true;
    }

    if ( --pulse_violence <= 0 )
    {
        pulse_violence        = dreamland->getPulseViolence( );

        LastLogStream::send( ) <<  "Violence update"  << endl;
        violence_update        ( );
    }

    if ( --pulse_water_float <= 0 )
    {
        pulse_water_float = PULSE_WATER_FLOAT;

        LastLogStream::send( ) <<  "Water float update"  << endl;
        water_float_update( );
    }

    if ( --pulse_raffect <= 0 )
    {
        pulse_raffect = PULSE_RAFFECT;

        LastLogStream::send( ) <<  "Room affects update"  << endl;
        room_affect_update( );
    }

    if ( --pulse_ambience <= 0 )
    {
        pulse_ambience = dreamland->getPulsePerSecond( );

        LastLogStream::send( ) <<  "Ambience update"  << endl;
        ambience_update( );
    }

    char_update_lostlink();

    // Stagger tick updates across 4 pulses, just before the current tick ends.
    if (--pulse_point    <= 0)
    {
        LastLogStream::clear( );

        wiznet( WIZ_TICKS, 0, 0, "CHAR TICK!" );
        pulse_point     = PULSE_TICK;

        LastLogStream::send( ) <<  "Char update"  << endl;
        char_update        ( );
        char_update_prog();
        char_update_autosave();

        LastLogStream::send( ) <<  "Reboot update"  << endl;
        check_reboot        ( );

        /* room counting */
        {
            Character *ch;

            for (ch = char_list; ch != 0; ch = ch->next)
                if (!ch->is_npc() && ch->in_room != 0)
                    ch->in_room->areaIndex()->count =
                        min(ch->in_room->areaIndex()->count+1,5000000UL);
        }

        heavy = true;

    } else if (pulse_point == 1) {
        LastLogStream::send( ) <<  "Room update"  << endl;
        room_update        ( );
        heavy = true;

    } else if (pulse_point == 2) {
        LastLogStream::send( ) <<  "Objects update"  << endl;
        obj_update        ( );
        heavy = true;

    } else if (pulse_point == 3) {
        LastLogStream::send( ) <<  "Weather/Sunlight update"  << endl;
        weather_update( );
        sunlight_update( );
    }
    
    if (--pulse_track <= 0) 
    {
        pulse_track = PULSE_TRACK;

        LastLogStream::send( ) <<  "Track update"  << endl;
        track_update( );

        heavy = true;
    }
    
    LastLogStream::send( ) <<  "Aggressive update"  << endl;
    aggr_update( );

    if (--pulse_saving <= 0)
    {
        pulse_saving = PULSE_SAVING;

        LastLogStream::send( ) <<  "Room saving update"  << endl;
        room_saving();

        heavy = true;
    }

    if (--pulse_area <= 0)
    {
        if (!heavy) {
            wiznet( WIZ_TICKS, 0, 0, "AREA & ROOM TICK!" );
            pulse_area        = PULSE_AREA;

            LastLogStream::send( ) <<  "Area update"  << endl;
            area_update        ( ); // Run onUpdate, mark areas for update

            heavy = true;
        }
    } 

    if (!heavy)
        area_update_next(); // Update one of the marked areas

    // Always-on cumulative profiling: dump per-block count/avg/max to the log
    // periodically, so a whole boot can be analysed without an in-game session.
    if (--pulse_perfdump <= 0) {
        pulse_perfdump = PULSE_PERFDUMP;
        profiler_stats_dump( );
    }
}

/*
 * Aggression: bloodthirst, ambush, npc behavior
 */
void aggr_update( )
{
    ProfilerBlock profiler("aggr_update", 100);
    
    Character *ch, *ch_next;
    NPCharacter *mob;

    for (ch = char_list; ch; ch = ch_next) {
        ch_next = ch->next;

        if (ch->in_room == 0)
            continue;
        
        // Decrease wait and daze state for mobs and link-dead players.
        // For connected players these are decresed in IOManager::ioRead.
        if (ch->is_npc( ) || ch->desc == 0) {
            if (ch->wait > 0)
                ch->wait--;

            if (ch->daze > 0)
                ch->daze--;
        }

        check_bloodthirst( ch );

        if (!ch->ambushing.empty()) {
            // A sprung ambush can kill either side; the Fenia apply lets the
            // death through, so it stops here instead of unwinding the tick.
            try {
                gsn_ambush->getCommand( )->apply( ch );
            } catch (const VictimDeathException &) {
                continue;
            }
        }
        
        if (ch->in_room->area->empty)
            continue;

        if (!ch->is_npc( ))
            continue;
            
        mob = ch->getNPC( );
        
        if (mob->behavior)
            mob->behavior->aggress( );
    }
}

struct LightVampireDamage : public Damage {
    LightVampireDamage( Character *ch ) : Damage( ch, ch, DAM_NONE, 0 )
    {
        deathReason = "daylight";
    }
    
    virtual void calcDamage( ) {
        int n;

        switch (weather_info.sunlight) {
        case SUN_LIGHT: n = 15; break;
        case SUN_RISE:  n = 5;  break;
        case SUN_SET:   n = 3;  break;
        default:        n = 0;  break;
        }
        
        switch (weather_at(ch->in_room).sky) {
        case SKY_CLOUDLESS: 
            n *= 2;
            break;
        case SKY_CLOUDY:
            n += n / 3;
            break;
        }
        
        dam = max( 1, (ch->max_hit * n) / 500 );

        if(ch->in_room->getSectorType() == SECT_FOREST) dam=dam/2;
        if(ch->in_room->getSectorType() == SECT_INSIDE) dam=dam/2;
        if(ch->in_room->getSectorType() == SECT_AIR) dam=dam+dam/2;

        protectRazer( );
    }
     
    virtual bool canDamage( ) {
        if (ch->is_immortal( ))
            return false;
        
        if (!ch->is_vampire( ))
            return false;
        
        if (!is_bright_for_vampire( ch ))
            return false;
            
        return Damage::canDamage( );
    }
        
    virtual void message( ) {
        achievement( ch, "sunburnt" );

        if (weather_info.sunlight == SUN_LIGHT) 
            oldact( _("Солнечный свет тревожит тебя."), ch, 0, 0, TO_CHAR );
        else if (weather_info.sunlight == SUN_RISE) 
            oldact( _("Лучи восходящего солнца тревожат тебя."), ch, 0, 0, TO_CHAR );
        else if (weather_info.sunlight == SUN_SET) 
            oldact( _("Закатные лучи тревожат тебя."), ch, 0, 0, TO_CHAR );

        if(ch->in_room->getSectorType() == SECT_FOREST) oldact( _("Листья деревьев частично защищают тебя от солнца."), ch, 0, 0, TO_CHAR );
        if(ch->in_room->getSectorType() == SECT_INSIDE) oldact( _("Тени в помещении помогают выдержать солнечный свет."), ch, 0, 0, TO_CHAR );
        if(ch->in_room->getSectorType() == SECT_AIR) oldact( _("В воздухе под открытым небом лучи солнца жалят тебя особенно сильно."), ch, 0, 0, TO_CHAR );

        MultiInflectedString sunlight("солнечный свет", "sunlight", "сонячне світло", MultiGender::MASCULINE);
        if (dam == 0)
            msgRoom( "%2$^O1\6%3$C2", dam, &sunlight, ch);
        else
            msgRoom( "%2$^O1\6%3$C4", dam, &sunlight, ch);
            
        msgChar( _("%2$^O1\6тебя"), dam, &sunlight );
    }
};

void light_update( PCharacter *ch )
{
    try {
        LightVampireDamage( ch ).hit( true );
    }
    catch (const VictimDeathException &) {
    }
}


void room_update( void )
{
    ProfilerBlock profiler("room_update", 100);
    RoomSet tempAffected;

    // Create temporary set to avoid removing set elements from inside the loop.
    tempAffected.insert(roomAffected.begin(), roomAffected.end());    

    for (auto &room: tempAffected) {
        AffectList affects = room->affected.clone();
        for (auto paf_iter = affects.cbegin( ); paf_iter != affects.cend( ); paf_iter++) {
            Affect *paf = *paf_iter;

            if ( paf->duration > 0 )
            {
                paf->duration--;
            }
            else if ( paf->duration < 0 )
                ;
            else
            {
                if (!affects.hasNext(paf_iter))
                    if (paf->type->getAffect( ))
                        paf->type->getAffect()->onRemove(SpellTarget::Pointer(NEW, room), paf );

                room->affectRemove( paf );
            }
        }
    }
}

void room_affect_update( )
{
    RoomSet tempAffected;

    // Create temporary set to avoid removing set elements from inside the loop.
    tempAffected.insert(roomAffected.begin(), roomAffected.end());    

    for (auto &room: tempAffected) {
        AffectList affects = room->affected.clone();
        for (auto paf_iter = affects.cbegin( ); paf_iter != affects.cend( ); paf_iter++) {
            Affect *paf = *paf_iter;
            
            if (paf->level == 1)
                paf->level = 2;

            if (!affects.hasNext(paf_iter) && paf->type->getAffect( )) 
                paf->type->getAffect()->onUpdate(SpellTarget::Pointer(NEW, room), paf );
        }
    }
}

void track_update( )
{
    Character *ch, *ch_next;
    NPCharacter *mob;

    for (ch = char_list; ch != 0; ch = ch_next)
    {
        ch_next = ch->next;

        if (!ch->is_npc( ))
            continue;

        mob = ch->getNPC( );

        if (mob->behavior)
            mob->behavior->track( );
    }
}


void check_reboot( void )
{
    Descriptor *d;
    // Bell on the first warning of a countdown and on the last minute only,
    // so a 15-minute countdown does not ring every tick.
    static bool rebootBellRung = false;

    switch(dreamland->getRebootCounter( ))
    {
    case -1:
        rebootBellRung = false;
        break;
    case 0:
        // Discord is English, Telegram is Ukrainian.
        send_to_discord_stream(DLString(":red_circle: ") + "Dreamland is restarting, hang on a bit.");
        send_telegram("Світ Мрії перезапускається, треба трохи зачекати.");
        reboot_anatolia();
        return;
    case 1:
    case 2:
    case 3:
    case 4:
    case 5:
    case 10:
    case 15:
        {
            int counter = dreamland->getRebootCounter( );
            // A plain global echo, not a staged gossip line. The crier used to be a
            // hardcoded Russian name passed through %s, so it stayed Cyrillic for
            // every viewer no matter what language the rest resolved to.
            // per-viewer: each player's pecho resolves the MultiMessage in their own language
            bool bell = !rebootBellRung || counter == 1;
            rebootBellRung = true;
            for (d = descriptor_list; d != 0; d = d->next)
                if (d->connected == CON_PLAYING && d->character) {
                    d->character->pecho(
                        _("{RВнимание! Через %1$d мину%1$Iту|ты|т будет перезагрузка Мира Мечты!{x"),
                        counter );
                    if (bell)
                        msp_sound( d, "alert/reboot", 100, 1, 90 );
                }
            if (counter == 5) {
                MultiMessage warn = _("Внимание! Через %1$d мину%1$Iту|ты|т будет перезагрузка Мира Мечты!");
                send_to_discord_stream(":red_circle: " + fmtLang(LANG_EN, warn, counter));
                send_telegram(fmtLang(LANG_UA, warn, counter));
            }
        }
    default:
        dreamland->setRebootCounter( dreamland->getRebootCounter( ) - 1 );
        break;
    }
}

void player_update( )
{
    ProfilerBlock profiler("player_update", 100);
    PCharacter *ch;
    Descriptor *d;

    for( d = descriptor_list; d; d = d->next )
    {
        if( d->connected != CON_PLAYING || !d->character || !d->character->in_room)
            continue;

        ch = d->character->getPC( );

        if (HAS_SHADOW(ch)) 
            if (--ch->shadow < 0)
                oldact(_("Твоя вторая тень исчезает."),ch,0,0,TO_CHAR);
        
        if (ch->move <= 0 && ch->position != POS_SLEEPING)
            ch->pecho(_("Тебе нужно отдохнуть!"));

        if ( IS_DEATH_TIME( ch ) ) {
            ch->last_death_time--;
            if (!IS_DEATH_TIME(ch)) {
                oldact(_("Ты полностью возвращаешься в мир живых."), ch, 0, 0, TO_CHAR);
                oldact(_("$c1 полностью возвращается в мир живых."), ch, 0, 0, TO_NOTVICT);
                UNSET_DEATH_TIME(ch);
            }
        }

        if( ch->PK_time_v > 0 )
            ch->PK_time_v--;
        else if( !ch->PK_time_v && IS_VIOLENT( ch ) )
        {
            oldact_p(_("Лихорадочный блеск смертоубийства в глазах $c2 пропадает."),
                   ch, 0, 0, TO_ROOM,POS_RESTING );
            oldact_p(_("Ты успокаиваешься после недавнего смертоубийства."),
                   ch, 0, 0, TO_CHAR,POS_RESTING );
            REMOVE_VIOLENT( ch );
        }

        if( ch->ghost_time > 0 )
            ch->ghost_time--;
        else if( !ch->ghost_time && IS_GHOST( ch ) )
        {
            oldact_p(_("В комнате начинает сгущаться божественная энергия и $c1 обретает плоть.\n\rНо похоже $c1 еще в мире мертвых."),
                   ch, 0, 0, TO_ROOM,POS_RESTING);
            oldact_p(_("Ты слышишь далекий колокольный звон.\n\rНа тебя накатывается волна ужасной боли...\n\rТы рождаешься заново, обретая плоть.\n\rНо ты пока еще между живыми и мертвыми."),
                   ch, 0, 0, TO_CHAR,POS_RESTING);
            msp_sound( ch, "alert/resurrect", 100, 1, 70 );
            REMOVE_GHOST( ch );
        }

        if( ch->PK_time_sk > 0 )
            ch->PK_time_sk--;
        else if( !ch->PK_time_sk )
        {
            if( IS_KILLER( ch ) )
            {
                oldact_p(_("Аура проклятия вокруг $c2 исчезает."),
                      ch, 0, 0, TO_ROOM,POS_RESTING);
                oldact_p(_("Боги забывают убийство, совершенное тобой."),
                      ch, 0, 0, TO_CHAR,POS_RESTING);
                REMOVE_KILLER( ch );
            }
            else if( IS_SLAIN( ch ) )
            {
                oldact_p(_("Все забывается... и даже записи жрецов Мира Мечты превращаются в прах."),
                      ch, 0, 0, TO_ROOM,POS_RESTING);
                oldact_p(_("Правда о твоем поражении забывается."),
                      ch, 0, 0, TO_CHAR,POS_RESTING);
                REMOVE_SLAIN( ch );
            }
        }

        if( ch->PK_time_t > 0 )
            ch->PK_time_t--;
        else if( !ch->PK_time_t )
        {
            if( IS_THIEF( ch ) )
            {
                oldact_p(_("Ты вздыхаешь с облегчением, ведь все забывают о твоей неспособности\n\rхоть что-то украсть."),
                      ch, 0, 0, TO_CHAR,POS_RESTING );
                REMOVE_THIEF( ch );
            }
        }

        light_update( ch );
    }
}

void lantern_update( Character *ch )
{
    Object *obj;

    if ( ( obj = get_eq_char( ch, wear_light ) ) != 0
            && obj->item_type == ITEM_LIGHT
            && obj->value2() > 0 )
    {
        obj->value2(obj->value2() - 1);
        if ( obj->value2() == 0 && ch->in_room != 0 )
        {
            ch->pecho(_("%1$^O1 мигну%1$Gло|л|ла|ли и поту%1$Gхло|х|хла|хли."), obj );
            ch->recho(_("%1$^O1 поту%1$Gхло|х|хла|хли."), obj );
            extract_obj( obj );
        }
        else if ( obj->value2() <= 5 && ch->in_room != 0)
            ch->pecho(_("%1$^O1 мига%1$nет|ют."), obj );
    }
}

void idle_update( PCharacter *ch )
{
    if (IS_VIOLENT( ch ))
    {
        oldact(_("Лихорадочный блеск смертоубийства в глазах $c2 пропадает."), ch, 0, 0, TO_ROOM );
        oldact(_("Ты успокаиваешься от недавнего смертоубийства."), ch, 0, 0, TO_CHAR );
        REMOVE_VIOLENT( ch );
        ch->PK_time_v = 0;
    }

    oldact(_("$c1 растворяется в воздухе."),ch, 0, 0, TO_ROOM );
    oldact(_("Ты растворяешься в воздухе."), ch, 0, 0, TO_CHAR );

    // 'autoafk' config option retired -- vanishing no longer forces afk.
}

/*
 * MSP: a sound when a protective state ends on its own. Compares the bits
 * after affect_check re-applied the remaining sources, so a second source
 * (another affect, worn gear, the race) that keeps the flag up stays silent.
 * A fallen shield (sanctuary and its kin) has its own sound: it changes how
 * the next blow lands, while losing flight or invisibility is news of a
 * different kind.
 */
static void msp_wearoff( Character *ch, bitstring_t before, int sn )
{
    static const bitstring_t shields = AFF_SANCTUARY;
    static const bitstring_t cloaks = AFF_FLYING | AFF_INVISIBLE | AFF_IMP_INVIS;

    if (ch->isDead( ) || ch->dying)
        return;

    bitstring_t lost = before & ~ch->affected_by.getValue( );

    // Shields that are skills of their own, not an affect bit.
    bool shieldSkill = (sn == gsn_dark_shroud || sn == gsn_stardust) && !ch->isAffected( sn );

    if ((lost & shields) || shieldSkill)
        msp_sound( ch, "alert/shielddown", 100, 1, 70 );
    else if (lost & cloaks)
        msp_sound( ch, "alert/wearoff", 100, 1, 70 );
}

void char_update_affects( Character *ch )
{
    AffectList affects = ch->affected.clone();
   
    try {    
        for (auto paf_iter = affects.cbegin( ); paf_iter != affects.cend( ); paf_iter++) {
            Affect *paf = *paf_iter;

            if ( paf->duration > 0 )
            {
                room_to_save( ch );
                paf->duration--;

                // spell strength fades with time
                if (number_range(0,4) == 0 && paf->level > 0)
                    paf->level--;
                
                if (!affects.hasNext(paf_iter) && paf->type->getAffect( )) 
                    paf->type->getAffect()->onUpdate(SpellTarget::Pointer(NEW, ch), paf );

            }
            else if ( paf->duration < 0 )
                ;
            else
            {
                room_to_save( ch );

                if (!affects.hasNext(paf_iter))
                    if (paf->type->getAffect( )) 
                        paf->type->getAffect()->onRemove(SpellTarget::Pointer(NEW, ch), paf );

                bitstring_t before = ch->affected_by.getValue( );
                int sn = paf->type;

                affect_remove( ch, paf );

                msp_wearoff( ch, before, sn );
            }
        }
    }
    catch (const VictimDeathException &) {
    }
}

void wield_update( Character *ch )
{
    Object *wield, *second;
    
    second = get_eq_char( ch, wear_second_wield );
    
    if (second 
            && wear_second_wield->canRemove( ch, second, 0 )
            && too_heavy_to_wield( ch, second, true ))
    {
        oldact(_("Ты не в силах удержать $o4 в левой руке."), ch, second, 0, TO_CHAR);
        oldact(_("$c1 не в силах удержать $o4."), ch, second, 0, TO_ROOM);
        unequip_char( ch, second );
    }
    
    // The primary hand has no weight cap any more (weight-cost-sweep D9).
    wield = get_eq_char( ch, wear_wield );
    
    if (IS_AWAKE(ch) 
            && (second && second->wear_loc == wear_second_wield) 
            && (!wield || wield->wear_loc == wear_none)) 
    {
        oldact(_("Ты вооружаешься вторичным оружием, как основным!"), ch, 0,0,TO_CHAR);
        oldact(_("$c1 вооружается вторичным оружием, как основным!"), ch, 0,0,TO_ROOM);
        unequip_char( ch, second );
        equip_char( ch, second, wear_wield );
    }
}

