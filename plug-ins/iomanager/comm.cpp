/* $Id$
 *
 * ruffina, 2004
 */

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#include "serversocketcontainer.h"
#include "wrapperhandler.h"
#include "nannyhandler.h"
#include "defaultbufferhandler.h"
#include "interprethandler.h"
#include "backdoorhandler.h"
#include "pagerhandler.h"
#include "codepage.h"
#include "comm.h"

#include "logstream.h"

#include "dreamland.h"
#include "ban.h"
#include "descriptor.h"
#include "pcharacter.h"
#include "objectbehavior.h"
#include "room.h"
#include "helpmanager.h"
#include "object.h"

#include "loadsave.h"
#include "interp.h"
#include "telnet.h"
#include "mudtags.h"
#include "wiznet.h"
#include "act.h"
#include "vnum.h"
#include "def.h"


const unsigned char eor_on_str[] = { IAC, WILL, TELOPT_EOR };
const unsigned char compress_on_str[] = { IAC, WILL, TELOPT_COMPRESS };
const unsigned char compress2_on_str[] = { IAC, WILL, TELOPT_COMPRESS2 };
const unsigned char via_qry_str[]  = { IAC, WILL, TELOPT_VIA };
const unsigned char ttype_do_str[] = { IAC, DO, TELOPT_TTYPE };
const unsigned char gmcp_on_str[] = { IAC, WILL, GMCP };
const unsigned char mssp_on_str[] = { IAC, WILL, TELOPT_MSSP };
const unsigned char msp_on_str[] = { IAC, WILL, TELOPT_MSP };
// inetutils/BSD telnet mask input to 7 bits for tty control-char matching
// until BINARY is on, so UTF-8 letters turn into IAC IP/BRK/AO. BINARY fixes
// that there. Debian/Ubuntu netkit masks regardless (strip() is unconditional
// in telnet.cc); for it only the TM answer in inputTelnet helps.
const unsigned char binary_do_str[] = { IAC, DO, TELOPT_BINARY };

bool process_output( Descriptor *d, bool fPrompt )
{
    /*
     * Bust a prompt.
     */

    if (!dreamland->isShutdown( ) && fPrompt)
        if(!d->handle_input.empty( ) && d->handle_input.front( ))
            d->handle_input.front( )->prompt(d);

    /*
     * Wire bytes a stalled socket did not take last time go out first.
     */
    if (d->flushPending( ) < 0)
        return false;

    /*
     * Short-circuit if nothing to write.
     */

    if (!d->outtop)
        return true;

    // writeRaw returns -1 once the socket is gone, the compression stream
    // has failed or the output queue overflowed: a dead descriptor must reach
    // kick() instead of being written to every pulse. Anything the socket
    // cannot take right now is kept in the descriptor's output queue
    // (writeFd), so outbuf is always fully consumed.
    if (d->writeRaw((const unsigned char*)d->outbuf, d->outtop) < 0)
        return false;

    d->outtop = 0;

    return true;
}

void init_descriptor( int control )
{
    char buf[MAX_STRING_LENGTH];
    Descriptor *dnew;
    struct sockaddr_in sock;
    int desc, x;
    socklen_t size;

    size = sizeof(sock);
    getsockname( control, (struct sockaddr *) &sock, &size );
    desc = accept( control, (struct sockaddr *) &sock, &size);
    if ( desc < 0 ) {
        LogStream::sendError( ) <<"New_descriptor: accept::" << strerror( errno ) << endl;
        return;
    }

#if !defined(FNDELAY)
#define FNDELAY O_NDELAY
#endif

    if ( fcntl( desc, F_SETFL, FNDELAY ) < 0 ) {
        LogStream::sendError( ) << "New_descriptor: fcntl: FNDELAY::" << strerror( errno ) << endl;
        return;
    }
    
    x = 1;
    if(setsockopt(desc, SOL_SOCKET, SO_KEEPALIVE, &x, sizeof(x)) < 0) {
        LogStream::sendError( ) << "setsockopt: SO_KEEPALIVE" << endl;
        close( desc );
        return;
    }

    if (!ServerSocketContainer::isAllowed(control, sock)) {
        close( desc );
        return;
    }
    
    /*
     * Cons a new descriptor.
     */
    dnew = new Descriptor;

    dnew->control        = control;
    dnew->descriptor        = desc;
    dnew->connected        = CON_CODEPAGE;
    dnew->outsize        = 2000;
    dnew->outbuf        = ( char* )malloc( dnew->outsize );
    dnew->buffer_handler= new DefaultBufferHandler;
    
    dnew->inptr = 0;
    dnew->telnet.sn_ptr = 0;
    dnew->telnet.state = TNS_NORMAL;
    dnew->telnet.ttype = 0;
    dnew->oob_proto = 0;

    const char *realip = inet_ntoa(sock.sin_addr);
    dnew->realip        = realip; 
    dnew->host          = realip; 
    LogStream::sendNotice( ) << "New descriptor " << dnew->realip << endl;

    if (banManager->checkVerbose( dnew, BAN_ALL )) {
        LogStream::sendWarning( ) << "Closing banned descriptor  " << buf << endl;
        close( desc );
        delete dnew;
        return;
    }
    
    /*
     * Init descriptor data.
     */
    dnew->next                        = descriptor_list;
    descriptor_list                = dnew;

    if (ServerSocketContainer::isWrapped( control )) 
        WrapperHandler::init( dnew );
    else if (ServerSocketContainer::isWebSock( control ))
        dnew->websock.state = WS_NEGOTIATING;
    else if (ServerSocketContainer::isBackdoor( control ))
        BackdoorHandler::init( dnew );
    else
        NannyHandler::init( dnew );

    if(dnew->websock.state != WS_NEGOTIATING) {
        dnew->writeFd(eor_on_str, sizeof(eor_on_str));
        dnew->writeFd(compress2_on_str, sizeof(compress2_on_str));
        dnew->writeFd(compress_on_str, sizeof(compress_on_str));
        dnew->writeFd(via_qry_str, sizeof(via_qry_str));
        dnew->writeFd(ttype_do_str, sizeof(ttype_do_str));
        dnew->writeFd(gmcp_on_str, sizeof(gmcp_on_str));
        dnew->writeFd(mssp_on_str, sizeof(mssp_on_str));
        dnew->writeFd(msp_on_str, sizeof(msp_on_str));
        dnew->writeFd(binary_do_str, sizeof(binary_do_str));
    }
}


