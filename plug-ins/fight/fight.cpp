/* $Id: fight.cpp,v 1.1.2.12 2010-09-01 21:20:44 rufina Exp $
 *
 * ruffina, 2004
 */
/***************************************************************************
 * Все права на этот код 'Dream Land' пренадлежат Igor {Leo} и Olga {Varda}*
 * Некоторую помощь в написании этого кода, а также своими идеями помогали:*
 *    Igor S. Petrenko            {NoFate, Demogorgon}                           *
 *    Koval Nazar            {Nazar, Redrum}                                    *
 *    Doropey Vladimir            {Reorx}                                           *
 *    Kulgeyko Denis            {Burzum}                                           *
 *    Andreyanov Aleksandr  {Manwe}                                           *
 *    и все остальные, кто советовал и играл в этот MUD                           *
 ***************************************************************************/
/***************************************************************************
 *     ANATOLIA 2.1 is copyright 1996-1997 Serdar BULUT, Ibrahim CANPUNAR  *
 *     ANATOLIA has been brought to you by ANATOLIA consortium             *
 *     Serdar BULUT {Chronos}        bulut@rorqual.cc.metu.edu.tr               *
 *     Ibrahim Canpunar  {Asena}    canpunar@rorqual.cc.metu.edu.tr        *    
 *     Murat BICER  {KIO}        mbicer@rorqual.cc.metu.edu.tr              *    
 *     D.Baris ACAR {Powerman}    dbacar@rorqual.cc.metu.edu.tr            *    
 *     By using this code, you have agreed to follow the terms of the      *
 *     ANATOLIA license, in the file Anatolia/anatolia.licence                   *    
 ***************************************************************************/
/***************************************************************************
 *  Original Diku Mud copyright (C) 1990, 1991 by Sebastian Hammer,        *
 *  Michael Seifert, Hans Henrik St{rfeldt, Tom Madsen, and Katja Nyboe.   *
 *                                                                           *
 *  Merc Diku Mud improvments copyright (C) 1992, 1993 by Michael          *
 *  Chastain, Michael Quan, and Mitchell Tse.                                   *
 *                                                                           *
 *  In order to use any part of this Merc Diku Mud, you must comply with   *
 *  both the original Diku license in 'license.doc' as well the Merc       *
 *  license in 'license.txt'.  In particular, you may not remove either of *
 *  these copyright notices.                                                   *
 *                                                                           *
 *  Much time and thought has gone into this software and you are          *
 *  benefitting.  We hope that you share your changes too.  What goes      *
 *  around, comes around.                                                   *
 ***************************************************************************/
/***************************************************************************
*    ROM 2.4 is copyright 1993-1995 Russ Taylor                                   *
*    ROM has been brought to you by the ROM consortium                           *
*        Russ Taylor (rtaylor@pacinfo.com)                                   *
*        Gabrielle Taylor (gtaylor@pacinfo.com)                                   *
*        Brian Moore (rom@rom.efn.org)                                           *
*    By using this code, you have agreed to follow the terms of the        *
*    ROM license, in the file Rom24/doc/rom.license                           *
***************************************************************************/


#include <algorithm>

#include <cstdio>
#include <cstring>
#include <ctime>
#include <math.h>
#include <jsoncpp/json/json.h>

#include "logstream.h"
#include "configurable.h"
#include "skill.h"
#include "skillcommand.h"
#include "skillmanager.h"
#include "spell.h"
#include "spelltarget.h"
#include "fight_safe.h"
#include "commonattributes.h"
#include "profiler.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "core/behavior/behavior_utils.h"
#include "dreamland.h"
#include "affect.h"
#include "affecthandler.h"
#include "pcharactermanager.h"
#include "room.h"
#include "roomutils.h"

#include "pcharacter.h"
#include "merc.h"

#include "act.h"
#include "interp.h"
#include "clanreference.h"

#include "race.h"
#include "npcharacter.h"
#include "core/object.h"
#include "descriptor.h"
#include "comm.h"
#include "mudtags.h"
#include "wiznet.h"
#include "loadsave.h"
#include "movetypes.h"
#include "directions.h"
#include "terrains.h"
#include "move_utils.h"
#include "doors.h"
#include "magic.h"
#include "vnum.h"
#include "wearloc_utils.h"
#include "profflags.h"
#include "skill_utils.h"
#include "fenia_utils.h"
#include "../loadsave/behavior_utils.h"
#include "onehit_undef.h"
#include "damage_impl.h"
#include "fight.h"
#include "subclass.h"
#include "lang.h"
#include "material.h"
#include "def.h"
#include "l10n.h"
#include "tohit.h"

GSN(area_attack);
GSN(berserk);
GSN(fifth_attack);
GSN(forest_fighting);
GSN(fourth_attack);
GSN(frenzy);
GSN(headbutt);
GSN(paralysis);
GSN(bleeding);
GSN(second_attack);
GSN(second_weapon);
GSN(staff);
GSN(third_attack);

PROF(none);
PROF(warrior);
PROF(paladin);
PROF(anti_paladin);
PROF(ninja);
PROF(ranger);
PROF(samurai);
PROF(thief);

bool rprog_dive(Character *wch, int danger);

// Defined in plug-ins/loadsave/creation.cpp. Installs the affects a character's
// race (and, for a mob, its prototype) grants but is currently missing.
void afprog_refresh( Character *ch, bool verbose );

static void afprog_fight(Character *ch, Character *victim)
{
    SpellTarget::Pointer target(NEW, ch);

    for (auto &paf: ch->affected.findAllWithHandler())
        if (paf->type->getAffect())
            paf->type->getAffect()->onFight(target, paf, victim);
}

