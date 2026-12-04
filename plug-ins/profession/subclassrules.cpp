/*
 * Subclass records (fight/subclasses.json), see subclassrules.h.
 */
#include <map>

#include "subclassrules.h"

#include "logstream.h"
#include "character.h"
#include "pcharacter.h"
#include "pcmemoryinterface.h"
#include "profession.h"
#include "profflags.h"
#include "flags.h"
#include "commonattributes.h"
#include "configurable.h"
#include "merc.h"
#include "def.h"

static Json::Value subclassesConfig;

// Subclass name to the archetype bit its record sets, built at load:
// getFlags runs on every blow and must not walk the JSON.
static std::map<DLString, bitstring_t> subclassArchetypes;

static const DLString ATTR_SUBCLASS = "subclass";

CONFIGURABLE_LOADED(fight, subclasses)
{
    subclassesConfig = value;
    subclassArchetypes.clear( );

    // Const access: the mutable operator[] would add an "archetype" key to
    // every record without one.
    const Json::Value &config = subclassesConfig;
    if (!config.isObject( ))
        return;

    for (auto const &name: config.getMemberNames( )) {
        const Json::Value &record = config[name];
        if (!record.isObject( ) || !record.isMember( "archetype" ))
            continue;

        const Json::Value &archetype = record["archetype"];
        bitstring_t bit = NO_FLAG;
        if (archetype.isString( ))
            bit = prof_flags.bitstring( archetype.asString( ), true );

        if (bit != PROF_MELEE && bit != PROF_AGILE && bit != PROF_CASTER) {
            LogStream::sendError( ) << "subclasses: " << name
                                    << " has an archetype other than melee, agile or caster, ignored" << endl;
            continue;
        }

        subclassArchetypes[name] = bit;
    }
}

const Json::Value & subclass_rules( const DLString &name )
{
    // The const operator[] gives a null value for a missing key instead of
    // adding one to the config.
    const Json::Value &config = subclassesConfig;
    if (name.empty( ) || !config.isObject( ))
        return Json::Value::null;
    return config[name];
}

const Json::Value & subclass_rules( Character *ch )
{
    if (!ch || ch->is_npc( ))
        return Json::Value::null;
    return subclass_rules_pcm( ch->getPC( ) );
}

const Json::Value & subclass_rules_pcm( PCMemoryInterface *pcm )
{
    if (!pcm)
        return Json::Value::null;
    return subclass_rules( get_string_attribute( pcm, ATTR_SUBCLASS ) );
}

Flags subclass_archetype( const Flags &flags, CharacterMemoryInterface *player )
{
    if (!player || subclassArchetypes.empty( ))
        return flags;

    PCMemoryInterface *pcm = player->getPCM( );
    if (!pcm)
        return flags;

    auto a = subclassArchetypes.find( get_string_attribute( pcm, ATTR_SUBCLASS ) );
    if (a == subclassArchetypes.end( ))
        return flags;

    Flags result = flags;
    result.removeBit( PROF_CASTER | PROF_MELEE | PROF_AGILE | PROF_HYBRID );
    result.setBit( a->second );
    return result;
}

int class_spell_penalty( Character *ch, int level )
{
    Flags f = subclass_archetype( ch->getProfession( )->getFlags( ), ch );

    if (f.isSet( PROF_CASTER ))
        return max( 0, level / 20 ); // 0-5 levels
    if (f.isSet( PROF_HYBRID ))
        return max( 2, level / 16 ); // 2-6 levels
    if (f.isSet( PROF_AGILE ))
        return max( 3, level / 13 ); // 3-8 levels
    return max( 5, level / 10 );     // 5-10 levels
}
