/* $Id: language.h,v 1.1.2.11 2010-08-24 20:33:31 rufina Exp $
 *
 * ruffina, 2005
 */
#ifndef __LANGUAGE_H__
#define __LANGUAGE_H__

#include "lang.h"
#include "exception.h"
#include "enumeration.h"
#include "xmlmap.h"
#include "xmlvector.h"
#include "xmlinteger.h"
#include "xmlpointer.h"
#include "xmlflags.h"
#include "xmlstring.h"
#include "xmlmultistring.h"
#include "skill.h"
#include "affecthandler.h"
#include "spell.h"
#include "command.h"
#include "plugin.h"

class LangInfo;
typedef LangInfo RaceLangInfo;
typedef LangInfo ClassLangInfo;
class Word;
class WordContainer;
class WordEffect;
class Language;

class LanguageException : public Exception {
public:
    LanguageException( const Language &, const DLString & );
};

class LanguageHelp : public CommandHelp {
public:
    typedef ::Pointer<LanguageHelp> Pointer;

    virtual DLString getTitle(const DLString &label) const;
    virtual DLString getTitle(const DLString &label, lang_t lang) const;
    inline virtual const DLString & getType( ) const;
    static const DLString TYPE;

protected:
    virtual void getRawText( Character *, ostringstream & ) const;
};

inline const DLString & LanguageHelp::getType( ) const
{
    return TYPE;
}

class LanguageCommand : public Command {
XML_OBJECT
public:
    typedef ::Pointer<LanguageCommand> Pointer;

    virtual void run( Character *, const DLString & );
    virtual bool saveCommand() const;

    void setLanguage(::Pointer<Language> language);
    void unsetLanguage();
    ::Pointer<Language> getLanguage() const;

protected:    
    // located: the word run() already looked up (an empty one when the
    // lookup failed), with its container, so the lookup and a language's
    // gate are not asked twice. NULL: doUtter looks the word up itself.
    void doUtter( PCharacter *, DLString &, DLString &,
                  const Word *located = NULL, WordContainer *container = NULL ) const;
    void doInit( PCharacter *, DLString & ) const;
    void doList( PCharacter * ) const;
    void doKnown( PCharacter *, const DLString & ) const;
    bool showDreams( PCharacter * ) const;
    bool showRewards( PCharacter * ) const;
    void doIdent( PCharacter *, DLString & ) const;
    void doForget( PCharacter *, const DLString & ) const;
    void doRemember( PCharacter *, const DLString & ) const;

    ::Pointer<Language> language;
};

class Language : public virtual Skill, public virtual Plugin, public XMLVariableContainer {
XML_OBJECT
friend class LanguageManager;
friend class LanguageCommand;
public:
    typedef ::Pointer<Language> Pointer;
    typedef ::Pointer<WordEffect> WordEffectPointer;
    typedef XMLMapBase<RaceLangInfo> Races;
    typedef XMLMapBase<ClassLangInfo> Classes;
    typedef XMLVectorBase<XMLString> WordList;
    typedef XMLMapBase<XMLString> WordMap;
    typedef XMLMapBase<XMLPointer<WordEffect> > Effects;
    
    Language( const DLString & );

    virtual void initialization( );
    virtual void destruction( );
    
