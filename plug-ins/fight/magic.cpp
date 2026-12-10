/* $Id: magic.cpp,v 1.1.2.12 2008/05/27 21:30:02 rufina Exp $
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
 *     ANATOLIA 2.1 is copyright 1996-1997 Serdar BULUT, Ibrahim CANPUNAR  *        
 *     ANATOLIA has been brought to you by ANATOLIA consortium                   *
 *         Serdar BULUT {Chronos}                bulut@rorqual.cc.metu.edu.tr       *
 *         Ibrahim Canpunar  {Asena}        canpunar@rorqual.cc.metu.edu.tr    *        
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

#include <cmath>
#include <vector>
#include <map>
#include <set>
#include <jsoncpp/json/json.h>
#include "configurable.h"
#include "descriptor.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "core/behavior/behavior_utils.h"
#include "logstream.h"
#include "spell.h"
#include "spelltarget.h"
#include "skillmanager.h"
#include "skill.h"
#include "affecthandler.h"

#include "affect.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "core/object.h"
#include "room.h"
#include "roomutils.h"
#include "dreamland.h"
#include "merc.h"

#include "act.h"

#include "magic.h"
#include "rageoath.h"
#include "clanreference.h"
#include "movetypes.h"
#include "directions.h"
#include "terrains.h"
#include "move_utils.h"
#include "doors.h"
#include "loadsave.h"
#include "interp.h"
#include "vnum.h"
#include "fight_exception.h"
#include "damage.h"
#include "immunity.h"
#include "material.h"
#include "fight.h"
#include "damage.h"
#include "def.h"
#include "l10n.h"
#include "damageflags.h"
#include "dl_math.h"
#include "desire.h"
#include "skill_utils.h"
#include "item_progs.h"
#include "fenia_utils.h"

CLAN(none);
GSN(deafen);
GSN(garble);
GSN(holy_craft);
GSN(manacles);
GSN(shielding);
GSN(spell_craft);
GSN(spell_stance);

/* A multi-hit spell (magic missile) rolls a save per hit: show the
 * immune/resistant/vulnerable hint once per cast and victim, not per hit. */
static bool save_hint_once( Character *victim )
{
    static long lastSerial = -1;
    static Character *lastVictim = 0;

    if (fightspam_cast_depth <= 0 && save_hint_scope <= 0)
        return true;

    if (lastSerial == fightspam_cast_serial && lastVictim == victim)
        return false;

    lastSerial = fightspam_cast_serial;
    lastVictim = victim;
    return true;
}

/*
 * Saving throw models, fight/saves.json.
 *
 * Model 0: the legacy linear roll, kept bit for bit.
 * Model 1: a saturating curve. Every point of svs adds a little less than the one before,
 *          the chance never reaches the ceiling, and the level gap is added outside the curve,
 *          so cast level always cuts through svs:
 *          P = clamp(base + span * (1 - e^-r) + per_level * (Lv - Lc) + shifts, floor, ceiling),
 *          r = svs / (tau * max(level_floor, Lv)), svs = -saving_throw.
 *          A cursed victim (saving_throw > 0) keeps the legacy linear penalty instead of the
 *          exponential, which would fall off faster than today.
 *
 * A missing file, a missing "model" key, or any missing model 1 knob means model 0.
 * Chances are permille everywhere: model 0 rolls number_percent() < save, which is
 * exactly (save - 1) * 10 permille.
 */
struct saves_config_t {
    saves_config_t() : model(0), curveValid(false), dispelValid(false) { }

    int model;
    bool curveValid;
    bool dispelValid;

    double base, span, perLevel, floor, ceiling, tau, levelFloor;
    // Soft edge: a caster's level edge over the victim cuts the save by
    // edgeSpan x (1 - e^(-edge / edgeTau)). Off (linear per_level) when not set.
    bool edgeValid = false;
    double edgeSpan = 0, edgeTau = 0;
    int shiftBase, shiftPerLevelDiv;
    int charmPerCha, charmLowCha, charmLowChaBase, charmLowChaPerLevelDiv;

    int dispelBase, dispelPerLevel, dispelMin, dispelMax, dispelOwnDebuffPct;
    // Dispel soft edge, same shape as the saves one, both directions. Off when not set.
    bool dispelEdgeValid = false;
    double dispelEdgeSpan = 0, dispelEdgeTau = 0;
    // A held dispel roll wears the affect: fail_wear_player levels when a player
    // dispels, else 1 level on a fail_wear_npc_pct roll.
    int dispelFailWearPlayer = 1, dispelFailWearNpcPct = 100;

    // boss_reroll: NPCs of tier 1..rerollMaxTier roll a failed save against these spells again.
    int rerollMaxTier = 0;
    std::set<DLString> rerollSpells;
};

static saves_config_t savesConfig;

static bool saves_json_number(const Json::Value &obj, const char *key, double &out)
{
    if (!obj.isObject() || !obj.isMember(key) || !obj[key].isNumeric())
        return false;

    out = obj[key].asDouble();
    return true;
}

static bool saves_json_int(const Json::Value &obj, const char *key, int &out)
{
    double d;
    if (!saves_json_number(obj, key, d))
        return false;

    out = (int)d;
    return true;
}

