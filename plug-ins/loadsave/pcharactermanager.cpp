/* $Id$
 *
 * ruffina, 2004
 */
/***************************************************************************
                          pcharactermanager.cpp  -  description
                             -------------------
    begin                : Mon May 14 2001
    copyright            : (C) 2001 by Igor S. Petrenko
    email                : nofate@europe.com
 ***************************************************************************/

#include <sstream>
#include <string.h>


#include "logstream.h"
#include "dbio.h"
#include "dlfile.h"
#include "dlfileop.h"
#include "crypto.h"
#include "math_utils.h"

#include "pcharactermanager.h"
#include "pcharactermemorylist.h"
#include "pcharactermemory.h"
#include "pcharacter.h"
#include "commonattributes.h"
#include "accountmanager.h"
#include "charevents.h"

#include "fread_utils.h"
#include "dreamland.h"
#include "merc.h"

#include "vnum.h"
#include "def.h"

#include "save_bank.h"
#include "fenia_utils.h"
#include "dlfilestream.h"
#include "object.h"
#include "room.h"
#include "save.h"
#include "loadsave.h"
#include "linkingcode.h"
#include <set>
#include <jsoncpp/json/json.h>

void fread_to_end_string( FILE *pfile );
void password_set( PCMemoryInterface *pci, const DLString &plainText );
void limit_count_on_boot( OBJ_INDEX_DATA *pObjIndex, time_t ts, const DLString &playerName );

static void load_PET( FILE *pfile ) 
{
    const char *word;
    MOB_INDEX_DATA *pFidoIndex = get_mob_index( MOB_VNUM_FIDO );

    word = feof(pfile) ? "End" : fread_word(pfile);
    if (!strcmp(word,"Vnum"))
    {
            int vnum;
        MOB_INDEX_DATA *pPetIndex;
            
            vnum = fread_number(pfile);
        pPetIndex = get_mob_index( vnum );
        
        if (pPetIndex)
            pPetIndex->count++;
        else
            pFidoIndex->count++; 
    }
    else
       pFidoIndex->count++; 
    
    for ( ; ; ) {
        word = feof( pfile ) ? "End" : fread_word( pfile );
        switch( dl_toupper( word[0] ) ) {
        case '*':
            fread_to_eol( pfile );
            break;
        case 'E':
            if( !strcmp( word, "End" ) ) {
                return;
            }
        }
    }
}

static void load_MLT( FILE *pfile ) 
{
  const char *word;

  for ( ; ; ) {
    word = feof( pfile ) ? "End" : fread_word( pfile );
    switch( dl_toupper( word[0] ) ) {
      case '*':
        fread_to_eol( pfile );
        break;
      case 'E':
        if( !strcmp( word, "End" ) ) {
            return;
        }
    }
  }
}

static void load_OBJECT( FILE *pfile, const DLString &playerName )
{
  const char *word;
  int  vnum = 0;
  int bVnum;
  OBJ_INDEX_DATA *pObjIndex;
  time_t ts = -1;

  for ( ; ; ) {
    word = feof( pfile ) ? "End" : fread_word( pfile );
    bVnum = false;
    
    if( !strcmp( word, "Vnum" ) ) {
      vnum = fread_number( pfile );
      bVnum = true;
    }
    
    switch( dl_toupper( word[0] ) ) {
      case '*':
        fread_to_eol( pfile );
        break;
      
      case 'E':
        if( !strcmp( word, "End" ) ) {
            if (!feof( pfile )) {
                char letter = fread_letter( pfile );
                
                if (letter != '<')
                    ungetc( letter, pfile );
                else {
                    DLString xml = fread_dlstring( pfile );
                }
            }

            if (vnum == 0) {
                LogStream::sendWarning( ) << "load_OBJECT: no vnum found in player profile " << playerName << endl;
                return;
            }

            pObjIndex =  get_obj_index( vnum );
            if (!pObjIndex) {
                LogStream::sendWarning( ) << "load_OBJECT: invalid vnum " << vnum << " for player profile " << playerName << endl;
                return;
            }

            if (pObjIndex->limit < 0) {
                pObjIndex->count++;
                return;
            }

            limit_count_on_boot( pObjIndex, ts, playerName );
            return;
        }

        if (!strcmp(word, "ExDe")) {
            DLString buf = fread_dlstring(pfile); // extra keyword
            buf = fread_dlstring(pfile); // extra description
            break;
        }
        
        break;

      case 'T':
        if (!strcmp( word, "TS")) {
            ts = fread_number64( pfile );
        }
        break;

      case 'V':
        if( !strcmp( word, "Vnum" ) && !bVnum ) {
          vnum = fread_number( pfile );
          break;
        }
        break;
    }
  }
}

