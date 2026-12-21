/* $Id$
 *
 * ruffina, 2009
 */
#include "wordeffect.h"
#include "word.h"
#include "language.h"
#include "languagemanager.h"
#include "logstream.h"

#include "fenia/exceptions.h"
#include "merc.h"

#include "def.h"

// Low-nibble wrapper-id tags: room=1 obj=2 mob=3 area=4 spell=5 ... behavior=10
// autoquest=11. Word-effects take 12. See wrappermanager.h and getID() below.
#define WORDEFFECT_ID_TAG 12

// Stable, stdlib-independent 64-bit FNV-1a. Used so a word-effect's wrapper id
// stays constant across reboots and rebuilds (unlike std::hash, which may
// change with the compiler), keeping persisted Fenia handlers bound.
static unsigned long long word_effect_hash( const DLString &s )
{
    unsigned long long h = 1469598103934665603ULL;
    for (size_t i = 0; i < s.size( ); i++) {
        h ^= (unsigned char)s[i];
        h *= 1099511628211ULL;
    }
    return h;
}

WordEffect::WordEffect( )
               : object( false ), offensive(false),
                 learned( 0 ), rank( 0 ), basic( false )
{
}

int WordEffect::getFrequency( ) const
{
    return frequency.getValue( );
}

DLString WordEffect::getMeaning( lang_t lang ) const
{
    return meaning.getForLang( lang );
}

bool WordEffect::isGlobal( ) const
{
    return global.getValue( );
}

bool WordEffect::isObject( ) const
{
    return object.getValue( );
}

bool WordEffect::isOffensive( ) const
{
    return offensive.getValue( );
}

DLString WordEffect::getDictum( lang_t lang ) const
{
    return dictum.get( lang );
}

int WordEffect::getLearned( ) const
{
    return learned.getValue( );
}

int WordEffect::getRank( ) const
{
    return rank.getValue( );
}

bool WordEffect::isBasic( ) const
{
    return basic.getValue( );
}

DLString WordEffect::getTargetKind( ) const
{
    static const DLString none( "none" );
    return target.empty( ) ? none : target.getValue( );
}

bool WordEffect::hasTextTarget( ) const
{
    return target.getValue( ) == "text";
}

// Every effect lives in Fenia (runVict/runObj, called before run()). Reaching
// here for the effect's own target kind means its trigger is not bound: the
// word silently does nothing, so say so in the log.
bool WordEffect::run( PCharacter *, Character * ) const
{
    if (!isObject( ))
        LogStream::sendError( ) << "Word effect " << languageName << ":" << effectName
                                << " has no Fenia runVict" << endl;
    return false;
}

bool WordEffect::run( PCharacter *, Object * ) const
{
    if (isObject( ))
        LogStream::sendError( ) << "Word effect " << languageName << ":" << effectName
                                << " has no Fenia runObj" << endl;
    return false;
}

void WordEffect::setEffectIdentity( const DLString &language, const DLString &name )
{
    languageName = language;
    effectName = name;
}

const DLString & WordEffect::getEffectName( ) const
{
    return effectName;
}

const DLString & WordEffect::getLanguageName( ) const
{
    return languageName;
}

long long WordEffect::getID( ) const
{
    if (effectName.empty( ))
        throw Scripting::Exception( "WordEffect ID requested before identity was stamped" );

    // 56-bit hash keeps the shifted value positive and leaves the low nibble
    // for the type tag. Collisions across all effects are asserted against at
    // boot in WrappersPlugin, so a clash fails loudly instead of misbinding.
    unsigned long long h = word_effect_hash( languageName + ":" + effectName ) & 0x00FFFFFFFFFFFFFFULL;
    return (long long)((h << 4) | WORDEFFECT_ID_TAG);
}