CONFIGURABLE_LOADED(fight, saves)
{
    saves_config_t cfg;
    static const Json::Value nullValue;
    const Json::Value &shift = value.isObject() && value.isMember("shift") ? value["shift"] : nullValue;
    const Json::Value &charm = value.isObject() && value.isMember("charm") ? value["charm"] : nullValue;
    const Json::Value &dispel = value.isObject() && value.isMember("dispel") ? value["dispel"] : nullValue;

    cfg.curveValid = saves_json_number(value, "base", cfg.base)
        && saves_json_number(value, "span", cfg.span)
        && saves_json_number(value, "per_level", cfg.perLevel)
        && saves_json_number(value, "floor", cfg.floor)
        && saves_json_number(value, "ceiling", cfg.ceiling)
        && saves_json_number(value, "tau", cfg.tau)
        && saves_json_number(value, "level_floor", cfg.levelFloor)
        && saves_json_int(shift, "base", cfg.shiftBase)
        && saves_json_int(shift, "per_level_div", cfg.shiftPerLevelDiv)
        && saves_json_int(charm, "per_cha", cfg.charmPerCha)
        && saves_json_int(charm, "low_cha", cfg.charmLowCha)
        && saves_json_int(charm, "low_cha_pc_base", cfg.charmLowChaBase)
        && saves_json_int(charm, "low_cha_pc_per_level_div", cfg.charmLowChaPerLevelDiv)
        && cfg.span >= 0 && cfg.tau > 0 && cfg.levelFloor > 0
        && cfg.shiftPerLevelDiv > 0 && cfg.charmLowChaPerLevelDiv > 0
        && 0 <= cfg.floor && cfg.floor <= cfg.ceiling && cfg.ceiling <= 100;

    cfg.dispelValid = saves_json_int(dispel, "base", cfg.dispelBase)
        && saves_json_int(dispel, "per_level", cfg.dispelPerLevel)
        && saves_json_int(dispel, "min", cfg.dispelMin)
        && saves_json_int(dispel, "max", cfg.dispelMax)
        && saves_json_int(dispel, "own_debuff_pct", cfg.dispelOwnDebuffPct)
        && 0 <= cfg.dispelMin && cfg.dispelMin <= cfg.dispelMax && cfg.dispelMax <= 100
        && 0 <= cfg.dispelOwnDebuffPct && cfg.dispelOwnDebuffPct <= 100;

    cfg.edgeValid = saves_json_number(value, "edge_span", cfg.edgeSpan)
        && saves_json_number(value, "edge_tau", cfg.edgeTau)
        && cfg.edgeSpan >= 0 && cfg.edgeTau > 0;

    cfg.dispelEdgeValid = saves_json_number(dispel, "edge_span", cfg.dispelEdgeSpan)
        && saves_json_number(dispel, "edge_tau", cfg.dispelEdgeTau)
        && cfg.dispelEdgeSpan >= 0 && cfg.dispelEdgeTau > 0;

    int wear;
    if (saves_json_int(dispel, "fail_wear_player", wear) && wear >= 0)
        cfg.dispelFailWearPlayer = wear;
    if (saves_json_int(dispel, "fail_wear_npc_pct", wear) && 0 <= wear && wear <= 100)
        cfg.dispelFailWearNpcPct = wear;

    const Json::Value &reroll = value.isObject() && value.isMember("boss_reroll") ? value["boss_reroll"] : nullValue;
    if (saves_json_int(reroll, "max_tier", cfg.rerollMaxTier) && reroll["spells"].isArray()) {
        for (const auto &s: reroll["spells"])
            if (s.isString())
                cfg.rerollSpells.insert(s.asString());
    }
    else
        cfg.rerollMaxTier = 0;

    int model = 0;
    if (saves_json_int(value, "model", model) && model == 1) {
        if (!cfg.curveValid)
            LogStream::sendError() << "fight/saves: model 1 asked but a curve knob is missing or out of range, using model 0" << endl;
        else {
            cfg.model = 1;

            if (!cfg.dispelValid)
                LogStream::sendError() << "fight/saves: dispel block missing or out of range, savesDispel stays legacy" << endl;
        }
    }

    savesConfig = cfg;
}

int saves_model( )
{
    return savesConfig.model;
}

bool saves_boss_reroll( Character *victim, const DLString &spellName )
{
    if (savesConfig.rerollMaxTier <= 0 || !victim->is_npc( ))
        return false;

    int tier = victim->getNPC( )->getTier( );
    if (tier <= 0 || tier > savesConfig.rerollMaxTier)
        return false;

    return savesConfig.rerollSpells.count( spellName ) > 0;
}

/** Model 0 clamp and permille: number_percent() < save lands for save - 1 rolls out of 100. */
static int saves_legacy_permille( int save )
{
    save = URANGE( 5, save, 95 );
    return (save - 1) * 10;
}

/** Fixed model 1 shift for resist, berserk, vulnerable and holy craft, in percent. */
static int saves_shift( int mlevel )
{
    return savesConfig.shiftBase + mlevel / savesConfig.shiftPerLevelDiv;
}

/** Level part of the model 1 save, in percent: what castLevel - victimLevel = edge
 *  levels of the caster move the save. A victim above the caster stays linear. */
static double saves_edge_part( int edge )
{
    const saves_config_t &c = savesConfig;

    if (edge > 0 && c.edgeValid)
        return -c.edgeSpan * (1.0 - exp( -edge / c.edgeTau ));

    return -c.perLevel * edge;
}