static void load_PLAYER( PCharacter *pc, FILE *pfile )
{
    char *word;
    bool exit = false;

    while( !exit )
    {
        char letter = fread_letter( pfile );

        if( letter == '*' )
        {
            fread_to_eol( pfile );
            continue;
        }

        if( letter != '#' )
        {
            LogStream::sendError( ) << "load_players_date: # not found." << endl;
            break;
        }
        
        word = fread_word( pfile );
        if( !strcmp( word, "PLAYER" ) )
        {
            while( !exit )
            {
                const char *word0 = feof( pfile ) ? "End" : fread_word( pfile );
                switch( dl_toupper( word0[0] ) )
                {
                case '*':
                    fread_to_eol( pfile );
                    break;
                                                
                case 'D':
                    if( !strcmp( word0, "Desc" ) )
                        fread_to_end_string( pfile );
                    break;

                case 'E':
                    if( !strcmp( word0, "End" ) ) {
                        exit = true;
                    }
                    break;
                case 'N':
                    if ( !strcmp( word0, "Name" ) )
                    {
                        DLString name = fread_dlstring( pfile ) ;
                        pc->setName( name );
                    }
                    break;
                case 'P':
                    if (!strcmp( word0, "Pass" )) {
                        // Hash into memory only. password_set() saves the profile,
                        // and at this point nothing but the name is loaded, so it
                        // overwrote the XML with a blank character on every boot.
                        DLString pwd = fread_dlstring( pfile );
                        pc->setPassword( digestWithRandomSalt( pwd ) );
                    }
                    break;
                }
            }
            
            exit = false;
        }
        else if( !strcmp( word, "OBJECT" ) ||
                 !strcmp( word, "O" ) )   
        {
            load_OBJECT( pfile, pc->getName( ) );
        }
        else if( !strcmp( word, "PET" ) ) 
            load_PET( pfile );
        else if( !strcmp( word, "END" ) ) 
            exit = true;
        else if (!strcmp( word, "MLT" )) {
            load_MLT( pfile );
        } else {
            LogStream::sendError( ) << "load_players_date: bad section." << endl;
            exit = true;
        }
    }
}

void PCharacterManager::loadPlayers( )
{
    DLString buf;
    PCharacter* pc;

    LogStream::sendNotice( ) <<  "Players loading...." << endl;

    DLDirectory dir( dreamland->getPlayerDir( ) );
    dir.open( );

    try {
        while (true) {
            DLFileRead profile( dir, dir.nextTypedEntry( ext ) );

            LogStream::sendNotice( ) << "Try " << profile.getPath( ) << ", " << profile.getFileName( ) << endl;
            
            if (!profile.open( )) 
                continue;
            
            pc = getPCharacter( );
            pc->setName( profile.getFileName( ).capitalize( ) );

            load_PLAYER( pc, profile.getFP( ) );
            load( pc );

            LogStream::sendNotice( ) << pc->getName( ) << " has race " << pc->getRace( )->getName( ) << " and level " << pc->getLevel( ) << endl;

            if( !pc->getName( ).empty( ) ) {
                if( allList.find( pc->getName( ) ) == allList.end( ) )
                {
                    allList[pc->getName( )] = pc->getMemory( );
                }
                else {
                    LogStream::sendWarning( ) << "Player name: '" << pc->getName( ) << "' is duplicated." << endl;
                }
            }
            else {
                LogStream::sendError( ) << "Bad loaded player file " << buf << endl;
            }

            ddeallocate( pc );
        }

    } catch (const ExceptionDBIOEOF &exeof) {
    }

    LogStream::sendNotice( ) << "Total players: " << allList.size( ) << endl;
}


