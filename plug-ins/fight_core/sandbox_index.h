#ifndef SANDBOX_INDEX_H
#define SANDBOX_INDEX_H

#include "pcharacter.h"
#include "pcharactermemory.h"
#include "pcharactermanager.h"

/*
 * The sandbox actor (comm/sandboxservlet.cpp) sits in the player index for its
 * session, so name-based admin commands find it. Drop that entry: while it is
 * the live actor, or after quit swapped it for a memory copy (the copy carries
 * the session's random password). A real profile of the same name never
 * matches either test and is never touched.
 *
 * Inline on purpose: comm (sandbox_stop) and fight_core (extract_char) each
 * carry their own copy, so neither depends on the other being reloaded.
 */
inline void sandbox_unindex( PCharacter *pc )
{
    const DLString name = pc->getName( );
    PCMemoryInterface *entry = PCharacterManager::find( name );

    if (!entry)
        return;

    if (entry == pc)
        PCharacterManager::quit( pc );   // the entry becomes a memory copy
    else if (!dynamic_cast<PCharacterMemory *>( entry )
             || pc->getPassword( ).empty( )
             || entry->getPassword( ) != pc->getPassword( ))
        return;

    PCharacterMemory *copy = dynamic_cast<PCharacterMemory *>( PCharacterManager::find( name ) );
    PCharacterManager::remove( name );
    if (copy)
        ddeallocate( copy );
}

#endif