/** Model 1 save chance before the clamp, in percent. svs: positive is better (-saving_throw). */
static double saves_curve( int victimLevel, int castLevel, int svs )
{
    const saves_config_t &c = savesConfig;
    double svsPart;

    if (svs >= 0)
        svsPart = c.span * (1.0 - exp( -svs / (c.tau * max( c.levelFloor, (double)victimLevel )) ));
    else
        // Cursed victim: the legacy term, integer division included, so curse and the like
        // hurt exactly as much as under model 0.
        svsPart = (svs * 90) / max( 45, victimLevel );

    // Anything under -1000% is the floor anyway, keep it in int range for the hooks.
    return max( -1000.0, c.base + svsPart + saves_edge_part( castLevel - victimLevel ) );
}

static int saves_clamp_permille( double percent )
{
    percent = max( savesConfig.floor, min( savesConfig.ceiling, percent ) );
    return (int)lround( percent * 10 );
}

int saves_chance_at( int victimLevel, int castLevel, int saving_throw, int shift, int model )
{
    if (model == 1 && savesConfig.curveValid)
        return saves_clamp_permille( saves_curve( victimLevel, castLevel, -saving_throw ) + shift );

    int save = 40 + (victimLevel - castLevel) * 4
        - (saving_throw * 90) / max( 45, victimLevel ) + shift;
    return saves_legacy_permille( save );
}

bool is_save_apply( int location )
{
    return location == APPLY_SAVES || location == APPLY_SAVING_ROD || location == APPLY_SAVING_PETRI
        || location == APPLY_SAVING_BREATH || location == APPLY_SAVING_SPELL;
}

int saves_own_level_permille( int level, int saving_throw )
{
    if (saves_model( ) != 1)
        return -1;
    int lvl = std::max( 1, level );
    return saves_chance_at( lvl, lvl, saving_throw, 0, 1 );
}

int saves_floor_permille( int level, int saving_throw )
{
    if (saves_model( ) != 1)
        return -1;
    int lvl = std::max( 1, level );
    // A caster far enough above that any more levels change nothing.
    return saves_chance_at( lvl, lvl + 1000, saving_throw, 0, 1 );
}

int saves_edge_permille( int edge )
{
    if (saves_model( ) == 1 && savesConfig.curveValid)
        return (int)lround( -saves_edge_part( edge ) * 10 );
    return edge * 40;
}

DLString saves_permille_text( int permille )
{
    int d = abs( permille );
    if (d < 10)
        return "<1";
    return DLString( d / 10 ) + "." + DLString( d % 10 );
}

int saves_chance( short level, Character *victim, int dam_type, Character *ch, bitstring_t dam_flag, bool holyCraft )
{
    bool model1 = saves_model( ) == 1;
    int mlevel = victim->getModifyLevel( );
    int resist = immune_check( victim, dam_type, dam_flag );

    if (resist == RESIST_IMMUNE)
        return 1000;

    // Legacy shifts are mlevel/5, model 1 shifts are shift_base + mlevel/per_level_div.
    int shift = model1 ? saves_shift( mlevel ) : mlevel / 5;
    int save = 0;

    if (!model1)
        save = 40 + (mlevel - level) * 4 -
            (victim->saving_throw * 90) / max( 45, mlevel );

    if (IS_AFFECTED(victim,AFF_BERSERK))
        save += shift;

    if (resist == RESIST_RESISTANT)
        save += shift;
    else if (resist == RESIST_VULNERABLE)
        save -= shift;

    if (holyCraft)
        save -= shift;

    if (dam_type == DAM_CHARM) {
        int cha_vict = victim->getCurrStat(STAT_CHA);
        int cha_diff = ch ? ch->getCurrStat(STAT_CHA) - cha_vict : 0;

        if (model1) {
            save -= cha_diff * savesConfig.charmPerCha;

            if (!victim->is_npc( ) && cha_vict < savesConfig.charmLowCha)
                save -= savesConfig.charmLowChaBase + mlevel / savesConfig.charmLowChaPerLevelDiv;
        }
        else {
            save -= cha_diff * 2;

            if (!victim->is_npc( ) && cha_vict < 18)
                save -= mlevel / 5;
        }
    }

    // Model 1: the shifts so far ride on the curve. Caster hooks see the running chance
    // in percent either way and their edit is kept as a shift.
    double curve = model1 ? saves_curve( mlevel, level, -victim->saving_throw ) : 0;
    int running = model1 ? (int)lround( curve ) + save : save;
    int before = running;

    if (ch)
        for (auto &paf: ch->affected.findAllWithHandler())
            if (paf->type->getAffect())
                paf->type->getAffect( )->onSaves(
                    SpellTarget::Pointer(NEW, ch), paf, victim, running, dam_type);

    if (!model1)
        return saves_legacy_permille( running );

    return saves_clamp_permille( curve + save + (running - before) );
}

/*
 * Compute a saving throw.
 * Negative apply's make saving throw better.
 * The hint and holy craft rolls run before the chance, in the legacy order.
 */