void PCharacterManager::remove( const DLString& name )
{
    PCharacterMemoryList::iterator ipos = allList.find( name );

    if( ipos != allList.end( ) )
    {
        XMLAttributes& attributes = ipos->second->getAttributes( );
        
        while (!attributes.empty( )) 
            attributes.eraseAttribute( attributes.begin( )->first );
        
        allList.erase( ipos );
    }
    else
    {
        LogStream::sendWarning( ) << "remove::PC " << name << " not found" << endl;
    }
}

/* The web client's per-character triggers and macros (comm/webtriggers.cpp,
 * comm/webmacros.cpp) are files keyed by the lowercase name: they follow a
 * rename and are retired with a deleted character, so a recycled name never
 * inherits someone's automation. */
static const char *WEB_CHAR_TABLES[] = { "webtriggers_char", "webmacros_char" };
static const char *WEB_CHAR_EXTS[] = { ".json", ".json.prev" };

static void web_char_files_move( const DLString &from, const DLString &toName, const DLString &suffix )
{
    for (const char *table: WEB_CHAR_TABLES) {
        DLFile dir( dreamland->getDbDir( ), table );

        for (const char *ext: WEB_CHAR_EXTS) {
            DLFile src( dir, from, ext );
            if (!src.exist( ))
                continue;

            DLFile dst( dir, toName, DLString( ext ) + suffix );
            if (!src.rename( dst ))
                LogStream::sendError( ) << table << ": could not move " << from << ext << endl;
        }
    }
}

void PCharacterManager::rename( const DLString& oldName, const DLString& newName )
{
    PCharacterMemoryList::iterator ipos = allList.find( oldName );

    if( ipos != allList.end( ) )
    {
        if( PCharacter* pc = dynamic_cast<PCharacter*>( ipos->second ) )
        {
            DLString newNameLower = newName.toLower( );
            DLString oldNameLower = oldName.toLower( );

            allList.erase( ipos );
            allList[newName] = pc;

            try
            {
                DBIO dbio( dreamland->getDbDir( ), PLAYER_TABLE );
                dbio.renameID( oldNameLower, newNameLower );
            }
            catch( const ExceptionDBIO& ex )
            {
                LogStream::sendWarning( ) << ex << endl;
            }

            // Move the object-bank cell tree so the vault follows the new name.
            bank_rename_owner( "player", oldNameLower, newNameLower );

            web_char_files_move( oldNameLower, newNameLower, DLString::emptyString );

            // C++ records keyed on the name (player homes) follow it.
            if (eventBus)
                eventBus->publish( CharRenamedEvent( oldName, newName ) );

            // Let scripts move their own name-keyed records along.
            gprog( "onCharRename", "ss", oldNameLower.c_str( ), newNameLower.c_str( ) );
        }
    }
    else
    {
            LogStream::sendWarning( ) << "rename::PCharacter '" << oldName << "' not found" << endl;
    }
}


void PCharacterManager::saveMemory( PCMemoryInterface *pci )
{
    PCharacter *pc;
    PCharacterMemory *pcm;

    if( (pc = dynamic_cast<PCharacter *>(pci)) ) {
        save( pc );        
        return;
    }
    
    pcm = (PCharacterMemory *)pci;

    pc = getPCharacter( );
    pc->setName( pcm->getName( ) );
    
    // A profile that failed to load would be saved back as defaults plus memory,
    // wiping every field memory doesn't carry.
    if (!load(pc)) {
        LogStream::sendError( ) << "saveMemory: cannot load profile of " << pcm->getName( ) << ", not saving" << endl;
        extract(pc);
        return;
    }

    pc->setMemory( pcm );
    save(pc);
    extract(pc);
}