static bool mprog_fight( Character *ch, Character *victim, string command )
{
    if (behavior_trigger(ch, "Fight", "CC", ch, victim))
        return true;

    FENIA_CALL( ch, "Fight", "C", victim );
    FENIA_NDX_CALL( ch->getNPC( ), "Fight", "CC", ch, victim );
    BEHAVIOR_VOID_CALL( ch->getNPC( ), fight, victim, command );
    return false;
}

static bool oprog_fight( Object *obj, Character *ch )
{
    if (behavior_trigger(obj, "Fight", "OC", obj, ch))
        return true;
    
    FENIA_CALL( obj, "Fight", "C", ch );
    FENIA_NDX_CALL( obj, "Fight", "OC", obj, ch );
    BEHAVIOR_VOID_CALL( obj, fight, ch );
    return false;
}

static bool oprog_fight_carry( Object *obj, Character *ch )
{
    FENIA_CALL( obj, "FightCarry", "C", ch );
    FENIA_NDX_CALL( obj, "FightCarry", "OC", obj, ch );
    return false;
}

static void wlprog_fight( Object *obj, Character *ch)
{
    obj->wear_loc->onFight(ch, obj);
}

/*
 * combatcast: a worn item declares <props>combatcast</props> as an array of
 * {spell, chance, count} and casts those spells during combat. Fires once per
 * combat round per item -- the same cadence as onFightChar affects and the same
 * cadence ga_procScore (characterwrapper.cpp) values it at, so the mechanic and
 * the gear advisor stay consistent. Offensive spells hit the current opponent;
 * heals and self-buffs target the wearer.
 *
 * The props live on the PROTOTYPE. isMember() MUST gate the read: jsoncpp's
 * non-const operator[] would INSERT a null "combatcast" member into the
 * prototype and drift it to disk on the next asave -- exactly the noise #1127
 * fixed on the scoring side.
 *
 * The proc casts spell->run directly, so it re-asserts the guards the real cast
 * path (ccast.cpp) applies that still matter to a passive proc aimed at the char
 * already being fought: ROOM_NO_CAST; is_safe for offensive spells (quietly -- a
 * per-round proc must not spam the "protected" message); preRun (let a spell veto
 * itself via its Fenia preRunXXX hook, a no-op when undefined -- the few combat
 * spells that DO veto, e.g. disintegrate/witch curse/liturgy, emit a refusal
 * message, but none are used in combatcast today and vetoing them in combat is
 * correct); and spellbane for OFFENSIVE spells only, CAPPED once per round per
 * item -- the wearer eats the retributive baneDamage at most once a round no
 * matter how many offensive casts or how high the count, so proc gear is still
 * punished vs a spellbane target without count multiplying the punishment (Kit
 * 2026-09-10, Trello lO5CW0PQ). Defensive-side spellbane (the deflect a manual
 * heal-cast would suffer) is intentionally NOT mirrored -- offensive-only scope.
 *
 * blockedByNobuff is NOT mirrored: it only refuses a THIRD-PARTY beneficial cast,
 * but combatcast's buffs/heals target the wearer (self) and its offensive spells
 * are not beneficial, so it can never fire here. Entries must name char-targeted
 * combat spells (offensive -> the opponent, anything else -> the wearer); an
 * object/room spell just no-ops harmlessly (Fenia runVict absent, C++ char
 * variant does nothing useful) -- a data-authoring rule, not a code guard.
 */
/*
 * A random item (the armor generator) carries its procs on the INSTANCE props,
 * which win over the prototype's. Instance procs are capped per wearer per round
 * (MAX_INSTANCE_PROCS, Kit 2026-10-02): a kit of seven random pieces must not
 * turn into a spell turret. Hand-authored prototype procs keep their old,
 * uncapped behaviour. An entry with hp_below fires only while the wearer's hp
 * is under that percentage (the heal procs).
 */
static const int MAX_INSTANCE_PROCS = 2;