bool saves_spell( short level, Character *victim, int dam_type, Character *ch, bitstring_t dam_flag, bool verbose )
{
    int resist = immune_check(victim, dam_type, dam_flag);

    // Model 1 passes DAMF_MAGIC/DAMF_PRAYER on every spell save, so res/vuln spell can be
    // what fires the hint. Then the damage noun would be wrong: name magic instead.
    bool byMagic = saves_model( ) == 1
        && (resist == RESIST_RESISTANT || resist == RESIST_VULNERABLE)
        && immune_check(victim, dam_type, dam_flag & ~(DAMF_MAGIC|DAMF_PRAYER|DAMF_SPELL)) != resist;

    switch(resist) {
        case RESIST_IMMUNE:
            if (ch && verbose && save_hint_once( victim )) {
                if (ch != victim)
                    ch->pecho(_("%^N1, похоже, никак не сможет навредить %C3."), damage_noun(dam_type, viewerLang(ch)).c_str(), victim);
                else
                    ch->pecho(_("%^N1, похоже, никак не сможет навредить тебе."), damage_noun(dam_type, viewerLang(ch)).c_str());
            }
            return true;
        case RESIST_RESISTANT:
            if (ch && verbose && number_percent( ) < gsn_spell_craft->getEffective( ch )
                && save_hint_once( victim )) {
                if (byMagic) {
                    if (ch != victim)
                        ch->pecho(_("Магия {1{Gочень слабо{2 влияет на %C4."), victim);
                    else
                        ch->pecho(_("Магия {1{Gочень слабо{2 влияет на тебя."));
                }
                else if (ch != victim)
                    ch->pecho(_("%^N1 {1{Gочень слабо{2 влияет на %C4."), 
                        damage_noun(dam_type, viewerLang(ch)).c_str(), victim);
                else 
                    ch->pecho(_("%^N1 {1{Gочень слабо{2 влияет на тебя."), 
                        damage_noun(dam_type, viewerLang(ch)).c_str());
            }
            break;
        case RESIST_VULNERABLE:
            if (ch && verbose && number_percent( ) < gsn_spell_craft->getEffective( ch )
                && save_hint_once( victim )) {
                if (byMagic) {
                    if (ch != victim)
                        ch->pecho(_("Магия {1{Rособо пагубно{2 влияет на %C4."), victim);
                    else
                        ch->pecho(_("Магия {1{Rособо пагубно{2 влияет на тебя."));
                }
                else if (ch != victim)
                    ch->pecho(_("%^N1 {1{Rособо пагубно{2 влияет на %C4."), 
                        damage_noun(dam_type, viewerLang(ch)).c_str(), victim);
                else
                    ch->pecho(_("%^N1 {1{Rособо пагубно{2 влияет на тебя."), 
                        damage_noun(dam_type, viewerLang(ch)).c_str());
            }
            break;
    }

    bool holyCraft = false;

    if (ch && IS_GOOD(ch) && IS_EVIL(victim))
        if (number_percent( ) < gsn_holy_craft->getEffective( ch )) {
            holyCraft = true;
            gsn_holy_craft->improve( ch, true );
        }

    int chance = saves_chance( level, victim, dam_type, ch, dam_flag, holyCraft );
    bool saved;

    if (saves_model( ) == 1)
        saved = number_range( 1, 1000 ) <= chance;
    else
        saved = number_percent( ) * 10 <= chance;

    // A fencer in the spell stance who shrugs off a player's spell may daze
    // the caster: the onSpellSaved Fenia trigger (dreamland_fenia
    // global/onSpellSaved/fencer) owns the rule and its cap. An area spell
    // saves once per victim, so the cap matters there.
    if (saved && ch && ch != victim && !ch->is_npc( ) && !victim->is_npc( )
            && victim->isAffected( gsn_spell_stance ))
        gprog( "onSpellSaved", "CC", victim, ch );

    return saved;
}

/*
 * Fenia spell scripts in flight. A Fenia vict.saves_spell() call has no skill of its own,
 * so under model 1 it takes DAMF_MAGIC or DAMF_PRAYER from the innermost running spell,
 * decided the way savesSpell() decides it. A value stack, not a pointer chain into stack
 * frames, so a scheduler thread that outlives its spell can never leave a dangling top.
 */
static std::vector<bitstring_t> savesSpellFlags;

SavesSpellScope::SavesSpellScope( Spell *spell, Character *caster )
{
    bool prayer = spell && caster && spell->isPrayer( caster );
    savesSpellFlags.push_back( prayer ? DAMF_PRAYER : DAMF_MAGIC );
}

SavesSpellScope::~SavesSpellScope( )
{
    if (!savesSpellFlags.empty( ))
        savesSpellFlags.pop_back( );
}

static int procCastDepth = 0;

ProcCastScope::ProcCastScope( )
{
    procCastDepth++;
}

ProcCastScope::~ProcCastScope( )
{
    if (procCastDepth > 0)
        procCastDepth--;
}

bool spell_proc_cast( )
{
    return procCastDepth > 0;
}

bitstring_t saves_default_damflag( )
{
    if (saves_model( ) != 1 || savesSpellFlags.empty( ))
        return DAMF_OTHER;

    return savesSpellFlags.back( );
}

void attack_caster( Character *caster, Character *victim )
{
    if (victim && victim != caster && victim->master != caster) 
        if (victim->in_room == caster->in_room && victim->fighting == 0
            && victim->position > POS_SLEEPING && !victim->isDead( ))
        {
            multi_hit( victim, caster );
        }
}