    virtual const DLString & getName( ) const;
    virtual const DLString & getRussianName( ) const;
    virtual bool matchesStrict( const DLString &str ) const;
    virtual bool matchesUnstrict( const DLString &str ) const;
    virtual bool matchesSubstring( const DLString &str ) const;
    // Nominative name in a tongue, pads stripped: polymorphic skill->getNameFor
    // callers (affect lines, questor scrolls, skill headers) print it raw.
    // Declined %N messages take getNamePad instead.
    virtual const DLString& getNameFor( Character * ) const;
    virtual const DLString& getNameFor( lang_t ) const;
    // Full declension pad for a given tongue.
    const DLString& getNamePad( lang_t ) const;
    virtual AffectHandler::Pointer getAffect( );
    virtual Spell::Pointer getSpell( ) const;
    virtual HelpArticlePointer getSkillHelp( ) const;
    virtual int getBeats(Character *ch = 0) const;
    virtual int getMana( ) const;
    virtual GlobalBitvector & getGroups();
    virtual bool visible( CharacterMemoryInterface * ) const;
    virtual bool available( Character * ) const;
    virtual bool usable( Character *, bool ) const; 
    virtual int getLevel( Character * ) const;
    virtual int getLearned( Character * ) const;
    virtual int getMaximum( Character * ) const;
    virtual int getAdept( PCharacter * ) const;
    virtual bool canPractice( PCharacter *, std::ostream & ) const;
    virtual void practice( PCharacter * ) const;
    virtual void show( PCharacter *, std::ostream & ) const; 
    virtual void improve( Character *, bool, Character *victim = NULL, int dam_type = -1, int dam_flags = 0 ) const;
    virtual int getCategory( ) const;
    virtual bool isValid( ) const
    {
        return true;
    }
    
    WordEffectPointer findEffect( const DLString & ) const;
    DLString getEffectName( WordEffectPointer ) const;
    Effects & getEffects( ) { return effects; }
    bool isNative( PCharacter * ) const;
    virtual DLString createDictum( ) const = 0;

    // A lexicon language speaks a fixed set of phrases (its effects' dictum
    // fields) instead of random world words: no world words, no dreams, no
    // questor reward, and its list is Fenia's. The old tongues answer the
    // defaults, so none of the branches these gate ever runs for them.
    virtual bool hasLexicon( ) const;
    // Whether an uttered word gives the speaker away (strips hide and fade).
    virtual bool revealsSpeaker( ) const;
    // Whether a hint key (a dictum in languageHints) belongs to this language,
    // so the world-word lookup must neither show nor expire it.
    virtual bool ownsDictum( const DLString & ) const;
    
protected:
    Word createGlobalWord( ) const;
    Word createPersonalWord( ) const;
    bool wordAlreadyExists(const DLString &) const;
    DLString getRandomEffectName( bool ) const;
    virtual void dream( const Word &, PCharacter * ) const = 0;
    const RaceLangInfo * getRaceInfo( CharacterMemoryInterface * ) const;
    const ClassLangInfo * getClassInfo( CharacterMemoryInterface * ) const;
    virtual WordContainer * locateWord( Word &, PCharacter *, const DLString & ) const;

    XML_VARIABLE XMLPointerNoEmpty<LanguageCommand> command;
    XML_VARIABLE XMLMultiString name;
    XML_VARIABLE XMLInteger beats;
    XML_VARIABLE XMLInteger minAlign, maxAlign;
    XML_VARIABLE Races    races;
    XML_VARIABLE Classes  classes;
    XML_VARIABLE Effects  effects;

    static const int SKILL_ADEPT;
    static const int SKILL_SENSE;
    static const int SKILL_NATIVE;
    static const int MAX_POWER_WORLD;
    static const int MAX_POWER_DREAM;
    static const Enumeration defaultPosition;

private:
    // getNameFor(lang_t) storage: it returns a reference.
    mutable std::map<lang_t, DLString> nominatives;
};


// Ask .tmp.language.onCheck(ch, langName, wordStr, kind, chance) for a verdict.
// handled is false when no Fenia handler answered: the caller then decides.
bool language_fenia_check( Character *ch, const DLString &langName, const DLString &wordStr,
                           const char *kind, int chance, bool &handled );

class LangInfo : public XMLVariableContainer {
XML_OBJECT
public:
    typedef ::Pointer<LangInfo> Pointer;
    
    bool available ( ) const;

    inline int getLevel( ) const {
        return level.getValue( );
    }
    inline int getMaximum( ) const {
        return maximum.getValue( );
    }
    
    XML_VARIABLE XMLInteger maximum;
    XML_VARIABLE XMLInteger level;
};


#endif
