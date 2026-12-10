/* $Id: magic.h,v 1.1.2.7 2008/04/28 23:31:01 rufina Exp $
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
 *  Original Diku Mud copyright (C) 1990, 1991 by Sebastian Hammer,           *
 *  Michael Seifert, Hans Henrik St{rfeldt, Tom Madsen, and Katja Nyboe.   *
 *                                                                           *
 *  Merc Diku Mud improvments copyright (C) 1992, 1993 by Michael           *
 *  Chastain, Michael Quan, and Mitchell Tse.                                   *
 *                                                                           *
 *  In order to use any part of this Merc Diku Mud, you must comply with   *
 *  both the original Diku license in 'license.doc' as well the Merc           *
 *  license in 'license.txt'.  In particular, you may not remove either of *
 *  these copyright notices.                                                   *
 *                                                                           *
 *  Much time and thought has gone into this software and you are           *
 *  benefitting.  We hope that you share your changes too.  What goes           *
 *  around, comes around.                                                   *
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

#ifndef _MAGIC_H_
#define _MAGIC_H_

#include "bitstring.h"
#include "dlstring.h"
#include <vector>
#include "msp.h"

class Character;
class Object;
class Room;
class SpellTarget;
class Spell;

bool saves_spell( short level, Character *victim, int dam_type, Character *ch = NULL, bitstring_t dam_flag = 0, bool verbose = true );

/** Effective saves model from fight/saves.json: 0 legacy, 1 curve. */
int saves_model( );

/** fight/saves.json boss_reroll: true if victim is an NPC of a top tier that rolls
 *  a failed save against this spell a second time. */
bool saves_boss_reroll( Character *victim, const DLString &spellName );

/** Save chance in permille as saves_spell rolls it: no RNG, no messages, no skill improve.
 *  holyCraft = the caller's holy craft roll landed. Caster onSaves hooks are included. */
int saves_chance( short level, Character *victim, int dam_type, Character *ch, bitstring_t dam_flag, bool holyCraft );

/** The five applies that all feed saving_throw. */
bool is_save_apply( int location );

/** Chance in permille to resist a spell cast at one's own level with this
 *  saving_throw, on the model 1 curve; -1 off the curve (model 0). Players see
 *  saves only this way (Kit 2026-11-06). */
int saves_own_level_permille( int level, int saving_throw );

/** The lowest chance in permille to resist a spell for a victim of this level and
 *  saving_throw, against a caster any number of levels above; -1 off the curve. */
int saves_floor_permille( int level, int saving_throw );

/** How much a caster's level edge over the victim moves the save, in permille, before
 *  the floor and ceiling. Negative edge = the victim saves more often. */
int saves_edge_permille( int edge );

/** A permille change as players read it: "1.5", or "<1" under 1%. Sign dropped. */
DLString saves_permille_text( int permille );

/** Save chance in permille from bare numbers. saving_throw is the character field
 *  (negative is better), shift is in percent. model 1 falls back to 0 if not configured. */
int saves_chance_at( int victimLevel, int castLevel, int saving_throw, int shift, int model );

/** While alive, a Fenia vict.saves_spell() without a dam_flag defaults to this spell's
 *  DAMF_MAGIC or DAMF_PRAYER under saves model 1. Set around Fenia spell scripts. */
class SavesSpellScope {
public:
    SavesSpellScope( Spell *spell, Character *caster );
    ~SavesSpellScope( );
    SavesSpellScope( const SavesSpellScope & ) = delete;
    SavesSpellScope &operator = ( const SavesSpellScope & ) = delete;
};

/** DAMF_OTHER under model 0 or outside a spell script, else the running spell's flag. */
bitstring_t saves_default_damflag( );

/** While alive, spells run as an item's combat proc (ocombatcast_fight), not as a
 *  cast: the Fenia spell context answers 'proc' true, so a preRun hook can let a
 *  proc through free of a price meant for casting. */