void area_message( Character *ch, const DLString &msg, bool everywhere )
{
    Character *wch;

    for (wch = char_list; wch; wch = wch->next) {
        if (wch == ch)
            continue;
        
        if (wch->in_room->area != ch->in_room->area)
            continue;

        if (wch->in_room == ch->in_room)
            continue;
            
        if (!IS_AWAKE(wch))
            continue;
            
        if (!everywhere && !RoomUtils::isOutside(wch))
            continue;
        
        wch->pecho( msg );
    }
}

/*
 * Spell sounds (spell/sounds.json): "spells" maps a skill name to a library
 * slot, "unique" lists the slots of signature spells, "fizzle" is the failed
 * cast. The client picks a variant of each slot, so only base names live here.
 */
struct SpellSoundsConfig {
    std::map<DLString, DLString> slots;
    std::set<DLString> unique;
    DLString fizzle;
};

static SpellSoundsConfig spellSounds;

CONFIGURABLE_LOADED(spell, sounds)
{
    SpellSoundsConfig cfg;

    if (value.isObject( )) {
        const Json::Value &spells = value["spells"];
        if (spells.isObject( ))
            for (const auto &name: spells.getMemberNames( )) {
                // Cast sounds play on the client's spell voice; an alert or
                // combat slot here would fake a status cue, so refuse it.
                DLString slot = spells[name].isString( ) ? spells[name].asString( ) : "";
                if (slot.find( "spell/" ) != 0) {
                    LogStream::sendError( ) << "spell/sounds: skipping '" << name << "', slot '" << slot << "' is not spell/..." << endl;
                    continue;
                }
                cfg.slots[name] = slot;
            }

        const Json::Value &unique = value["unique"];
        if (unique.isArray( ))
            for (const auto &u: unique)
                if (u.isString( ))
                    cfg.unique.insert( u.asString( ) );

        if (value["fizzle"].isString( ))
            cfg.fizzle = value["fizzle"].asString( );
    }

    spellSounds = cfg;
}

/* Volumes: the caster hears every own cast, so softer than the victim, for
 * whom the sound is the news. Priorities decide which sound the client's one
 * spell voice keeps when two arrive together. */
static const int SPELL_SOUND_VOL_CASTER = 70;
static const int SPELL_SOUND_VOL_VICTIM = 100;
static const int SPELL_SOUND_VOL_ROOM = 60;
static const int SPELL_SOUND_PRIO_OWN = 40;
static const int SPELL_SOUND_PRIO_VICTIM = 50;
static const int SPELL_SOUND_PRIO_UNIQUE = 60;
static const int SPELL_SOUND_PRIO_FIZZLE = 30;

static DLString spell_sound_slot( Spell *spell )
{
    auto s = spellSounds.slots.find( spell->getSkill( )->getName( ) );
    return s == spellSounds.slots.end( ) ? DLString::emptyString : s->second;
}

SpellSound::SpellSound( Spell *spell, Character *ch, SpellTarget::Pointer target, bool audible )
    : slot( audible ? spell_sound_slot( spell ) : DLString::emptyString )
{
    if (slot.empty( ))
        return;

    bool unique = spellSounds.unique.count( slot ) > 0;
    int ownPriority = unique ? SPELL_SOUND_PRIO_UNIQUE : SPELL_SOUND_PRIO_OWN;

    // A scream is the victim's voice, the same for everyone who hears it.
    victim = target->type == SpellTarget::CHAR ? target->victim : 0;
    if (victim)
        slot = msp_voice( slot, victim );

    msp_sound( ch, slot, SPELL_SOUND_VOL_CASTER, 1, ownPriority );

    if (victim && victim != ch && !victim->is_npc( ) && victim->desc)
        listeners.push_back( { victim->desc, victim, SPELL_SOUND_VOL_VICTIM,
                               unique ? SPELL_SOUND_PRIO_UNIQUE : SPELL_SOUND_PRIO_VICTIM } );

    // Bystanders hear what reaches them too (a room spell) and their own
    // group's casts; any other cast in a crowded fight stays text only.
    bool roomWide = target->type == SpellTarget::ROOM;
    for (Character *rch = ch->in_room->people; rch; rch = rch->next_in_room) {
        if (rch == ch || rch == victim || rch->is_npc( ) || !rch->desc)
            continue;

        if (roomWide || is_same_group( rch, ch ))
            listeners.push_back( { rch->desc, rch, SPELL_SOUND_VOL_ROOM, ownPriority } );
    }

    for (auto &l: listeners)
        alerts.add( l.d );
}

static bool descriptor_alive( Descriptor *d )
{
    for (Descriptor *x = descriptor_list; x; x = x->next)
        if (x == d)
            return true;

    return false;
}

/* Run may kill, move or disconnect a listener, so the stored pointers are
 * only compared: the character is reached through a connection that is still
 * open and still plays the same character. */
void SpellSound::landed( bool victimDied )
{
    for (auto &l: listeners) {
        if (victimDied && l.ch == victim)
            continue;

        if (alerts.heard( l.d ) || !descriptor_alive( l.d ))
            continue;

        Character *lch = l.d->character;
        if (lch != l.ch || !IS_AWAKE(lch))
            continue;

        msp_sound( l.d, slot, l.volume, 1, l.priority );
    }
}

