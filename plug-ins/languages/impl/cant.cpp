/* $Id$
 *
 * The thieves' cant: a lexicon language of set two-word phrases.
 * Design: docs/plans/thief-guilds-p2.md section 4.6, build docs/plans/thief-cant-build.md S3.
 */
#include <vector>

#include "cant.h"
#include "wordeffect.h"
#include "word.h"
#include "fenia/feniamanager.h"

#include "class.h"
#include "pcharacter.h"

#include "dl_ctype.h"
#include "merc.h"
#include "def.h"

const DLString CantLanguage::LANG_NAME = "cant";
const DLString CantLanguage::DICTUM_PREFIX = "cant:";

// The container a phrase comes from. A phrase never wears out, so its use
// spends nothing.
class CantPhrases : public WordContainer {
public:
    virtual void wordUsed( const Word &, PCharacter * )
    {
    }
};

static CantPhrases cantPhrases;

// Fold case and the letter yo, and collapse the spaces, so a phrase typed in
// any case, with yo or with extra spaces still matches its dictum.
static DLString fold_phrase( const DLString &arg )
{
    DLString rc;
    bool space = false;

    for (DLString::size_type i = 0; i < arg.size( ); i++) {
        char c = arg.at( i );

        if (dl_isspace( c )) {
            space = !rc.empty( );
            continue;
        }

        if (space) {
            rc.append( ' ' );
            space = false;
        }

        c = dl_tolower( c );
        if (c == 'ё')
            c = 'е';

        rc.append( c );
    }

    return rc;
}

CantLanguage::CantLanguage( ) : Language( LANG_NAME )
{
}

void CantLanguage::initialization( )
{
    Class::regMoc<CantLanguage>( );
    Language::initialization( );

    if (affect) {
        affect->setSkill( Pointer( this ) );

        if (FeniaManager::wrapperManager)
            FeniaManager::wrapperManager->linkWrapper( affect.getPointer( ) );
    }
}

void CantLanguage::destruction( )
{
    if (affect) {
        if (FeniaManager::wrapperManager && affect->wrapper)
            affect->extractWrapper( false );

        affect->unsetSkill( );
    }

    Language::destruction( );
    Class::unregMoc<CantLanguage>( );
}

AffectHandlerPointer CantLanguage::getAffect( ) const
{
    return affect;
}

bool CantLanguage::hasLexicon( ) const
{
    return true;
}

// Phrases are said under the breath: a hidden speaker stays hidden.
bool CantLanguage::revealsSpeaker( ) const
{
    return false;
}

// Every cant:<key> hint is ours, even for a key the XML no longer holds, so a
// renamed phrase never makes another tongue's list wipe the hint.
bool CantLanguage::ownsDictum( const DLString &dictum ) const
{
    return dictum.size( ) > DICTUM_PREFIX.size( )
           && dictum.compare( 0, DICTUM_PREFIX.size( ), DICTUM_PREFIX ) == 0;
}

DLString CantLanguage::createDictum( ) const
{
    std::vector<DLString> phrases;

    for (Effects::const_iterator e = effects.begin( ); e != effects.end( ); e++) {
        const WordEffect *effect = e->second.getPointer( );

        if (effect && !effect->getDictum( LANG_EN ).empty( ))
            phrases.push_back( effect->getDictum( LANG_EN ) );
    }

    if (phrases.empty( ))
        throw LanguageException( *this, "no phrases" );

    return phrases[number_range( 0, phrases.size( ) - 1 )];
}

void CantLanguage::dream( const Word &, PCharacter * ) const
{
}

// Use lifts the cant only past the second lesson.
void CantLanguage::improve( Character *ch, bool success, Character *victim, int dam_type, int dam_flags ) const
{
    if (getLearned( ch ) < SKILL_SENSE)
        return;

    Language::improve( ch, success, victim, dam_type, dam_flags );
}

bool CantLanguage::matchesPhrase( const WordEffect *effect, const DLString &phrase ) const
{
    for (int l = LANG_MIN; l < LANG_MAX; l++) {
        DLString dictum = effect->getDictum( (lang_t)l );

        if (!dictum.empty( ) && fold_phrase( dictum ) == phrase)
            return true;
    }

    return false;
}

// A phrase in any script, once the speaker's skill reached its line. The rank
// and the kender rule are Fenia's gate (.tmp.language.onCheck, kind "gate"):
// with no handler loaded, every phrase stays shut.
WordContainer * CantLanguage::locateWord( Word &word, PCharacter *ch, const DLString &arg ) const
{
    DLString phrase = fold_phrase( arg );

    if (phrase.empty( ))
        return NULL;

    int skill = getLearned( ch );

    for (Effects::const_iterator e = effects.begin( ); e != effects.end( ); e++) {
        const WordEffect *effect = e->second.getPointer( );

        if (!effect || skill < effect->getLearned( ))
            continue;

        if (!matchesPhrase( effect, phrase ))
            continue;

        bool handled = false;
        bool open = language_fenia_check( ch, getName( ), e->first, "gate", skill, handled );

        if (!handled || !open)
            return NULL;

        word.lang = getName( );
        word.effect = e->first;
        word.dictum = DLString( DICTUM_PREFIX + e->first );
        word.count = 0;
        return &cantPhrases;
    }

    return NULL;
}
