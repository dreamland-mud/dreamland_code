/* $Id: descriptor.h,v 1.1.4.3.6.3 2008/03/26 10:57:27 rufina Exp $
 *
 * ruffina, 2005
 */
/***************************************************************************
 * Все права на этот код 'Dream Land' пренадлежат Igor {Leo} и Olga {Varda}*
 * Некоторую помощь в написании этого кода, а также своими идеями помогали:*
 *    Igor S. Petrenko     {NoFate, Demogorgon}                            *
 *    Koval Nazar          {Nazar, Redrum}                                 *
 *    Doropey Vladimir     {Reorx}                                         *
 *    Kulgeyko Denis       {Burzum}                                        *
 *    Andreyanov Aleksandr {Manwe}                                         *
 *    и все остальные, кто советовал и играл в этот MUD                    *
 ***************************************************************************/

#ifndef _DESCRIPTOR_H_
#define _DESCRIPTOR_H_

#include "config.h"
#include <netinet/in.h>
#include <zlib.h>

#include "inputhandler.h"
#include "bufferhandler.h"
#include "merc.h"
#include "dlmap.h"

class Character;

namespace Json {
class Value;
}

/*
 * Connected state for a channel.
 */
enum {
    CON_CODEPAGE,
    CON_NANNY,
    CON_CREATE_DONE,     // for notify only
    CON_READ_MOTD,       // for notify only
    CON_PLAYING,
    CON_BREAK_CONNECT,   // for notify only
    CON_CLOSED,
    CON_QUIT,
    CON_RESUME,          // for notify only: a web client came back to the same
                         // session, so listeners that greet an arriving player
                         // should stay quiet. Appended, not inserted, so the
                         // existing values keep their numbers.
};


#define TNS_NORMAL        0
#define TNS_SUBNEG        1
#define TNS_SUBNEG_IAC        2

// Client terminal type
enum {
    TTYPE_NONE = 0,
    TTYPE_MUDLET,
    TTYPE_LYNTIN, // blintin sends this terminal type; 'real' lyntin uses TERM env variable by default
    TTYPE_MAX
};

struct telnet {
    int state;
    unsigned char subneg[2048];
    unsigned int sn_ptr;
    int ttype;
};

typedef std::pair<in_addr, std::string> ViaRecord;
typedef std::vector<ViaRecord> ViaVector;

#define WS_DISABLED     0
#define WS_NEGOTIATING  1
#define WS_ESTABLISHED  2

/*
 * Out-of-band protocols support
 */
#define OOB_GMCP (A)
/* Structured chat frames, asked for by the web client with chat_subscribe.
 * It lives on the connection and not on the character on purpose: the panel
 * belongs to this browser tab, so it survives a character change on the same
 * socket and dies with the socket itself. */
#define OOB_CHAT (B)
/* The client answered DO EOR: prompts end with IAC EOR instead of IAC GA. */
#define OOB_EOR (C)
/* MSP sound triggers: a telnet client answered DO MSP, or the web client. */
#define OOB_MSP (D)
/* Structured list frames (WebList), asked for by a client with list_subscribe.
 * Kept on the connection like OOB_CHAT, so clients that ignore the frame
 * (mudjs, the mobile client) never receive it. */
#define OOB_LIST (E)

struct WebSockState {
    int state;
    std::vector<unsigned char> frame;
    std::vector<unsigned char> payload;
    DLString cmd;
    std::map<std::string, std::string> headers;
    DLString nonce;
};

/*
 * Descriptor (channel) structure.
 */
class Descriptor 
{
public:
    Descriptor();
    virtual ~Descriptor();
    
    void send(const char *); 
    void close( );             
    void slay( );
    void associate( Character * );