void spell_fizzle_sound( Character *ch )
{
    if (!spellSounds.fizzle.empty( ))
        msp_sound( ch, spellSounds.fizzle, SPELL_SOUND_VOL_CASTER, 1, SPELL_SOUND_PRIO_FIZZLE );
}

bool mprog_spell( Character *victim, Character *caster, Skill::Pointer skill, bool before )
{
    const char *sname = skill->getName().c_str();
    FENIA_CALL( victim, "Spell", "Csi", caster, sname, before );
    FENIA_NDX_CALL( victim->getNPC( ), "Spell", "CCsi", victim, caster, sname, before );
    BEHAVIOR_CALL( victim->getNPC( ), spell, caster, skill->getIndex(), before );
    return false;
}

void mprog_cast( Character *caster, SpellTarget::Pointer target, Skill::Pointer skill, bool before )
{
    // Call Fenia progs only once.
    if (before == false) {
        const char *sname = skill->getName().c_str();
        for (Character *rch = caster->in_room->people; rch; rch = rch->next_in_room) {
            FENIA_VOID_CALL( rch, "Cast", "Cs", caster, sname );
            FENIA_NDX_VOID_CALL( rch->getNPC( ), "Cast", "CCs", rch, caster, sname );
        }
    }

    BEHAVIOR_VOID_CALL( caster->getNPC( ), cast, target, skill->getIndex(), before );

}

/*
 *
 */
bool spell_nocatch( int sn, int level, Character *ch, SpellTarget::Pointer target, int flags )
{
    Spell::Pointer spell; 
    Skill *skill;

    if (!( skill = SkillManager::getThis( )->find( sn ) ))
        return false;

    if (!( spell = skill->getSpell( ) ))
        return false;

    return spell_nocatch(spell, level, ch, target, flags);
}

bool spell_nocatch( Spell::Pointer &spell, int level, Character *ch, SpellTarget::Pointer target, int flags )
{
    if (!target || !spell)
        return false;

    Skill::Pointer skill = spell->getSkill();

    if (IS_SET(flags, FSPELL_OBSTACLES)) {
        if (ch->isAffected( gsn_shielding ) && number_percent( ) > 50) {
            ch->pecho(_("Ты пытаешься сотворить заклинание, но изолирующий экран блокирует тебя."));
            ch->recho(_("%1$^C1 пыта%1$nется|ются сотворить заклинание, но изолирующий экран блокирует %1$P2."), ch);
            return false;
        }

        if (ch->isAffected( gsn_garble ) && number_percent( ) > 50) {
            ch->pecho(_("Твой язык заплетается, и ты не можешь как следует произнести заклинание."));
            ch->recho(_("Язык %1$C2 заплетается, и %1$P1 не мо%1$nжет|гут как следует произнести заклинание."), ch);        
            return false;
        }
        
        if (ch->isAffected( gsn_deafen ) && number_percent( ) > 50) {
            ch->pecho(_("Глухота мешает тебе как следует произнести заклинание."));
            ch->recho(_("Глухота мешает %1$C3 как следует произнести заклинание."), ch);        
            return false;
        }    

        if (target->type == SpellTarget::CHAR
             && target->victim->in_room != ch->in_room
             && !ch->can_see( target->victim ))
            return false;

        if (spell->getPosition() > ch->position)
            return false;
    }

    // Scrolls, wands and spoken casts sound; weapon procs and quiet script casts don't.
    bool audible = IS_SET(flags, FSPELL_VERBOSE | FSPELL_SOUND);

    if (IS_SET(ch->in_room->room_flags, ROOM_NO_CAST)) {
        ch->pecho(_("Эта местность поглощает и блокирует твое заклинание."));
        ch->recho(_("%1$^C1 пыта%1$nется|ются сотворить заклинание, но что-то в этой местности блокирует %1$P2."), ch);
        if (audible)
            spell_fizzle_sound( ch );
        return false;
    }

    if (IS_SET(flags, FSPELL_MANA)) {
        int mana = skill->getMana( ch ) / 2;

        if (ch->mana < mana)
            return false;
        else
            ch->mana -= mana;
    }

    bool fForbidCasting = false;
    bool fForbidReaction = false;
    bool offensive = spell->getSpellType( ) == SPELL_OFFENSIVE;

    if (IS_SET(flags, FSPELL_VERBOSE))
        spell->utter( ch, target->victim );

    // The caster's own lag: mob AI casts here without going through interpret.
    if (IS_SET(flags, FSPELL_WAIT)) {
        InterpretActorGuard guard( ch );
        ch->setWait( spell->getBeats(ch) );
    }

    if (IS_SET(flags, FSPELL_CHECK_SAFE) && offensive && target->victim) {
        if (is_safe_attack(ch, target->victim))
            return false;
    }

    if (IS_SET(flags, FSPELL_CHECK_GROUP) && offensive && target->victim) {
        if (is_same_group(ch, target->victim))
            return false;
    }

    if (IS_SET(flags, FSPELL_BANE) && spell->spellbane( ch, target->victim )) {
        if (audible)
            spell_fizzle_sound( ch );
        return false;
    }
   
    if (!IS_SET(flags, FSPELL_NOTRIGGER)) {
        if (target->type == SpellTarget::CHAR && target->victim)
            fForbidCasting = mprog_spell( target->victim, ch, skill, true );
        
        mprog_cast( ch, target, skill, true );
    }

    if (!fForbidCasting) {
        SpellSound sound( spell.getPointer( ), ch, target, audible );
        try {
            spell->run( ch, target, level );
        } catch (const VictimDeathException &) {
            sound.landed( true );
            throw;
        }
        sound.landed( );
    }

    if (!IS_SET(flags, FSPELL_NOTRIGGER)) {
        if (target->type == SpellTarget::CHAR && target->victim)
            fForbidReaction = mprog_spell( target->victim, ch, skill, false );

        mprog_cast( ch, target, skill, false );
    }

    if (fForbidReaction)
        return true;

    if (IS_SET(flags, FSPELL_ATTACK_CASTER) && offensive && target->victim) {
        attack_caster(ch, target->victim);
    }

    return true;
}