class ProcCastScope {
public:
    ProcCastScope( );
    ~ProcCastScope( );
    ProcCastScope( const ProcCastScope & ) = delete;
    ProcCastScope &operator = ( const ProcCastScope & ) = delete;
};

/** True inside a ProcCastScope. */
bool spell_proc_cast( );

void attack_caster( Character *caster, Character *victim );
void area_message( Character *ch, const DLString &msg, bool everywhere );

#define    FSPELL_BANE      (A)
#define    FSPELL_VERBOSE   (B)
#define    FSPELL_WAIT      (C)
#define    FSPELL_OBSTACLES (D)
#define    FSPELL_MANA      (E)
#define    FSPELL_NOTRIGGER (F)
#define    FSPELL_ATTACK_CASTER (G)
#define    FSPELL_CHECK_SAFE    (H)
#define    FSPELL_CHECK_GROUP   (I)
#define    FSPELL_SOUND         (J)

/**
 * The cast sound from spell/sounds.json: one per cast, never per bolt or per
 * victim of a room spell. Build it right before spell->run: the caster hears
 * it at once. Call landed() after run: the player victim, and players in the
 * caster's room when the spell covers the room or the caster is in their
 * group, hear it then if still awake and the spell rang no affect alert for
 * them. Spells missing from the map are silent.
 */
class SpellSound {
public:
    SpellSound( Spell *spell, Character *ch, ::Pointer<SpellTarget> target, bool audible = true );
    SpellSound( const SpellSound & ) = delete;
    SpellSound &operator = ( const SpellSound & ) = delete;

    /** Send the deferred sounds. On a killing cast the dead victim is
     *  skipped: they get the death knell, the room still hears the blow. */
    void landed( bool victimDied = false );

private:
    struct Listener {
        Descriptor *d;
        Character *ch;
        int volume, priority;
    };

    DLString slot;
    Character *victim = 0; // compared only, never dereferenced after run
    std::vector<Listener> listeners;
    MspAlertWatch alerts;
};

/** A cast that failed or was blocked: spell/sounds.json "fizzle", caster only. */
void spell_fizzle_sound( Character *ch );

bool spell( int sn, int level, Character *ch, ::Pointer<SpellTarget>, int flags = 0 );
bool spell( int sn, int level, Character *ch, Character *victim, int flags = 0 );
bool spell_nocatch( int sn, int level, Character *ch, Character *victim, int flags = 0 );
bool spell( int sn, int level, Character *ch, Object *obj );
bool spell( int sn, int level, Character *ch, Room *room );
bool spell( int sn, int level, Character *ch, char *arg );
bool spell_nocatch( int sn, int level, Character *ch, ::Pointer<SpellTarget>, int flags = 0 );
bool spell_nocatch( ::Pointer<Spell> &spell, int level, Character *ch, ::Pointer<SpellTarget> target, int flags );

/** oathPaid: a Battlerager already rolled his aura for this item, his own aura does not block it again. */
/** oathPaid: a Battlerager paid the oath for this item. burned: the oath burned its magic,
 *  only natural remedies on a pill still work. */
void spell_by_item( Character *ch, Object *obj, bool oathPaid = false, bool burned = false );
void use_pill( Character *ch, Object *pill );

/** ownDebuff: the dispeller placed this affect on somebody else (fight/saves.json dispel.own_debuff_pct). */
bool savesDispel( int dis_level, int spell_level, int duration, bool ownDebuff = false );
/** Chance in percent that an affect of spell_level holds against a dispel of dis_level,
 *  before the duration and own-debuff adjustments. No roll. */
int savesDispelChance( int dis_level, int spell_level );
/** One dispel roll against affect sn on victim. worn: +1 when the affect held and wore down. */
bool checkDispel( int dis_level, Character *victim, int sn, Character *dispeller = 0, int *worn = 0 );

bool         is_safe_spell( Character *ch, Character *victim, bool area );

#endif