static void ocombatcast_fight( Object *obj, Character *ch, int &instanceProcs )
{
    if (obj->pIndexData == 0)
        return;

    // isMember before operator[] on both: a non-const read would insert a null
    // member and drift it to disk.
    bool fromInstance = obj->props.isMember( "combatcast" );
    if (!fromInstance && !obj->pIndexData->props.isMember( "combatcast" ))
        return;

    // A prototype that casts from its own Fenia onFight declares combatcast only
    // so the gear sage can score the proc; firing it here would cast twice.
    if (!fromInstance) {
        WrapperBase *base = get_wrapper( obj->pIndexData->wrapper );
        if (base && base->hasTrigger( "Fight" ))
            return;
    }

    const Json::Value &casts = fromInstance ? obj->props["combatcast"]
                                            : obj->pIndexData->props["combatcast"];
    if (!casts.isArray( ))
        return;

    // No magic works in this room at all -- mirrors ccast.cpp:163.
    if (ch->in_room != 0 && IS_SET( ch->in_room->room_flags, ROOM_NO_CAST ))
        return;

    bool spellbaneFired = false;    // an offensive proc pays spellbane at most once per round per item

    for (auto i = casts.begin( ); i != casts.end( ); ++i) {
        const Json::Value &c = *i;

        int chance = c["chance"].asInt( );
        if (chance <= 0)
            continue;
        if (c.isMember( "hp_below" ) && ch->max_hit > 0
                && ch->hit * 100 / ch->max_hit >= c["hp_below"].asInt( ))
            continue;
        if (fromInstance && instanceProcs >= MAX_INSTANCE_PROCS)
            return;
        if (number_percent( ) > chance)
            continue;

        Skill *sk = skillManager->findExisting( c["spell"].asString( ) );
        if (sk == 0)
            continue;
        Spell::Pointer spell = sk->getSpell( );
        if (!spell)
            continue;

        bool offensive = spell->getSpellType( ) == SPELL_OFFENSIVE;

        // Don't let an offensive proc strike a god-protected target (or one melee
        // itself can't touch): mirror the real cast's is_safe gate, quietly.
        if (offensive && (ch->fighting == 0 || is_safe_nomessage( ch, ch->fighting )))
            continue;

        // Offensive spells hit the current opponent; everything else the wearer.
        Character *victim = offensive ? ch->fighting : ch;
        if (victim == 0)
            continue;

        int level = obj->level;
        if (level < 1)          // floor: a level-0 item must not cast at level 0
            level = 1;

        SpellTarget::Pointer target( NEW, victim );

        // Everything below runs as a proc, not a cast: a preRun hook reads it
        // as the spell context's 'proc' (the Tremire blood price skips procs).
        ProcCastScope procScope;

        // preRun parity (ccast.cpp:216): let the spell refuse via its Fenia
        // preRunXXX hook before anything fires. No-op for spells without one.
        if (!spell->preRun( ch, target, level ))
            continue;

        // spellbane parity, capped once per round per item: the first offensive
        // proc-cast this round lets a spellbane target deal retributive baneDamage
        // back to the wearer and blocks that one cast; later offensive casts this
        // round (more entries, higher count) don't re-pay it. Non-offensive procs
        // never trigger spellbane.
        if (offensive && !spellbaneFired) {
            spellbaneFired = true;
            Room *roomBefore = ch->in_room;
            if (spell->spellbane( ch, victim )) {
                // spellbane's baneDamage hits the WEARER (ch) and can kill them,
                // and spellbane swallows that death (it catches VictimDeathException
                // internally and returns true). Re-assert the round-loop invariant:
                // a dead wearer (isDead), or a PC extract_dead_player moved to the
                // altar (in_room changed), must abandon the round like every other
                // mid-round death -- not keep casting on its own corpse.
                if (ch->isDead( ) || ch->in_room != roomBefore)
                    throw VictimDeathException( );
                continue;
            }
        }

        if (fromInstance)
            instanceProcs++;

        int count = c.isMember( "count" ) ? c["count"].asInt( ) : 1;
        if (count < 1)
            count = 1;
        if (count > 10)          // sanity cap: a mis-authored count must not spam or hang the round
            count = 10;

        for (int n = 0; n < count; n++) {
            // The opponent can die from an earlier cast this round (spell->run
            // throws when it does, which the round loop already tolerates); re-read
            // ch->fighting each pass so a self-buff still fires and an offensive
            // cast never targets a dead victim.
            Character *v = offensive ? ch->fighting : ch;
            if (v == 0)
                break;

            SpellTarget::Pointer t( NEW, v );
            spell->run( ch, t, level );
        }
    }
}

/*
 * Control the fights going on.
 * Called periodically by update_handler.
 */
// Colour for the fightspam-OFF round-summary number, by % of victim's max hp
// (mirrors the newdamage intensity progression r->M->G->B->R, percent-keyed).
static char round_damage_colour( int perc )
{
    if (perc <= 10) return 'r';
    if (perc <= 25) return 'M';
    if (perc <= 50) return 'G';
    if (perc <= 75) return 'B';
    return 'R';
}

// " [immune: fire, charm]" after a fightspam-OFF summary number, in the viewer's
// language; empty when nothing bounced off this round.
static DLString round_immune_tag( Character *to, unsigned int mask )
{
    DLString list;
    for (int dt = 0; dt < 32; dt++) {
        if (!(mask & (1u << dt)))
            continue;
        if (!list.empty( ))
            list << ", ";
        list << fmt( to, "%1$N1", damage_noun( dt, viewerLang( to ) ).c_str( ) );
    }
    if (list.empty( ))
        return list;
    return fmt( to, _(" {D[{xиммунитет: %1$s{D]{x"), list.c_str( ) );
}

// One "<attacker> => <victim> [N]" line of the fightspam-OFF summary. Immune
// hits are not tied to a victim, so they ride the line of the main target.
struct RoundLine {
    Character *vic;
    int dam;
    bool immune;
};

static bool round_victim_alive( Character *vic )
{
    return vic != 0 && !vic->extracted && vic->position != POS_DEAD && vic->max_hit > 0;
}

// Lines for what att dealt, per victim. Skips the dead, whose kill already
// printed its own line. main = the target to hang immune tags on; a ranged
// cast's target is in another room, so it is checked apart from att's room.
static vector<RoundLine> round_lines( Character *att, Character *main )
{
    vector<RoundLine> lines;

    for (auto &entry: att->roundDamageOn) {
        Character *vic = 0;

        if (main != 0 && !main->extracted && main->getID( ) == entry.first)
            vic = main;
        else
            for (Character *rch = att->in_room->people; rch != 0; rch = rch->next_in_room)
                if (rch->getID( ) == entry.first) {
                    vic = rch;
                    break;
                }

        if (round_victim_alive( vic ))
            lines.push_back( { vic, entry.second, false } );
    }

    if (att->roundImmune != 0 && round_victim_alive( main )) {
        bool found = false;

        for (auto &line: lines)
            if (line.vic == main) {
                line.immune = true;
                found = true;
            }

        if (!found)
            lines.push_back( { main, 0, true } );
    }

    return lines;
}

static DLString round_line_tail( Character *to, Character *att, const RoundLine &line )
{
    int perc = line.dam * 100 / line.vic->max_hit;
    char num[64];
    snprintf( num, sizeof( num ), "{D[{x{%c%d{x{D]{x",
              round_damage_colour( perc ), line.dam );

    DLString tail = num;
    if (line.immune)
        tail << round_immune_tag( to, att->roundImmune );
    return tail;
}

