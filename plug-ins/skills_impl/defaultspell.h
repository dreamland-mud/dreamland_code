/* $Id: defaultspell.h,v 1.1.2.2.18.8 2008/07/04 12:05:08 rufina Exp $
 *
 * ruffina, 2004
 */
#ifndef        __DEFAULTSPELL_H__
#define        __DEFAULTSPELL_H__

#include "spell.h"
#include "skill.h"

#include "xmlvariablecontainer.h"
#include "xmlstring.h"
#include "xmlinteger.h"
#include "xmlflags.h"
#include "xmlenumeration.h"
#include "xmlboolean.h"
#include "xmlstringlist.h"

enum {
    TARGET_ERR_SUMMON_WHO = 1,
    TARGET_ERR_NOT_ON_OTHERS,
    TARGET_ERR_NO_TARGET_NEEDED,
    TARGET_ERR_CAST_ON_WHOM,
    TARGET_ERR_CAST_ON_WHAT,
    TARGET_ERR_CHAR_NOT_FOUND,
    TARGET_ERR_OBJ_NOT_FOUND,
    TARGET_ERR_TOO_FAR,
    TARGET_ERR_EXIT_NOT_FOUND
};

/**
 * Base implementation for all types of spells. Individual spells mostly override one of the
 * 'run' methods.
 */
class DefaultSpell : public Spell, public XMLVariableContainer
{
XML_OBJECT
public:
    typedef ::Pointer<DefaultSpell> Pointer;
    
    DefaultSpell( );

    virtual long long getID() const;
    
    virtual void setSkill( SkillPointer );
    virtual void unsetSkill( );
    virtual SkillPointer getSkill( ) const;

    virtual void run( Character *, SpellTargetPointer, int );             
    virtual void run( Character *, Character *, int, int ) { }
    virtual void run( Character *, ::Object *, int, int ) { }
    virtual void run( Character *, const DLString &arg, int, int ) { }
    virtual void run( Character *, Room *, int, int ) { }

    virtual bool preRun( Character *, SpellTargetPointer, int );

    virtual bool apply( Character *ch, SpellTargetPointer target, int level );
    virtual bool apply( Character *ch, Character *victim, int level) { return false; }
    virtual bool apply( Character *ch, ::Object *obj, int level) { return false; }
    virtual bool apply( Character *ch, const DLString &arg, int level) { return false; }
    virtual bool apply( Character *ch, Room *room, int level) { return false; }

    virtual int getMaxRange( Character * ) const;                
    virtual bool spellbane( Character *, Character * ) const;
    /** A room spell reaching vch: true when a Battlerager aura deflects it (per victim, half chance).
     *  Retaliation may throw VictimDeathException for the caster. */
    bool baneVictim( Character *ch, Character *vch ) const;

    // True if this (defensive) spell must be refused because the target -- a PC,
    // or a pet/charmy whose PC master -- has 'config nobuff' and the caster is a
    // third party (not self, not group, not same clan). See Trello 709 / Wolfram.
    virtual bool blockedByNobuff( Character *ch, Character *victim ) const;
    virtual void utter( Character *, Character *victim = 0 );
    virtual int getSpellLevel( Character *, SpellTargetPointer & );

    virtual SpellTargetPointer locateTargets( Character *, const DLString &, std::ostringstream & );
    virtual SpellTargetPointer locateTargetObject( Character *, const DLString &, std::ostringstream & );

    virtual int getBeats(Character *ch = 0) const;
    virtual int getMana( ) const;
    virtual int getTarget( ) const;
    virtual int getSpellType( ) const;
    virtual int getPosition() const;
    virtual bool isCasted( ) const;
    virtual bool isPrayer( Character * ) const;
    virtual bool checkPosition( Character * ) const;
    virtual bool properOrder( Character * ) const;

    bool targetIsObj() const;
    virtual bool targetIsRoom() const;
    bool targetIsChar() const;
    bool targetIsRanged() const;

    XML_VARIABLE XMLFlags   target; // possible spell targets, table target_table
    XML_VARIABLE XMLEnumeration   position; // required position to cast, table postion_table
    XML_VARIABLE XMLEnumeration   type; // offensive/defensive or neither, table spell_types
    XML_VARIABLE XMLBooleanNoTrue casted; // false if not a real spell
    XML_VARIABLE XMLBooleanNoTrue ranged; // false if can only be cast in the same room
    XML_VARIABLE XMLFlagsNoEmpty flags; // additional flags (magic/prayer)
    XML_VARIABLE XMLFlagsNoEmpty order; // who can order, table order_flags
    XML_VARIABLE XMLIntegerNoEmpty tier; // damage tier, from 1 (best) to 5
    XML_VARIABLE XMLEnumerationNoEmpty damtype; // damage type from damage_table
    XML_VARIABLE XMLFlagsNoEmpty damflags; // additional flags other than DAMF_SPELL
    XML_VARIABLE XMLStringList messages; // utterances

public:
    /** One index-aligned line triple out of a skill group's msgSelf/msgVict/msgRoom. */
    struct CastFlavour {
        DLString self, vict, room;
    };

protected:
    void collectFlavours( Character *ch, std::vector<CastFlavour> & ) const;
    void showFlavour( Character *ch, Character *victim, const CastFlavour & ) const;
    /** The old garbled-words line, still the fallback when no group has messages. */
    void utterGarbled( Character *ch );
    /** Let onlookers who beat their spell craft roll name the spell being cast. */
    void utterRecognized( Character *ch );

    Character * getCharSpell( Character *, const DLString &, int *, int *, ostringstream &errbuf );

    void baneMessage( Character *ch, Character *vch ) const;
    void baneDamage( Character *ch, Character *vch, int dam ) const;
    void baneAround( Character *ch, int failChance, int dam ) const;
    void baneForAssist( Character *ch, Character *vch ) const;
    bool baneAction( Character *ch, Character *bch, int failChance, int dam ) const;

    void utterPrayer(Character *ch);

    bool canPray(Character *ch, int &slevel);

    SkillPointer skill;
};

/**
 * The level ch casts this skill's spell at, given the char level mlevel: getSpellLevel
 * without its random procs (spell craft, mastering, the improved/holy rolls), without
 * magic concentrate and without messages. Class penalty, the prayer penalty of a char
 * with no religion, Shalafi, int/wis and skill level bonuses. 0 = no god answers the
 * prayer any more, the cast is refused. Used by slook and by the gear sage.
 */
int spell_level_steady( Character *ch, Skill *skill, int mlevel );

#endif