extern Descriptor *widget_capture_desc; // defaultbufferhandler.cpp

void page_to_char( const char *txt, Character *ch )
{
    ostringstream out;
    Descriptor *d = reader_desc( ch );

    if (!d)
        return;

    if (!txt || !*txt)
        return;
    
    mudtags_convert( txt, out, TAGS_CONVERT_VIS|TAGS_CONVERT_COLOR, d == ch->desc ? ch : d->character );

    // widget_help captures the whole text at once: a pager left on the input
    // stack would swallow the player's next command.
    if (d == widget_capture_desc) {
        d->send( out.str( ).c_str( ) );
        return;
    }

    d->handle_input.push_front(new PagerHandler(out.str( ).c_str( )));
    d->handle_input.front()->handle(d, const_cast<char *>(""));
}

char *get_multi_command(Descriptor *d, char *argument)
{
    int counter;
    static char command[MAX_STRING_LENGTH];

    command[0] = '\0';

    for(counter = 0; argument[counter]; counter++) {
        if(argument[counter] == '|') {
            if(argument[counter + 1] != '|') {
                command[counter] = '\0';
                counter++;
                memmove(d->incomm, argument + counter, strlen(argument + counter) + 1);
                return(command);
            } else {
                memmove(argument + counter, argument + counter + 1, strlen(argument + counter));
            }
        }

        command[counter] = argument[counter];
    }

    d->incomm[0] = '\0';
    command[counter] = '\0';

    return(command);
}

/*
 * find a descriptor with given name
 */
Descriptor * descriptor_find_named( Descriptor *myD, const DLString &myName, int state )
{
    Descriptor *d;
    DLString name;

    for (d = descriptor_list; d; d = d->next) {
        if (d == myD)
            continue;
        
        if (!d->character)
            continue;
        
        if (state != -1 && d->connected != state)
            continue;

        // A socket left on a plain mob has no player name to match.
        if (!d->character->getPC( ))
            continue;

        name = d->character->getPC( )->getName( );

        if (name ^ myName)
            return d;
    } 

    return NULL;
}

/*
 *  write help article 
 */
void do_help( Character *ch, const char *topic )
{
    do_help( ch->desc, topic, ch->getConfig( ).color );
}

void do_help( Descriptor *d, const char *topic, bool fColor )
{
    HelpArticles::const_iterator a;
    Character *ch = d->character;

    for (a = helpManager->getArticles( ).begin( ); a != helpManager->getArticles( ).end( ); a++) {
        if (is_name( topic, (*a)->getAllKeywordsString( ).c_str( ) )) {
            ostringstream buf;

            if (!fColor)
                mudtags_convert( (*a)->getText( ch ).c_str( ), buf, TAGS_CONVERT_VIS|TAGS_CONVERT_COLOR|TAGS_ENFORCE_NOCOLOR, ch );
            else
                mudtags_convert( (*a)->getText( ch ).c_str( ), buf, TAGS_CONVERT_VIS|TAGS_CONVERT_COLOR, ch );

            d->send( buf.str( ).c_str( ));
            return;
        }
    }

    LogStream::sendError( ) << "nanny: no help for '" << topic << "'" << endl;
}