// After a combat round, fightspam-OFF players get one aggregated line per
// attacker and victim in their room ("<attacker> => <victim> [N]"), shown only
// for real damage (>0) against a still-living victim -- a kill already printed
// its line.
// Pointer-safe: runs over the LIVE char_list after the hit loop (dead chars are
// already extracted; the victim is read live as att->fighting).
static void fightspam_round_summary( )
{
    for (Character *ch = char_list; ch != 0; ch = ch->next) {
        if (ch->getPC( ) == 0 || ch->extracted || ch->in_room == 0)
            continue;
        if (ch->fighting == 0) {
            ch->fightEmptyStreak = 0; // reset the indicator between fights
            continue;
        }
        if (!IS_AWAKE(ch) || IS_SET(ch->getPC( )->config, CONFIG_FIGHTSPAM))
            continue;

        bool anyLine = false;
        for (Character *att = ch->in_room->people; att != 0; att = att->next_in_room) {
            if (att->extracted || (att->roundDamage <= 0 && att->roundImmune == 0))
                continue;

            for (auto &line: round_lines( att, att->fighting )) {
                if (!ch->can_sense( att ) || !ch->can_sense( line.vic ))
                    continue;

                // Args in reference order (1=attacker, 2=victim, 3=number string)
                // so the act formatter reads each va_arg with the right type.
                ch->pecho( _("%1$^C1 {C=>{x %2$C1 %3$s"), att, line.vic,
                           round_line_tail( ch, att, line ).c_str( ) );
                anyLine = true;
            }
        }

        if (anyLine) {
            ch->fightEmptyStreak = 0;
            continue;
        }

        // Empty round (no damage summary): show one ">" per empty round on the
        // SAME line ("You're fighting! >>>>"), WITHOUT a prompt -- so the player
        // sees combat is still ticking. The label prints once at the streak start.
        // Only when the output buffer is idle, so we never race real pending output.
        Descriptor *d = ch->desc;
        if (d == 0)
            continue;
        // Any pending output this round (a spell message, a wound line, a special
        // attack -- not just a damage summary) means the screen isn't silent, so
        // re-arm the streak: the next truly-empty round starts a fresh
        // "You're fighting!" label instead of continuing a bare-arrow run.
        if (d->outtop != 0) {
            ch->fightEmptyStreak = 0;
            continue;
        }

        DLString chunk;
        if (ch->fightEmptyStreak == 0)
            chunk << "{R" << _("Ты сражаешься!").getMessage( ch ).c_str( ) << " {r>{x";
        else
            chunk << "{r>{x";
        ch->fightEmptyStreak++;

        // Convert {colour and visibility tags to the client's encoding before
        // sending. d->send() is the raw buffer write; the normal pecho/send_to
        // path runs mudtags_convert first, and skipping it leaked literal "{R"
        // codes to the client (telnet ANSI and mudjs alike).
        ostringstream converted;
        mudtags_convert( chunk.c_str( ), converted, TAGS_CONVERT_VIS|TAGS_CONVERT_COLOR, ch );

        // fcommand=true skips the buffer's leading "\n\r" so ">" appends to the
        // current line; process_output(d,false) flushes it without a prompt.
        bool savedFcommand = d->fcommand;
        d->fcommand = true;
        d->send( converted.str( ).c_str( ) );
        process_output( d, false );
        d->fcommand = savedFcommand;
    }
}

// Immediate fightspam-OFF summary for damage dealt OUTSIDE the round loop -- a
// spell or proc resolved between combat rounds. violence_update zeroes
// roundDamage at the top of every round, so without this the between-round
// damage is both suppressed (Damage::canSeeMessage) AND wiped before any round
// summary can see it, leaving a fightspam-OFF caster with no damage number at
// all. Flush att's accumulated damage as one "att => victim [N]" line to every
// fightspam-OFF observer in the room, then consume it so the next round neither
// drops nor double-counts it. `victim` is the spell's target passed in by the
// caller (att->fighting may not be set yet). No-op when nothing was dealt.
void fightspam_flush_between_rounds( Character *att, Character *victim )
{
    if (att == 0 || (att->roundDamage <= 0 && att->roundImmune == 0) || att->in_room == 0)
        return;

    vector<RoundLine> lines = round_lines( att, victim );

    // A ranged cast lands in another room: show the line there as well.
    Room *rooms[2] = { att->in_room,
                       victim && victim->in_room && victim->in_room != att->in_room
                           ? victim->in_room : 0 };

    for (int r = 0; r < 2; r++) {
        if (rooms[r] == 0)
            continue;

        for (Character *to = rooms[r]->people; to != 0; to = to->next_in_room) {
            if (to->getPC( ) == 0 || to->extracted)
                continue;
            if (!IS_AWAKE(to) || IS_SET(to->getPC( )->config, CONFIG_FIGHTSPAM))
                continue;

            for (auto &line: lines) {
                if (!to->can_sense( att ) || !to->can_sense( line.vic ))
                    continue;

                // Args in reference order (1=attacker, 2=victim, 3=number) so the
                // act formatter reads each va_arg with the right type -- same as
                // the round summary line above.
                to->pecho( _("%1$^C1 {C=>{x %2$C1 %3$s"), att, line.vic,
                           round_line_tail( to, att, line ).c_str( ) );
            }
        }
    }

    att->clearRoundDamage( );
}

int fightspam_round_depth = 0;

