/* $Id: basicskill.h,v 1.1.2.2.6.11 2010-09-05 13:57:11 rufina Exp $
 *
 * ruffina, 2005
 */
#ifndef __BASICSKILL_H__
#define __BASICSKILL_H__

#include "lang.h"
#include <map>
#include "xmlpointer.h"
#include "xmlvariablecontainer.h"
#include "xmlinteger.h"
#include "xmlstring.h"
#include "xmlboolean.h"
#include "xmltableelement.h"
#include "xmlinflectedstring.h"
#include "xmlflags.h"
#include "xmlmultistring.h"
#include "xmlglobalbitvector.h"

#include "skill.h"
#include "affecthandler.h"
#include "spell.h"
#include "skillcommand.h"
#include "skillhelp.h"

class MobSkillData;

class BasicSkill : public virtual Skill, 
                   public XMLTableElement,
                   public XMLVariableContainer 
{
XML_OBJECT
public:
    typedef ::Pointer<BasicSkill> Pointer;

    BasicSkill();

    virtual void loaded( );
    virtual void unloaded( );
    virtual const DLString & getName( ) const;
    virtual void setName( const DLString & );
    virtual const DLString &getRussianName( ) const;
    virtual const DLString& getNameFor( Character * ) const;
    virtual const DLString& getNameFor( lang_t lang ) const;
    virtual const DLString & getWebColumn( ) const;
    virtual DLString getWebLabel( lang_t lang ) const;
    virtual bool matchesStrict( const DLString &str ) const;
    virtual bool matchesUnstrict( const DLString &str ) const;
    virtual bool matchesSubstring( const DLString &str ) const;

    virtual SpellPointer getSpell( ) const;
    virtual AffectHandlerPointer getAffect( ) const;
    virtual SkillCommandPointer getCommand( ) const;
    virtual HelpArticlePointer getSkillHelp( ) const;
    virtual int getBeats(Character *ch = 0) const;
    virtual int getMana(Character *ch = 0) const;
    virtual int getMoves(Character *ch = 0) const;
    virtual int getHealthPenalty() const;
    virtual int getMovesPenalty() const;
    virtual int getManaPenalty() const;
    virtual const InflectedString &getDammsg( ) const;
    virtual int getRating( PCharacter * ) const;
    virtual bool isPassive() const;
    virtual bool isNegative() const;
    virtual bool isAutobuff() const;
    virtual GlobalBitvector & getGrants();
    virtual bool isValid( ) const
    {
        return true;
    }
    
    virtual int getEffective( Character * ) const;
    virtual int getAdept( PCharacter * ) const;
    void hintPractice( PCharacter *, int learned ) const;
    virtual void practice( PCharacter * ) const;
    virtual void improve( Character *, bool, Character *victim = NULL, int dam_type = -1, int dam_flags = 0 ) const;
    virtual int getMaximum( Character * ) const;
    virtual MobSkillData *getMobSkillData();

    // Online editing helpers.
    virtual bool accessFromString(const DLString &newValue, ostringstream &errBuf);
    virtual DLString accessToString() const;
    map<DLString, int> parseAccessTokens(const DLString &newValue, const GlobalRegistryBase *registry, ostringstream &errBuf) const;

    // Autohelp rendering.

    /** Format help article for 'other' skill. This method is overriden for most skill types. */
    virtual void show( PCharacter *, ostream & buf ) const;

    /** Output bonus/penalty to skill level. */
    DLString printLevelBonus(PCharacter *ch) const;
    DLString printSpellLevel(PCharacter *ch) const;
    
    /** Print wait state, targets and mana cost for a skill. */
    DLString printWaitAndMana(PCharacter *ch) const;

    /** Print out info about mobs-practicers for this skill. */
    DLString printPracticers(PCharacter *ch) const;

    XML_VARIABLE XMLMultiString name;
    XML_VARIABLE XMLMultiString webLabel;     // affect-panel short label, per language
    XML_VARIABLE XMLStringNoEmpty webColumn;  // pro|det|trv|enh|mal|cln|cd; empty = auto-classified
    XML_VARIABLE XMLBooleanNoFalse negative;  // the affect this skill hangs is a debuff -> red in 'aff'
    XML_VARIABLE XMLBooleanNoFalse autobuff;  // the autobuff button casts this self-buff on the caster
    XML_VARIABLE XMLInflectedString dammsg;
    XML_VARIABLE XMLIntegerNoEmpty beats;
    XML_VARIABLE XMLIntegerNoEmpty mana;
    XML_VARIABLE XMLIntegerNoEmpty move;
    XML_VARIABLE XMLIntegerNoEmpty manaPenalty, movesPenalty, healthPenalty;
    XML_VARIABLE XMLIntegerNoEmpty hard;
    XML_VARIABLE XMLFlagsNoEmpty   align, ethos;
    // Body requirements for NPCs (skill_req_flags): <bodyNeeds>weapon</bodyNeeds>
    XML_VARIABLE XMLFlagsNoEmpty   bodyNeeds;

    XML_VARIABLE XMLPointerNoEmpty<AffectHandler> affect;
    XML_VARIABLE XMLPointerNoEmpty<Spell> spell;
    XML_VARIABLE XMLPointerNoEmpty<SkillCommand> command;
    XML_VARIABLE XMLPointerNoEmpty<SkillHelp> help;

    // Affect types this (passive) skill grants as a permanent affect while
    // learned. <grants registry="skill">'detect trap'</grants>. See passive_refresh.
    XML_VARIABLE XMLGlobalBitvector grants;
};

#endif