// Deleted characters drop out of allList, so 'who' would stop counting them
// as weekly visitors. Remember the recent ones: "name.nonce" -> last access.
// who.cpp reads the same file; entries older than a week are dropped here.
static const DLString DELETED_FILE = "who_deleted.json";
static const time_t DELETED_KEEP = 7 * 24 * 60 * 60;

static void pfRememberDeleted( const DLString &name, const DLString &nonce, time_t lastAccess )
{
    time_t cutoff = time(0) - DELETED_KEEP;
    Json::Value days;

    try {
        ostringstream buf;
        DLFileStream(dreamland->getMiscDir(), DELETED_FILE).toStream(buf);
        Json::Reader reader;
        reader.parse(buf.str(), days);
    } catch (const std::exception &) {
        // No file yet.
    }

    if (!days.isObject())
        days = Json::Value(Json::objectValue);

    for (const auto &key: days.getMemberNames()) {
        const Json::Value &when = days[key];
        if (!when.isIntegral() || when.asInt64() < cutoff)
            days.removeMember(key);
    }

    if (lastAccess >= cutoff)
        days[name + "." + nonce] = Json::Int64(lastAccess);

    try {
        Json::FastWriter writer;
        DLFileStream(dreamland->getMiscDir(), DELETED_FILE).fromString(writer.write(days));
    } catch (const std::exception &ex) {
        LogStream::sendError() << DELETED_FILE << ": " << ex.what() << endl;
    }
}

/*
 * Ownership is just the owner's name string (Object::hasOwner), so objects left
 * in the world by a deleted character would answer to anyone who later takes
 * the same name. Personal quest rewards and PC corpses are destroyed (they are
 * worthless to anyone else and the freed name must not inherit them), the rest
 * become ownerless. Rooms and mob carriers are re-saved, as rename does.
 * Only the delete path calls this: remort keeps the name and its items.
 */
static void pfDisownObjects( const DLString &name )
{
    std::vector<Object *> owned;
    for (Object *obj = object_list; obj != 0; obj = obj->next)
        if (obj->getOwner( ) ^ name)
            owned.push_back( obj );

    std::set<Room *> itemRooms, mobRooms;

    for (auto obj: owned) {
        // Already gone with an extracted container, or the pooled struct was reused.
        if (obj->extracted || !(obj->getOwner( ) ^ name))
            continue;

        Object *top = obj;
        while (top->in_obj)
            top = top->in_obj;

        if (top->in_room)
            itemRooms.insert( top->in_room );
        else if (top->carried_by && top->carried_by->is_npc( ) && top->carried_by->in_room)
            mobRooms.insert( top->carried_by->in_room );

        if (obj->isPersonalQuestReward( ) || obj->item_type == ITEM_CORPSE_PC)
            extract_obj( obj );
        else
            obj->setOwner( DLString::emptyString );
    }

    for (auto room: itemRooms)
        save_items( room );
    for (auto room: mobRooms)
        save_mobs( room );
}