void violence_update()
{
    ProfilerBlock profiler("violence_update", 100);
    Character *ch;
    Character *victim;
    Object *obj, *obj_next;

    // A char's own round can extract him (onDeath/onFight extract, mob_extract
    // deaths, quit), which unlinks him from char_list and zeroes his next, so
    // the rest of the list lost its round. Walk a snapshot instead. Extracted chars go back to a
    // pool with their ID reset, so a changed ID means "gone, skip him".
    vector<pair<Character *, long long> > fighters;

    // Released on any exit, exceptions included.
    struct RoundDepthGuard {
        RoundDepthGuard( ) { fightspam_round_depth++; }
        ~RoundDepthGuard( ) { fightspam_round_depth--; }
    } roundDepthGuard;

    // Reset per-round damage accumulators before the hit loop; summarized below.
    for (ch = char_list; ch != 0; ch = ch->next) {
        ch->clearRoundDamage( );
        fighters.push_back(make_pair(ch, ch->getID()));
    }

    for (auto &f: fighters)
    {
        ch = f.first;
        if (ch->getID() != f.second)
            continue;

        try
        {
            if ((victim = ch->fighting) == 0 || ch->in_room == 0)
            {
                if (IS_AFFECTED(ch, AFF_STUN) && !ch->isAffected(gsn_paralysis))
                {
                    ch->pecho(_("Оглушение постепенно проходит."));
                    REMOVE_BIT(ch->affected_by, AFF_STUN);
                    SET_BIT(ch->affected_by, AFF_WEAK_STUN);
                }
                else if (IS_AFFECTED(ch, AFF_WEAK_STUN))
                {
                    ch->pecho(_("Гул в твоей голове затихает."));
                    REMOVE_BIT(ch->affected_by, AFF_WEAK_STUN);
                }

                if (ch->adrenaline_pending && !ch->is_adrenalined())
                {
                    // Rage (berserk, frenzy) outlasts the fight: the line still
                    // marks the end of adrenaline, without claiming calm.
                    if (ch->isAffected(gsn_berserk) || ch->isAffected(gsn_frenzy))
                        ch->pecho(_("Адреналин в твоей крови улегся, но боевая ярость все еще кипит."));
                    else
                        ch->pecho(_("Адреналин в твоей крови улегся, и ты успокаиваешься."));
                    ch->adrenaline_pending = false;

                    // Once the fight is over a mob gets back whatever its race
                    // or proto grants and lost: dispelled buffs, and stealth
                    // that damage stripped. The char_update gate only re-arms
                    // when a racial <aff> bit is missing, so without this most
                    // races stayed bare until repop. Each affect's onRefresh
                    // still decides whether it may come back right now.
                    // Players are left to that gate.
                    if (ch->is_npc() && ch->in_room != 0)
                        afprog_refresh(ch, true);
                }
                continue;
            }

            if (IS_AWAKE(ch) && ch->in_room == victim->in_room)
            {
                rprog_dive(ch, MOVETYPE_DANGEROUS);

                if (ch->fighting != 0)
                    multi_hit_nocatch(ch, victim);
                else
                    stop_fighting(ch, false);
            }
            else
            {
                stop_fighting(ch, false);
            }

            if ((victim = ch->fighting) == 0)
            {
                continue;
            }

            // If ch is fighting with a victim, ensure that the victim fights back.
            if (victim->fighting == 0)
            {
                set_fighting(victim, ch);

                if (victim->fighting == ch)
                {
                    victim->pecho(_("Ты вступаешь в битву с %C5."), ch);
                    ch->pecho(_("%^C1 вступает с тобой в битву!"), victim);
                    ch->recho(victim, _("%^C1 вступает в битву с %C5."), victim, ch);
                }
            }

            ch->last_fought = victim;

            ch->setLastFightTime();
            UNSET_DEATH_TIME(ch);

            // Affect and item fight progs (in behaviors) will throw exception if victim is killed.
            afprog_fight(ch, victim);

            int instanceProcs = 0;   // random-item procs fired this round, see ocombatcast_fight

            for (obj = ch->carrying; obj; obj = obj_next)
            {
                obj_next = obj->next_content;

                // onFight is only called for items in meaningful wearlocations.
                // Use onFightCarry to describe fighting behavior in inventory, hair, tail etc.
                if (ch->fighting)
                {
                    if (obj_is_worn(obj))
                        oprog_fight(obj, ch);
                    else
                        oprog_fight_carry(obj, ch);

                    if (obj_is_worn(obj)) {
                        wlprog_fight(obj, ch);
                        ocombatcast_fight(obj, ch, instanceProcs);
                    }
                }
            }


            /*
            * Fun for the whole family!
            */
            check_assist(ch, victim);

        }
        catch (const VictimDeathException &vde)
        {
            continue;
        }
    }

    fightspam_round_summary( );
}

struct second_weapon_t {
    int prof;
    int percents[WEAPON_MAX + 1];
};

const struct second_weapon_t second_weapon_table [] = {
/*                  HAND EXOT SWRD DAG SPR MACE AXE FLA WHI POLE BOW ARR LAN STON STF */
{ prof_warrior,     { 60, 45,  45, 90, 18, 18,  90, 18, 18, 18,  18, 18, 18, 18,  18 } },
{ prof_paladin,     { 60, 45,  45, 90, 18, 60,  18, 90, 18, 60,  18, 18, 18, 18,  18 } },
{ prof_anti_paladin,{ 45, 45,  60, 60, 18, 18,  18, 45, 18, 18,  18, 18, 18, 18,  18 } },
{ prof_ninja,       { 90, 45,  45, 90, 60, 18,  18, 18, 18, 18,  18, 18, 18, 18,  60 } }, 
{ prof_ranger,      { 60, 45,  40, 90, 90, 18,  18, 18, 60, 18,  18, 60, 18, 18,  90 } },
{ prof_samurai,     { 90, 45,  90, 60, 18, 18,  18, 18, 18, 18,  18, 18, 18, 18,  18 } },
{ prof_thief,       { 18, 18,  18, 75, 18, 18,  18, 18, 18, 18,  18, 18, 18, 18,  18 } },
{ prof_none,        { 0,                                                    } },
};

