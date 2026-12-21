/* $Id$
 *
 * The thieves' cant: a lexicon language of set two-word phrases.
 */
#ifndef __CANT_H__
#define __CANT_H__

#include "language.h"

class CantLanguage : public Language {
XML_OBJECT
public:
    typedef ::Pointer<CantLanguage> Pointer;

    CantLanguage( );

    virtual void initialization( );
    virtual void destruction( );

    virtual AffectHandlerPointer getAffect( ) const;
    virtual void improve( Character *, bool, Character *victim = NULL, int dam_type = -1, int dam_flags = 0 ) const;

    virtual bool hasLexicon( ) const;
    virtual bool revealsSpeaker( ) const;
    virtual bool ownsDictum( const DLString & ) const;

protected:
    virtual DLString createDictum( ) const;
    virtual void dream( const Word &, PCharacter * ) const;
    virtual WordContainer * locateWord( Word &, PCharacter *, const DLString & ) const;

    // The ambush hook and the armed state (Fenia affect/cant/*) ride this handler.
    XML_VARIABLE XMLPointerNoEmpty<AffectHandler> affect;

private:
    bool matchesPhrase( const WordEffect *, const DLString & ) const;

    static const DLString LANG_NAME;
    static const DLString DICTUM_PREFIX;
};

#endif