bool PCharacterManager::pfDelete ( const DLString& playerName )
{
    DLString name = playerName.toLower( );
    DLString nonce = create_nonce(6); // random suffix, to avoid profiles overriding each other over time
    DLFile oldProfile( dreamland->getPlayerDir( ), name, ext );
    DLFile newProfile( dreamland->getPlayerDeleteDir( ), name, ".delete." + nonce );

    DLFile oldXml( DLFile( dreamland->getDbDir( ), PLAYER_TABLE ), name, ".xml" );
    DLFile newXml( DLFile( dreamland->getDbDir( ), DELETED_TABLE ), name, ".xml." + nonce );

    if (!oldProfile.rename( newProfile )) {
        LogStream::sendSystem( ) << "pfDelete failed for " << playerName << endl;
        return false;
    }

    // The name is free now: a code it minted must not attach its next owner.
    LinkingCode::dropFor( playerName );
    
    if (!oldXml.copy( newXml )) {
        LogStream::sendSystem( ) << "pfDelete:: " << name << " : backup failed!" << endl;
        return false;
    }

    try {
        DBIO dbio( dreamland->getDbDir( ), PLAYER_TABLE );
        dbio.remove( name );
    }
    catch( const ExceptionDBIO& ex ) {
        LogStream::sendWarning( ) << ex << endl;
    }

    long born = 0;

    if (PCMemoryInterface *pcm = PCharacterManager::find( name )) {
        time_t lastAccess = pcm->isOnline( ) ? time(0) : pcm->getLastAccessTime( ).getTime( );
        pfRememberDeleted( name, nonce, lastAccess );
        born = pcm->getCreated( );
    }

    // Read while the playerbase still knows the name: the account link rides the pfile.
    DLString account = AccountManager::accountOf( name );

    PCharacterManager::remove( name );

    // Drop the object-bank cell tree too, so a freed name can't inherit the
    // deleted character's stored items (and dead hoards don't linger on disk).
    bank_drop_owner( "player", name );

    pfDisownObjects( name );

    // Retired with the same nonce as the pfile, never loaded again.
    web_char_files_move( name, name, ".delete." + nonce );

    // C++ records keyed on the name (player homes) go to the account or freeze.
    if (eventBus)
        eventBus->publish( CharDeletedEvent( name, account, born ) );

    // Same for name-keyed records in scripts: a freed name starts clean.
    gprog( "onCharDelete", "s", name.c_str( ) );

    return true;
}

CharDeletedEvent::CharDeletedEvent( const DLString &name, const DLString &account, long born )
    : name( name ), account( account ), born( born )
{
}

CharDeletedEvent::~CharDeletedEvent( )
{
}

CharRenamedEvent::CharRenamedEvent( const DLString &oldName, const DLString &newName )
    : oldName( oldName ), newName( newName )
{
}

CharRenamedEvent::~CharRenamedEvent( )
{
}

bool PCharacterManager::pfRemort ( PCharacter* pch )
{
    DLString name = pch->getName( ).toLower( );
    DLString remortExt;
    remortExt << "." << pch->getRemorts( ).size( );

    DLFile oldProfile( dreamland->getPlayerDir( ), name, ext );
    DLFile newProfile( dreamland->getPlayerRemortDir( ), name, remortExt );

    DLFile oldXml( DLFile( dreamland->getDbDir( ), PLAYER_TABLE ), name, ".xml" );
    DLFile newXml( DLFile( dreamland->getDbDir( ), REMORTS_TABLE ), name, remortExt );
    
    pch->save( );
    
    if (!oldXml.copy( newXml )) 
        return false;

    if (!oldProfile.copy( newProfile )) 
        return false;

    return true;
}

bool PCharacterManager::pfBackup ( const DLString &playerName ) 
{
    DLString name = playerName.toLower( );

    DLFile oldProfile( dreamland->getPlayerDir( ), name, ext );
    DLFile newProfile( dreamland->getPlayerBackupDir( ), name, ext );
    DLFile tmpProfile( "/tmp", name, ext );

    DLFile oldXml( DLFile( dreamland->getDbDir( ), PLAYER_TABLE ), name, ".xml" );
    DLFile newXml( DLFile( dreamland->getDbDir( ), BACKUP_TABLE ), name, ".xml" );
    DLFile tmpXml( "/tmp", name, ".xml" );

    if (!oldXml.copy( newXml ) || !oldXml.copy(tmpXml)) 
        return false;

    if (!oldProfile.copy( newProfile ) || !oldProfile.copy(tmpProfile))
        return false;

    return true;
}

