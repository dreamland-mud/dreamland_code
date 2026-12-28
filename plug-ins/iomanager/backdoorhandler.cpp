/* $Id$
 *
 * ruffina, 2004
 */
#include <string.h>

#include "backdoorhandler.h"
#include "interprethandler.h"
#include "descriptor.h"
#include "descriptorstatemanager.h"
#include "defaultbufferhandler.h"
#include "resume.h"
#include "entrytoken.h"
#include "comm.h"
#include "codepage.h"
#include "colour.h"

#include "pcharacter.h"
#include "npcharacter.h"
#include "pcharactermanager.h"

#include "loadsave.h"
#include "interp.h"
#include "wiznet.h"
#include "accountmanager.h"
#include "accountaudit.h"
#include "accountwall.h"

#include "jsoncpp/json/json.h"
#include "merc.h"
#include "vnum.h"
#include "def.h"

bool password_check( PCMemoryInterface *pci, const DLString &plainText );

void BackdoorHandler::init( Descriptor *d ) 
{
    d->handle_input.clear( );
    d->handle_input.push_front( new BackdoorHandler );

    d->send( ANSI_CLEARSCR ANSI_HOME ANSI_COLOR_RESET "\n\r" );
    do_help( d, "BACKDOORGREETING", false );
}

int BackdoorHandler::handle(Descriptor *d, char *arg) 
{
    int num, oldState;
    bool takeover = false;
    char *cp, *name, *pwd;
    PCMemoryInterface *pcm;
    PCharacter *pch;
    Descriptor *d0;
    
    cp   = strtok(arg," "); 
    name = strtok(NULL," ");
    pwd  = strtok(NULL," ");
    
    d->echoOn( );

    if (!cp || !cp[0] || (num = cp[0] - '1') < 0 || num >= NCODEPAGES) {
        d->send( "Wrong codepage.\r\n" );
        d->close( );
        return -1;
    }
    
    if (!name || !( pcm = PCharacterManager::find( name ) )) {
        d->send( "Wrong name.\r\n" );
        d->close( );
        return -1;
    }

    if (!pwd || !password_check( pcm, pwd )) {
        d->send( "Wrong password.\r\n" );
        d->close( );
        return -1;
    }

    if (login_denied( pcm )) {
        d->send( "The gods have forbidden this character to appear in the world.\r\n" );
        d->close( );
        return -1;
    }

    /* The account wall: past the deadline a mortal without an account enters
     * only through the main port, where the nanny links one first. Refused
     * before anything below touches a body, an in-world one included. */
    if (account_wall_applies( pcm->getName( ) )) {
        Json::Value fields;
        fields["char"] = pcm->getName( );
        fields["channel"] = "backdoor";
        AccountAudit::record( "login_block_wall", fields );

        d->send( "This character needs an account now. Log in through the main port "
                 "(dreamland.rocks 9000) or the website, and link one there.\r\n" );
        d->close( );
        return -1;
    }

    /* Same-account simultaneous-login block (mortals only; a reconnect to the
     * SAME character is exempt -- conflictingOnlineChar excludes it). */
    if (pcm->get_trust( ) < LEVEL_IMMORTAL) {
        DLString conflict = AccountManager::conflictingOnlineChar( pcm->getName( ) );
        if (!conflict.empty( )) {
            Json::Value fields;
            fields["char"] = pcm->getName( );
            fields["conflict"] = conflict;
            fields["channel"] = "backdoor";
            AccountAudit::record( "login_block_conflict", fields );

            d->send( "Another character on your account is already online. Quit it first.\r\n" );
            d->close( );
            return -1;
        }
    }

    d->buffer_handler = new DefaultBufferHandler( num );
    d->send( "Welcome to Dream Land!\r\n" );
    
    /* close other descs for this character, waiting in the nanny. Closing a
     * mid-remort nanny frees its registered PCharacter, which may be the very
     * object pcm points at, so keep the name and look it up again afterwards. */
    DLString charName = pcm->getName( );
    while (( d0 = descriptor_find_named( d, charName, CON_NANNY ) )) 
        d0->close( );

    if (!( pcm = PCharacterManager::find( charName ) )) {
        d->send( "Wrong name.\r\n" );
        d->close( );
        return -1;
    }
    
    /* already playing - reconnect or reanimate */
    if (( pch = pcm->getPlayer( ) )) {
        oldState = CON_BREAK_CONNECT;
        // Switched with the old socket still alive on the mob: unswitch first,
        // so the socket comes back to the PC and the takeover below closes it.
        char_unswitch( pch );
        takeover = pch->desc != 0;
        if (pch->desc)
            pch->desc->close( );
        // A front-door takeover invalidates any web resume token for this char,
        // so a stale tab cannot later resume in and evict this session.
        resume_token_clear( pch );
    }
    else { /* load and link to the world anew */
        oldState = CON_READ_MOTD;
        pch = PCharacterManager::create( pcm->getName( ) );
        PCharacterManager::update( pch );
        
        if (account_resume_remort( d, pch ))
            return 1;

        char_to_list( pch, &char_list );

        Room *start_room = get_room_instance( pch->getStartRoom()  );
        if (!start_room)
            start_room = get_room_instance( ROOM_VNUM_TEMPLE );
        char_to_room( pch, start_room );

        if (pch->pet) {
            // If room was already set in fread_pet, simply place the beast there.
            // Otherwise use master's room.
            if (pch->pet->in_room) 
                char_to_room( pch->pet, pch->pet->in_room);
            else 
                char_to_room( pch->pet, pch->in_room );
        }
    }

    d->associate( pch );
    InterpretHandler::init( d );

    DescriptorStateManager::getThis( )->handle( oldState, CON_PLAYING, d );
    if (oldState == CON_BREAK_CONNECT)
        InterpretHandler::announceReconnect( pch, takeover );
    wiznet( WIZ_LOGINS, 0, pch->get_trust( ), "%C1 входит в DreamLand через заднюю дверь.", pch );
    return 1;
}

void BackdoorHandler::prompt(Descriptor *d)
{
}


