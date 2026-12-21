/* $Id: wordeffect.h,v 1.1.2.1 2007/05/02 02:52:33 rufina Exp $
 *
 * ruffina, 2005
 */
#ifndef __WORDEFFECT_H__
#define __WORDEFFECT_H__

#include "xmlvariablecontainer.h"
#include "xmlstring.h"
#include "xmlmultistring.h"
#include "xmlinteger.h"
#include "xmlboolean.h"
#include "fenia/wrappertarget.h"
#include "lang.h"

class Character;
class PCharacter;
class Object;

class WordEffect : public XMLVariableContainer, public WrapperTarget {
XML_OBJECT
public:
    typedef ::Pointer<WordEffect> Pointer;

    WordEffect( );

    virtual bool run( PCharacter *, Character * ) const;
    virtual bool run( PCharacter *, Object * ) const;

    int getFrequency( ) const;
    DLString getMeaning( lang_t lang = LANG_DEFAULT ) const;
    bool isGlobal( ) const;
    bool isObject( ) const;
    bool isOffensive( ) const;

    // Phrase data of a lexicon language (see Language::hasLexicon): the phrase
    // in each script, the skill line and Guild rank that open it, whether it is
    // open with no rank, and what follows the phrase on the line. The old
    // tongues' words are random dictums, so their XML sets none of these and
    // every getter answers its empty default (and none of them is saved back).
    DLString getDictum( lang_t lang ) const;
    int getLearned( ) const;
    int getRank( ) const;
    bool isBasic( ) const;
    // "none", "char" or "text"; an unset target reads as "none".
    DLString getTargetKind( ) const;
    bool hasTextTarget( ) const;

    // Fenia wrapper identity. Word-effects have no persistent numeric id of
    // their own (they are per-language XML nodes keyed only by name), so the
    // language stamps each effect with its name and its language name at boot,
    // and getID() derives a stable, collision-checked id from that pair. Needed
    // for the Fenia wrapper to rebind persisted handlers across reboots.
    void setEffectIdentity( const DLString &language, const DLString &name );
    const DLString &getEffectName( ) const;
    const DLString &getLanguageName( ) const;
    long long getID( ) const;

protected:
    XML_VARIABLE XMLInteger frequency;
    XML_VARIABLE XMLMultiString meaning;
    XML_VARIABLE XMLBoolean global;
    XML_VARIABLE XMLBoolean object;
    XML_VARIABLE XMLBoolean offensive;
    XML_VARIABLE XMLMultiString dictum;
    XML_VARIABLE XMLIntegerNoEmpty learned;
    XML_VARIABLE XMLIntegerNoEmpty rank;
    XML_VARIABLE XMLBooleanNoFalse basic;
    XML_VARIABLE XMLStringNoEmpty target;

    // Runtime identity, not serialized -- stamped from the owning language.
    DLString languageName;
    DLString effectName;
};

#endif