bool spell( int sn, int level, Character *ch, SpellTarget::Pointer target, int flags )
{
    try { 
        return spell_nocatch(sn, level, ch, target, flags);
    } catch (const VictimDeathException &e) {
        return true;
    }
}

bool spell( int sn, int level, Character *ch, Character *victim, int flags )
{
    return spell( sn, level, ch, SpellTarget::Pointer( NEW, victim ), flags );
}
bool spell_nocatch( int sn, int level, Character *ch, Character *victim, int flags )
{
    return spell_nocatch( sn, level, ch, SpellTarget::Pointer( NEW, victim ), flags );
}
bool spell( int sn, int level, Character *ch, Object *obj )
{
    return spell( sn, level, ch, SpellTarget::Pointer( NEW, obj ) );
}
bool spell( int sn, int level, Character *ch, Room *room )
{
    return spell( sn, level, ch, SpellTarget::Pointer( NEW, room ) );
}
bool spell( int sn, int level, Character *ch, char *arg )
{
    return spell( sn, level, ch, SpellTarget::Pointer( NEW, arg ) );
}

/*
 * cast a spell using pills or potions
 */
void spell_by_item( Character *ch, Object *obj, bool oathPaid, bool burned )
{
    for (int i = 1; i <= 4; i++) {
        Skill *skill;
        Spell::Pointer spell;
        SpellTarget::Pointer result( NEW );
        int target;

        // Slot 0 is the "none" skill: an empty slot, not a bad spell.
        if (obj->valueByIndex(i) <= 0)
            continue;

        skill = SkillManager::getThis( )->find( obj->valueByIndex(i) );

        if (!skill)
            continue;

        if (burned && !rage_natural_spell( skill->getName( ) ))
            continue;

        spell = skill->getSpell( );
        
        if (!spell) {
            LogStream::sendError( ) << "obj [" << obj->pIndexData->vnum << "] has bad spell #" << i << endl;
            continue;
        }
        
        target = spell->getTarget( );

        if (IS_SET(target, TAR_IGNORE|TAR_CREATE_OBJ|TAR_CREATE_MOB)) {
            result->type = SpellTarget::NONE;
            result->arg = DLString::emptyString;
        }
        else if (IS_SET(target, TAR_ROOM|TAR_PEOPLE)) {
            result->type = SpellTarget::ROOM;
            result->room = ch->in_room;
        }
        else if (IS_SET(target, TAR_CHAR_SELF)) {
            result->type = SpellTarget::CHAR;
            result->victim = ch;
        }
        else if (IS_SET(target, TAR_CHAR_ROOM)) {
            result->type = SpellTarget::CHAR;

            if (spell->getSpellType( ) == SPELL_OFFENSIVE && ch->fighting)
                result->victim = ch->fighting;
            else
                result->victim = ch;
        }
        else {
            LogStream::sendError( ) << "obj [" << obj->pIndexData->vnum << "] has bad spell target #" << i << endl;
            continue;
        }
        

        // A Battlerager's own potion already paid the oath (rage_own_magic at quaff/eat).
        bool ownOath = oathPaid && (result->victim == ch || result->type == SpellTarget::ROOM);

        try {
            if (ownOath || !spell->spellbane( ch, result->victim )) {
                bool fForbidCasting = false;

                if (result->type == SpellTarget::CHAR && result->victim)
                    fForbidCasting = mprog_spell( result->victim, ch, skill, true );
        
                mprog_cast( ch, result, skill, true );

                if (!fForbidCasting)
                    spell->run( ch, result, obj->value0() );

                if (result->type == SpellTarget::CHAR && result->victim)
                    mprog_spell( result->victim, ch, skill, false );

                mprog_cast( ch, result, skill, false );
            }
        } catch (const VictimDeathException &e) {
            break;
        }
    }
}

/*
 * Swallow a pill: the Fenia 'eat' command (ch.usePill) and 'use'. Natural
 * remedies work for everyone, Battleragers included; other spells on a pill
 * are magic to the oath.
 */