int second_weapon_chance(Profession *prof, Object *weapon)
{
    int weaponClass = -1; /* hand to hand */

    if (weapon && weapon->item_type == ITEM_WEAPON)
        weaponClass = get_weapon_class(weapon);

    return second_weapon_chance_class(prof, weaponClass);
}

int second_weapon_chance_class(Profession *prof, int weaponClass)
{
    int chance_modifier = 18;
    int index = weaponClass + 1;

    if (index < 0 || index > WEAPON_MAX)
        return chance_modifier;

    for (int i = 0; second_weapon_table[i].prof != prof_none; i++) {
        if (prof->getIndex() == second_weapon_table[i].prof) {
            chance_modifier = second_weapon_table[i].percents[index];
            break;
        }
    }

    return chance_modifier;
}

// A PC holding a staff in both hands (staff wielded; shield, hold and second_wield
// empty, as .tmp.combat.staffGrip in Fenia) strikes with its other end where a free
// off hand would roll. Not for a char who already has an off-hand attack of its own
// (second weapon with a one-handed staff, or a huge race): that one keeps its punch.
// Returns true when the grip took the off-hand roll, whether or not it struck.
static bool staff_offend_hit( Character *ch, Character *victim, int chance )
{
    if (ch->is_npc( ))
        return false;

    if (!staff_in_grip( ch ))
        return false;

    Object *staff = get_eq_char( ch, wear_wield );

    // A trained second weapon owns the free hand; an untrained one (learned 1%,
    // e.g. a ranger just past its level) must not trade the off-end for a 0.6% punch.
    if (gsn_second_weapon->usable( ch, false ) && gsn_second_weapon->getEffective( ch ) > 1
        && (!IS_WEAPON_STAT( staff, WEAPON_TWO_HANDS ) || ch->getRace( )->getSize( ) >= SIZE_HUGE))
        return false;

    int m = weapon_defense_factor( WEAPON_STAFF, "offend_grip", 0 );
    if (m <= 0)
        return false;

    chance = chance * m / 100;

    if (number_percent( ) < gsn_staff->getEffective( ch ) * chance / 100)
        UndefinedOneHit( ch, victim, false, "", true ).hit( );

    return true;
}

void second_weapon_hit( Character *ch, Character *victim, int chance )
{
    Object *weapon;

    // can't dual wield without either of hands/wrists/arms
    const GlobalBitvector &loc = ch->getWearloc( );    
    if (!loc.isSet( wear_hands )
        || !loc.isSet( wear_wrist_l )
        || !loc.isSet( wear_wrist_r ))        
        return; 

    if (staff_offend_hit( ch, victim, chance ))
        return;
    
    weapon = get_eq_char(ch, wear_wield);
    if (weapon != 0 
        && IS_WEAPON_STAT(weapon, WEAPON_TWO_HANDS)
        && ch->getRace( )->getSize( ) < SIZE_HUGE)
        return;

    if (get_eq_char(ch, wear_shield) || get_eq_char(ch, wear_hold))
        return;
    
    weapon = get_eq_char(ch, wear_second_wield);
 
    int chance_modifier = second_weapon_chance(ch->getProfession().getElement(), weapon);

    // An empty off hand of a subclass that fights with claws (record
    // claw_offhand_pct, the Bruja) rolls at its own rate, not the class row.
    if (!weapon) {
        int claws = subclass_rules( ch )["claw_offhand_pct"].asInt( );
        if (claws > 0)
            chance_modifier = claws;
    }
     
    chance = chance * chance_modifier / 100;

    if (number_percent( ) < gsn_second_weapon->getEffective( ch ) * chance / 100) {
        one_hit_nocatch( ch, victim, true );
        gsn_second_weapon->improve( ch, true, victim );
    }
}

int next_attack_chance( Character *ch, Skill &skill, int coef )
{
    int chance = skill.getEffective( ch ) / coef;

    if (IS_SLOW(ch))
        chance = chance * 3 / 4;
    
    chance+= skill_level_bonus(skill, ch);
    return chance;
}

/*
 * Roll second..fifth attack the way a round does (each independently, at its
 * round coef) and count the hits. No improve: scripted rounds (bladestorm)
 * must not train the attack skills.
 */
int roll_extra_attacks( Character *ch )
{
    int hits = 0;

    if (number_percent( ) < next_attack_chance( ch, *gsn_second_attack, 2 ))
        hits++;
    if (number_percent( ) < next_attack_chance( ch, *gsn_third_attack, 3 ))
        hits++;
    if (number_percent( ) < next_attack_chance( ch, *gsn_fourth_attack, 3 ))
        hits++;
    if (number_percent( ) < next_attack_chance( ch, *gsn_fifth_attack, 3 ))
        hits++;

    return hits;
}

bool next_attack( Character *ch, Character *victim, Skill &skill, int coef )
{
    int chance = next_attack_chance( ch, skill, coef );

    if (number_percent( ) < chance) {
        one_hit_nocatch( ch, victim );
        skill.improve( ch, true, victim );
        
        if (ch->fighting != victim)
            return false;
            
        second_weapon_hit( ch, victim, chance );
        
        if (ch->fighting != victim)
            return false;
    }

    return true;
}

bool forest_attack( Character *ch, Character *victim )
{
    if (!RoomUtils::isNature(ch->in_room))
        return true;

    if (!gsn_forest_fighting->usable(ch))
        return true;

    int chance = gsn_forest_fighting->getEffective( ch );
    
    while (number_percent() < chance) {
        one_hit_nocatch( ch, victim );
        gsn_forest_fighting->improve( ch, true, victim );
        
        if (ch->fighting != victim)
            return false;
            
        second_weapon_hit( ch, victim, chance );
        
        if (ch->fighting != victim)
            return false;
            
        chance /= 3;
    }

    return true;
}