/**
 * Find the nonce of the most recent deletion of this player.
 *
 * pfDelete stamps both halves of a deleted character with the same random
 * suffix (<name>.delete.<nonce> and <name>.xml.<nonce>) so that repeated
 * deletions of one name cannot overwrite each other. Looking up a bare
 * ".delete" therefore never finds anything, which is why undelete used to
 * work only against a hand-made symlink.
 *
 * Returns false when nothing has been deleted under this name. An empty
 * nonce means a pre-nonce deletion, where the bare extension is correct.
 */
static bool pfFindDeleteNonce( const DLString &name, DLString &nonce )
{
    DLString prefix = name + ".delete";
    DLFile deleteDir = dreamland->getPlayerDeleteDir( );
    DLDirectory dir( deleteDir );
    time_t newest = 0;
    bool found = false;

    try {
        dir.open( );

        while (true) {
            DLString entry = dir.nextEntry( ).getPath( );

            if (entry.substr( 0, prefix.size( ) ) != prefix)
                continue;

            time_t mtime = DLFile( deleteDir, entry ).getModifyTime( );

            if (found && mtime <= newest)
                continue;

            newest = mtime;
            nonce = entry.substr( prefix.size( ) );
            found = true;
        }
    }
    catch (const ExceptionDBIOEOF &) {
    }
    catch (const ExceptionDBIO &e) {
        LogStream::sendError( ) << "pfFindDeleteNonce: " << e.what( ) << endl;
        return false;
    }

    return found;
}

bool PCharacterManager::pfRecover ( const DLString &playerName, const DLString &arg, int n )
{
    PCharacter *pc;
    DLString name = playerName.toLower( );
    DLFile oldProfile, oldXml;
    DLFile newProfile( dreamland->getPlayerDir( ), name, ext );
    DLFile newXml( DLFile( dreamland->getDbDir( ), PLAYER_TABLE ), name, ".xml" );


    if (arg=="delete") {
        // Both halves have to come from the SAME deletion, so the nonce is
        // resolved once off the profile and reused for the xml.
        DLString nonce;

        if (!pfFindDeleteNonce( name, nonce )) {
            LogStream::sendError() << "pfRecover: no deleted profile for " << name << endl;
            return false;
        }

        oldProfile = DLFile( dreamland->getPlayerDeleteDir( ), name, ".delete" + nonce );
        oldXml = DLFile( DLFile( dreamland->getDbDir( ), DELETED_TABLE ), name, ".xml" + nonce );

        if (!oldProfile.exist() || !oldXml.exist()) {
            LogStream::sendError() << "pfRecover:  " << oldXml.getPath() << " or " << oldProfile.getPath() << " not found" << endl;
            return false;
        }
    }
    else if (arg=="remort") {
        if (n<0)
            return false;

        DLString remortExt;
        remortExt << "."  << n;

        oldProfile = DLFile( dreamland->getPlayerRemortDir( ), name, remortExt );
        oldXml = DLFile( DLFile( dreamland->getDbDir( ), REMORTS_TABLE ), name, remortExt );
    }
    else if (arg == "tmp") {
        oldProfile = DLFile( "/tmp", name, ext );
        oldXml = DLFile( "/tmp", name, ".xml" );

    } else {
        oldProfile = DLFile( dreamland->getPlayerBackupDir( ), name, ext );
        oldXml = DLFile( DLFile( dreamland->getDbDir( ), BACKUP_TABLE ), name, ".xml" );
    }
                
    if (!oldXml.copy( newXml )) {
        LogStream::sendError() << "pfRecover: cannot copy " << oldXml.getPath() << " to " << newXml.getPath() << endl;
        return false;
    }
    
    if (!oldProfile.copy( newProfile )) {
        LogStream::sendError() << "pfRecover: cannot copy " << oldProfile.getPath() << " to " << newProfile.getPath() << endl;
        return false;
    }
    
    pc = getPCharacter();
    pc->setName(name);
    load( pc );
        
    allList[pc->getName()] = pc->getMemory();
    ddeallocate(pc);
        
    return true;
}