    int writeFd(const unsigned char *buf, int len, bool capped = true);
    int writeFd(const char *buf);
    /** Push queued wire bytes to the socket: -1 on a dead socket, else bytes still queued. */
    int flushPending( );
    bool hasPendingOutput( ) const { return !pendingOut.empty( ); }
    int writeWebSock(unsigned char opcode, const unsigned char *txt, int length);
    int writeWSCommand(const Json::Value &val);
    int writeWSCommand(const DLString &name, const std::vector<DLString> &args);
    int writeSock(const unsigned char *buf, int len);
    int writeRaw(const unsigned char *txt, int len);
    /** Write text directly to descriptor but after codepage conversion. */
    int writeConverted(const char *txt);
    int writeMccp(const unsigned char *buf, int len);
    int processMccp( );
    bool startMccp(unsigned char telopt);
    bool stopMccp( );

    const char * getRealHost( ) const;

    void echoOn( );
    void echoOff( );
    
    /* implemented in iomanager */
    bool noIAC();
    bool noTelnet();
    /** Append a telnet command to the output buffer, bypassing codepage conversion. */
    void sendTelnet(const unsigned char *cmd, int len);
    bool readInput();
private:    
    int inputChar(unsigned char);
    int inputTelnet(unsigned char);
    bool checkStopSymbol();
    int sendSome(const unsigned char *buf, int len);
     
public:
    Descriptor *        next;
    Descriptor *        snoop_by;
    Character *                character;
    int                        control;
    bool                echo;
    DLString host;
    DLString realip;
    int                descriptor;
    int                connected;
    bool                fcommand;
    struct telnet        telnet;
    unsigned int        inptr;
    char                inbuf                [4 * MAX_INPUT_LENGTH];
    char                incomm                [MAX_INPUT_LENGTH];
    char                inlast                [MAX_INPUT_LENGTH];
    int                        repeat;
    char *                outbuf;
    int                        outsize;
    int                        outtop;
    int                 oob_proto;

    unsigned char       compressing;
    z_stream *          out_compress;
#define COMPRESS_BUF_SIZE 1024
    unsigned char *     out_compress_buf;

    handle_input_t handle_input;
    XMLPersistent<BufferHandler> buffer_handler;

    ViaVector via;

    WebSockState        websock;
    // Where the web visitor came from (?src= label), set by the client_src
    // RPC before character creation and saved on a new character by the nanny.
    DLString            client_src;
    // When to send the telnet login greeting if the client has not said what
    // it is yet (0 = sent or not due). See NannyHandler::init.
    time_t              greeting_due;
    // Wire bytes the socket has not accepted yet, sent before anything newer.
    // Append new members at the end: older offsets stay put.
    std::string         pendingOut;
    // The web client's random per-browser id (client_device RPC), lowercase hex;
    // empty for telnet or a browser with blocked storage. Kept per character in
    // the "devices" attribute for the referral checks.
    DLString            client_device;
    bool wsHandleNeg(unsigned char *buf, int rc);
    bool wsHandleFrame(unsigned char *buf, int rc);
    bool wsHandlePassThrough(unsigned char *buf, int rc);
    bool wsHandlePayload(const Json::Value&);

private:
    static int offline_count;
public:
    // Peak of simultaneous players (in game + listening on offline channels),
    // kept per day on disk so the weekly peak survives reboots.
    static void recordPeak( );
    static void setOfflineCount(int count);
    static int getWeekPeak();
};

extern Descriptor *descriptor_list;

class PCharacter;
/* Break pch's switch into a mob: the mob's socket goes back to pch unless pch
 * already has a newer one, and both links are cleared either way. Returns true
 * if the socket moved to pch. */
bool char_unswitch( PCharacter *pch );

/*
 * A druid's spirit after 'we are one': a mortal rides a mob, and their body
 * stays behind with no connection. An immortal's switch is left as it was.
 */
class NPCharacter;

// The mortal riding this mob, or null.
PCharacter * mob_rider( Character *ch );

// The mob a mortal's left-behind body is ridden through, or null.
NPCharacter * rider_mob( Character *ch );

// The connection that reads ch's output: their own, or for a body left
// behind, the ridden mob's (Kit 2026-12-08). Null when nobody reads it.
Descriptor * reader_desc( Character *ch );

#endif