void use_pill( Character *ch, Object *obj )
{
    bool magic = rage_pill_magic( obj );

    if (!ch->is_immortal( )) {
        if (ch->isAffected( gsn_manacles )) {
            ch->pecho(_("Ты не можешь принимать снадобья в кандалах."));
            return;
        }

        if (magic && !rage_magic_allowed( ch, RAGE_POTION )) {
            rage_magic_refuse( ch );
            return;
        }

        if (!ch->is_npc( ))
            for (int i = 0; i < desireManager->size( ); i++)
                if (!desireManager->find( i )->canEat( ch->getPC( ) ))
                    return;

        if (get_wear_level( ch, obj ) > ch->getRealLevel( )) {
            ch->pecho(_("Тебе надо подрасти, чтобы заглотить это."));
            return;
        }
    }

    oldact(_("$c1 ест $o4."),  ch, obj, 0, TO_ROOM);
    oldact(_("Ты ешь $o4."), ch, obj, 0, TO_CHAR);
    if (ch->fighting != 0)
        ch->setWaitViolence( 3 );

    if (!rage_member( ch ))
        spell_by_item( ch, obj );
    else
        spell_by_item( ch, obj, true, magic && rage_own_magic( ch ) );

    if (ch->is_adrenalined( ) || ch->fighting)
        ch->setWaitViolence( 2 );

    if (oprog_eat( obj, ch ))
        return;

    extract_obj( obj );
}

/*
 * Model 1 (fight/saves.json "dispel"): base + per_level per level of difference, clipped
 * to min..max. With edge_span/edge_tau the difference saturates instead:
 * base +- edge_span x (1 - e^(-|diff| / edge_tau)), then the same clip. An own debuff is an affect whose sources list the dispeller, sitting on
 * somebody else: e.g. dispel affects cast on an enemy you put to sleep. Only the dispel
 * part of the chance is scaled by own_debuff_pct, so your own debuffs come off less often.
 * Fenia affects record a source only when the script sets af.source.
 */
int savesDispelChance( int dis_level, int spell_level )
{
    const saves_config_t &c = savesConfig;

    if (saves_model( ) != 1 || !c.dispelValid)
        return URANGE( 5, 50 + (spell_level - dis_level) * 5, 95 );

    int diff = spell_level - dis_level;
    int save;

    if (c.dispelEdgeValid) {
        double part = c.dispelEdgeSpan * (1.0 - exp( -abs( diff ) / c.dispelEdgeTau ));
        save = (int)lround( c.dispelBase + (diff >= 0 ? part : -part) );
    }
    else
        save = c.dispelBase + diff * c.dispelPerLevel;

    return URANGE( c.dispelMin, save, c.dispelMax );
}

bool savesDispel( int dis_level, int spell_level, int duration, bool ownDebuff )
{
    int save;

    /* impossible to dispel permanent effects */
    if (duration == -2 ) return 1;
    if (duration == -1 ) spell_level += 5;

    if (saves_model( ) == 1 && savesConfig.dispelValid) {
        const saves_config_t &c = savesConfig;

        save = savesDispelChance( dis_level, spell_level );

        if (ownDebuff)
            save = 100 - (100 - save) * c.dispelOwnDebuffPct / 100;

        return number_range( 1, 100 ) <= save;
    }

    save = 50 + (spell_level - dis_level) * 5;
    save = URANGE( 5, save, 95 );
    return number_percent( ) < save;
}

/*
 * One roll per affect type, however many entries (applies) it has: frenzy's four
 * entries used to roll four times per call. The roll goes against the strongest
 * entry that can be dispelled at all (permanent gear copies, duration -2, never
 * can), and that entry's duration and sources count. A held roll wears every
 * such entry of the type the same way, never below level 1. worn, when given,
 * goes up by one when the affect held and lost levels.
 */
bool checkDispel( int dis_level, Character *victim, int sn, Character *dispeller, int *worn )
{
    Affect *top = 0;

    for (auto af: victim->affected)
        if (af->type == sn && af->duration != -2 && (!top || af->level > top->level))
            top = af;

    if (!top)
        return false;

    // Decision 9 is about your own debuffs on the enemy: cancelling your own sleep
    // or calm off a groupmate gets no penalty.
    bool ownDebuff = dispeller && dispeller != victim
        && !is_same_group( dispeller, victim )
        && top->sources.contains( AffectSource( dispeller ) );

    if (!savesDispel(dis_level,top->level,top->duration,ownDebuff)) {
        AffectHandler::Pointer handler = skillManager->find( sn )->getAffect( );
        
        if (handler) {
            handler->onDispel(SpellTarget::Pointer(NEW, victim), top);
            handler->onRemove(SpellTarget::Pointer(NEW, victim), top);
        }

        affect_strip(victim,sn);            
        return true;
    }

    int wear;
    if (saves_model( ) != 1 || !savesConfig.dispelValid)
        wear = 1;
    else if (dispeller && !dispeller->is_npc( ))
        wear = savesConfig.dispelFailWearPlayer;
    else
        wear = number_percent( ) <= savesConfig.dispelFailWearNpcPct ? 1 : 0;

    bool dimmed = false;
    if (wear > 0)
        for (auto af: victim->affected)
            if (af->type == sn && af->duration != -2 && af->level > 1) {
                af->level = max( 1, af->level - wear );
                dimmed = true;
            }

    if (dimmed && worn)
        (*worn)++;

    return false;
}

bool is_safe_spell(Character *ch, Character *victim, bool area )
{
    if (ch == victim && !area)
        return true;

    if (victim->is_immortal() &&  area)
        return true;

    if (is_same_group(ch,victim) && area)
        return true;

    if (ch == victim && area && ch->in_room->getSectorType() == SECT_INSIDE)
        return true;

    if ((RIDDEN(ch) == victim || MOUNTED(ch) == victim) && area)
        return true;

    return is_safe(ch,victim);
}