bool PCharacterManager::save( PCharacter* pc )
{
    // Synthetic API actors never leave a sidecar either (saveMemory lands here
    // without going through PCharacter::save).
    if (pc->getAttributes( ).isAvailable( "nosave" ))
        return false;

    DLString name = pc->getName( );
    
    name.toLower( );
    return thisClass->saveXML( pc, name, true );
}

bool PCharacterManager::load( PCharacter* pc )
{
    DLString name= pc->getName( );

    name.toLower( );
    if (!thisClass->loadXML( pc, name ))
        return false;

    // One-time migration off the retired per-category Russian toggles: players
    // created before 'config lang' existed have no 'lang' attribute, so seed it
    // from the legacy 'rucommands' flag (set -> ru, clear -> en) to preserve
    // their effective display language. Idempotent -- runs only while 'lang' is
    // empty. Remove together with the leftover CONFIG_RUCOMMANDS bit once the
    // player base has cycled through a login.
    auto langAttr = pc->getAttributes( ).findAttr<XMLStringAttribute>( "lang" );
    if (!langAttr || langAttr->getValue( ).empty( )) {
        const char *seed = pc->getConfig( ).rucommands ? "ru" : "en";
        pc->getAttributes( ).getAttr<XMLStringAttribute>( "lang" )->setValue( seed );
    }

    // One-time seed of the 'numbers' toggle: damage numbers used to come with
    // the absolute scale (newdamage off), so keep them for those players.
    // A string marker, not the bit itself, so turning numbers off sticks.
    auto dmgAttr = pc->getAttributes( ).findAttr<XMLStringAttribute>( "damnumbers_seeded" );
    if (!dmgAttr || dmgAttr->getValue( ).empty( )) {
        if (!IS_SET(pc->config, CONFIG_NEWDAMAGE))
            SET_BIT(pc->config, CONFIG_DAMNUMBERS);
        pc->getAttributes( ).getAttr<XMLStringAttribute>( "damnumbers_seeded" )->setValue( "1" );
    }

    return true;
}

PCharacter * PCharacterManager::create( const DLString &name )
{
    PCharacter *pc = getPCharacter( );

    pc->setName( name );
    pc->load( );
    return pc;
}

bool password_check( PCMemoryInterface *target, const DLString &input )
{
    // Retrieved valid memory interface instance.
    PCMemoryInterface *pci = PCharacterManager::find( target->getName( ) );
    if (!pci) {
        warn("No memory interface found for player %s.", target->getName( ).c_str( ));
        return false;
    }

    DLString hashAndSalt = pci->getPassword( );
    // Support un-encoded logins as a fallback.
    if (hashAndSalt == input) {
        warn( "Player %s still uses plain-text password.", pci->getName( ).c_str( ) );
        return true;
    }
   
    // Split out salt prefix from saved password.
    DLString::size_type pos = hashAndSalt.find( '$' );
    if (pos == DLString::npos || pos >= hashAndSalt.size( ) - 1) {
          warn("Invalid salt separator position for hashed password for %s.", pci->getName( ).c_str( ));
          return false;
    }
  
    DLString hexSalt = hashAndSalt.substr(0, pos);
    
    // Encode user's input with stored salt, to receive hash&salt combination.
    DLString generated = digestWithHexSalt( input, hexSalt );
    // Check stored hash&salt combination against generated one.
    return generated == hashAndSalt;
}

void password_set( PCMemoryInterface *pci, const DLString &password )
{
    // Generate hash&salt combination from provided plain text and unique random salt.
    DLString hashAndSalt = digestWithRandomSalt( password );
    // Store generated combo as user's password.
    pci->setPassword( hashAndSalt );
    // Save user's profile to disk.
    PCharacterManager::saveMemory( pci );
}