/*
 * Do one group of attacks.
 */
void multi_hit( Character *ch, Character *victim, string command )
{
    try {
        multi_hit_nocatch( ch, victim, command );
    }
    catch (const VictimDeathException &) {
    }
}
   
static void multi_hit_strikes( Character *ch, Character *victim, string command )
{
    /* no attacks for stunnies -- just a check */
    if ( ch->position < POS_RESTING )
        return;

    /* no attacks on ghosts or attacks by ghosts */
    if ( ( !victim->is_npc() && IS_GHOST( victim ) )
        || ( !ch->is_npc() && IS_GHOST( ch ) ) )
        return;

    if (check_stun( ch, victim ))
        return;
    
    mprog_fight( ch, victim, command );

    if (ch->is_npc( ))
        return;

    // eleven_strikes counts this round's landed blows; reset on any exit.
    RoundGuard roundGuard( ch );
   
    one_hit_nocatch( ch, victim, false, command );

    if (ch->fighting != victim)
        return;
    
    if (gsn_area_attack->usable(ch))
        gsn_area_attack->getCommand( )->apply( ch, victim );

    if (ch->fighting != victim)
        return;

    // Race skill of the horned player races: rolls its own chance in Fenia.
    if (gsn_headbutt->usable(ch))
        gsn_headbutt->getCommand( )->apply( ch, victim );

    if (ch->fighting != victim)
        return;

    if (IS_QUICK(ch))
        one_hit_nocatch( ch, victim );

    if (ch->fighting != victim )
        return;
    
    second_weapon_hit(ch,victim,100);

    ch->fighting == victim
        && next_attack( ch, victim, *gsn_second_attack, 2 )
        && next_attack( ch, victim, *gsn_third_attack, 3 )
        && next_attack( ch, victim, *gsn_fourth_attack, 3 )
        && next_attack( ch, victim, *gsn_fifth_attack, 3 )
        && forest_attack( ch, victim );
}

void multi_hit_nocatch( Character *ch, Character *victim, string command )
{
    multi_hit_strikes( ch, victim, command );

    // Every strike of the round landed on a victim who was still down, and so carried
    // the position bonus (OneHit::damApplyPosition, acApplyPosition). Now they get up,
    // which is also what frees the furniture they were resting on. A victim who died
    // mid-round never reaches this: the death exception unwinds past it.
    stand_up_after_round( victim );
}

void one_hit_nocatch( Character *ch, Character *victim, bool secondary, string command )
{
    UndefinedOneHit( ch, victim, secondary, command ).hit( );
}

void one_hit_attack( Character *ch, Character *victim, int attack, bool secondary )
{
    try {
        UndefinedOneHit hit( ch, victim, secondary );
        hit.setAttack( attack );
        hit.hit( );
    }
    catch (const VictimDeathException& e) {
    }
}

// One weapon blow that skips the to-hit roll (attack 0: the weapon's own).
// Defenses, immunity and armor still apply.
void one_hit_sure( Character *ch, Character *victim, int attack, bool secondary )
{
    try {
        UndefinedOneHit hit( ch, victim, secondary );
        if (attack > 0)
            hit.setAttack( attack );
        OneHit::landNext = true;
        hit.hit( );
    }
    catch (const VictimDeathException& e) {
    }
    OneHit::landNext = false;
}

void one_hit( Character *ch, Character *victim, bool secondary, string command )
{
    try {
        one_hit_nocatch( ch, victim, secondary, command );
    }
    catch (const VictimDeathException& e) {                                     
    }
}

bool 
damage_nocatch( Character *ch, Character *victim, 
                int dam, int sn, int dam_type, bool show, bitstring_t dam_flag ) 
{
    return SkillDamage( ch, victim, sn, dam_type, dam, dam_flag ).hit( show );
}

bool damage( Character *ch, Character *victim, 
             int dam, int sn, int dam_type, bool show, bitstring_t dam_flag ) 
{
    try {
        return damage_nocatch( ch, victim, dam, sn, dam_type, show, dam_flag );
    }
    catch (const VictimDeathException& e) {                                     
    }

    return true;
}

/*
 * A tick of an open wound (Fenia utils/bleed). The blood is already out of the
 * body: sanctuary, resistances, prayers and armor have nothing left to stop.
 */
struct BleedDamage : public SkillDamage {
    BleedDamage( Affect *paf, Character *victim, int sn, int dam_type, int dam, bitstring_t dam_flag )
        : Damage( paf, victim, dam_type, dam, dam_flag ),
          SkillDamage( paf, victim, sn, dam_type, dam, dam_flag )
    {
    }

    virtual void calcDamage( ) { }
};

bool 
damage_nocatch( Affect *paf, Character *victim, 
                int dam, int sn, int dam_type, bool show, bitstring_t dam_flag ) 
{
    if (sn == gsn_bleeding)
        return BleedDamage( paf, victim, sn, dam_type, dam, dam_flag ).hit( show );

    return SkillDamage( paf, victim, sn, dam_type, dam, dam_flag ).hit( show );
}

bool damage( Affect *paf, Character *victim, 
             int dam, int sn, int dam_type, bool show, bitstring_t dam_flag ) 
{
    try {
        return damage_nocatch( paf, victim, dam, sn, dam_type, show, dam_flag );
    }
    catch (const VictimDeathException& e) {                                     
    }

    return true;
}

void rawdamage_nocatch( Character *ch, Character *victim, int dam_type, int dam, bool show, const DLString &deathReason )
{
    RawDamage( ch, victim, dam_type, dam, deathReason ).hit( show );
}

void rawdamage( Character *ch, Character *victim, int dam_type, int dam, bool show, const DLString &deathReason )
{
    try {
        RawDamage( ch, victim, dam_type, dam, deathReason ).hit( show );
    } catch (const VictimDeathException &) {
    }
}

void yell_panic( Character *ch, Character *victim, const char *msgBlind, const char *msg, const char *label )
{
    gprog("onPanicYell", "CCsss", ch, victim, msgBlind, msg, label ? label : "attack");
}

void damage_to_obj( Character *ch, Object *wield, Object *worn, int damage ) 
{
    if (damage == 0)
        return;

    if (material_is_flagged( worn, MAT_INDESTR ))
        return;

    if (IS_SET( worn->extra_flags, ITEM_NOPURGE ))
        return;

    obj_set_condition( worn, worn->condition - damage );

    oldact(_("$o1 наносит повреждения $O3."), ch, wield, worn, TO_ROOM );

    if (worn->condition < 1) {
        oldact(_("$O1 разлетается на мелкие части."), ch, wield, worn, TO_ROOM);
        // Socketed gems may survive the shatter (global/onObjBreak/stones).
        if (!worn->getProperty("stones").empty())
            gprog("onObjBreak", "O", worn);
        obj_dump_content(worn);
        extract_obj( worn );
        return;
    }
}

// Bars grow with level and flat costs do not: max moves grow by ~6 a level from a
// base of 100, max mana by 16-33. A flat cost let a fresh character bash twice per
// full bar and cost a level-10 caster 9% of the bar per nuke. The configured cost is
// the price at the reference level; (level + add) / (ref + add) keeps it about the
// same share of the bar below that. Defaults match fight/skill_cost.json, so a
// missing or broken file changes nothing.
struct SkillCostCurve {
    int refLevel = 50;
    int manaAdd = 15;
    int moveAdd = 15;
    bool openAboveRef = false;
};

static SkillCostCurve costCurve;

static int curve_int( const Json::Value &c, const char *key, int def )
{
    return c.isMember( key ) && c[key].isInt( ) ? c[key].asInt( ) : def;
}

CONFIGURABLE_LOADED(fight, skill_cost)
{
    costCurve = SkillCostCurve( );

    const Json::Value &c = static_cast<const Json::Value &>( value )["level_curve"];
    bool found = c.isObject( );
    if (found) {
        costCurve.refLevel = curve_int( c, "ref_level", costCurve.refLevel );
        costCurve.manaAdd = curve_int( c, "mana_add", costCurve.manaAdd );
        costCurve.moveAdd = curve_int( c, "move_add", costCurve.moveAdd );
        if (c.isMember( "open_above_ref" ) && c["open_above_ref"].isBool( ))
            costCurve.openAboveRef = c["open_above_ref"].asBool( );
    }

    // A misspelled key falls back to its default without an error: this line is
    // how a config reload is confirmed.
    LogStream::sendNotice( ) << "skill_cost level_curve" << (found ? "" : " (missing, defaults)")
        << ": ref_level " << costCurve.refLevel
        << " mana_add " << costCurve.manaAdd
        << " move_add " << costCurve.moveAdd
        << " open_above_ref " << (costCurve.openAboveRef ? "true" : "false") << endl;
}

// cost x (level + add) / (ref + add). open: also raise it above the reference level.
// roundUp: ceil (a shown, deterministic cost); otherwise the fraction is rolled.
static int cost_curve( int cost, int level, int add, bool open, bool roundUp )
{
    int div = costCurve.refLevel + add;
    int num = std::max( level + add, 1 );

    if (cost <= 0 || div <= 0 || num == div || (num > div && !open))
        return cost;

    int scaled = cost * num / div;
    int rest = cost * num % div;

    if (rest > 0 && (roundUp || number_range( 0, div - 1 ) < rest))
        scaled++;

    return scaled;
}

int skill_cost_at_level( int cost, int level, int bar )
{
    int add = bar == SKILL_COST_MANA ? costCurve.manaAdd : costCurve.moveAdd;
    return cost_curve( cost, level, add, costCurve.openAboveRef, true );
}

int skill_cost_ref_level( )
{
    return costCurve.refLevel;
}

int skill_cost_curve( Character *ch, int cost, int bar )
{
    // NPCs ride the curve too: the combat AI pays these costs, and a low mob
    // paying the level-50 price runs dry after a few casts.
    if (ch == 0)
        return cost;

    return skill_cost_at_level( cost, ch->getRealLevel( ), bar );
}

int move_cost_discount( Character *ch, int cost, bool roundUp )
{
    if (ch == 0 || ch->is_npc( ))
        return cost;

    // These costs carry level / N inside them already: never raised past the
    // reference level, even when the skill cost curve opens above it.
    return cost_curve( cost, ch->getRealLevel( ), costCurve.moveAdd, false, roundUp );
}

int move_dec( Character *ch ) 
{
    if (ch->is_npc( ))
        return 0;

    int cost = move_cost_discount( ch, max( ch->getModifyLevel( ) / 20, 1 ), false );
    return min( cost, (int)ch->move );
}

// Apply damange bonus by character class:
// melee (+1-100%), agile (+0.9-90%), hybrid (+0.5-77%), caster (0)
void damapply_class(Character *ch, int &dam)
{
    if (ch->is_npc())
        return;

    int div;
    Flags archetype = ch->getProfession( )->getFlags( ch );
   
    if (archetype.isSet(PROF_HYBRID))
        div = 130; 
    else if (archetype.isSet(PROF_AGILE))
        div = 110;
    else if (!archetype.isSet(PROF_CASTER))
        div = 100;   
    else 
        return;
 
     dam += dam * number_percent()/div;
}
