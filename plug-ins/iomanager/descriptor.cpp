/* $Id$
 *
 * ruffina, 2004
 */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <algorithm>
#include <openssl/sha.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#include "json/json.h"
#include "math_utils.h"
#include "rpccommandmanager.h"
#include "resume.h"
#include "entrytoken.h"
#include "iconvmap.h"
#include "logstream.h"
#include "descriptor.h"
#include "serversocketcontainer.h"
#include "wrapperhandler.h"
#include "nannyhandler.h"
#include "defaultbufferhandler.h"
#include "pagerhandler.h"
#include "codepage.h"
#include "comm.h"
#include "outofband.h"
#include "backdoorhandler.h"
#include "mssp.h"
#include "netlists.h"
#include "msp.h"


#include "dreamland.h"
#include "ban.h"
#include "descriptor.h"
#include "pcharacter.h"
#include "objectbehavior.h"
#include "room.h"
#include "object.h"

#include "loadsave.h"
#include "interp.h"
#include "dl_ctype.h"
#include "telnet.h"
#include "colour.h"
#include "wiznet.h"
#include "act.h"
#include "vnum.h"
#include "def.h"
#include "base64.h"
#include "webeditor.h"
#include "l10n.h"

using namespace Scripting;

template class AttributeEventHandler<WebEditorSaveArguments>;

static IconvMap utf2koi("utf-8", "koi8-u//IGNORE");

/* Raw socket notices, in the attached character's language (RU before login). */
DLString msg_spam_warning( Character *ch )
{
    return DLString( "\n\r" )
        + _("Если слишком много раз повторять одно и то же, тебя выкинет из игры. Не надо так.").getMessage( ch )
        + "\n\r";
}

/*
 * Negotiated client terminal type.
 */
const char *TTYPE_NAMES[TTYPE_MAX] = { "none", "Mudlet", "lyntin" };
int ttype_lookup( const char *received )
{
    notice("telnet: checking %s as terminal type candidate", received);
    for (int i = 0; i < TTYPE_MAX; i++) {
        const char *ttype = TTYPE_NAMES[i]; 
        // Case-insensitive: Mudlet answers "MUDLET" (MTTS), older builds "Mudlet".
        if (strncasecmp(received, ttype, strlen(ttype)) == 0) {
            LogStream::sendNotice() << "telnet: received " << ttype << " terminal type" << endl;
            return i;
        }
    }
    return TTYPE_NONE;
}

/* Number of the utf-8 entry in the codepage menu, as the player would type it. */
static char utf8_menu_choice( )
{
    for (int i = 0; i < NCODEPAGES; i++)
        if (!strcmp( russian_codepages[i].name, "utf-8" ))
            return '1' + i;
    return 0;
}

const char *ttype_name( int ttype )
{
    return TTYPE_NAMES[URANGE(TTYPE_NONE, ttype, TTYPE_MAX-1)];
}

/*
 * A forwarded address (the telnet VIA option, the X-Forwarded-For header) is
 * text the other end wrote. It is believed only when that other end is a proxy
 * on this machine: nginx connects to the web socket ports from loopback. From
 * any other peer the claim is dropped and the peer's own address stands, so a
 * player cannot plant someone else's address in lasthost, alt links or bans.
 */
static bool peer_is_local_proxy( const Descriptor *d )
{
    in_addr addr;

    if (!inet_aton( d->realip.c_str( ), &addr ))
        return false;

    return (ntohl( addr.s_addr ) >> 24) == 127;
}

bool Descriptor::checkStopSymbol( )
{
    if (!character)
        return false;

    if(inptr > 0)
        switch(inbuf[inptr-1]) {
            case '\r':
            case '\n':
                break;
            default:
                return false;
        }
    
    inptr = 0;
    *incomm = 0;

    if (!character->is_npc() && character->getPC()->getAttributes().isAvailable("speedwalk")) {
        character->getPC()->getAttributes().eraseAttribute("speedwalk");
    }

    writeConverted((_("Входящие команды очищены.").getMessage( character ) + "\r\n").c_str( ));
    return true;
}

int Descriptor::writeConverted(const char *txt)
{
    DLString converted;

    if (buffer_handler)
        converted = buffer_handler->convert(txt);
    else
        converted = txt;

    return writeRaw((const unsigned char *)converted.c_str(), converted.size());
}

int Descriptor::inputChar( unsigned char i )
{
    if(i == '\\' && checkStopSymbol( ))
        return i;
    
    if(inptr < sizeof(inbuf)) {
        inbuf[inptr++] = i;
        return i;
    } 

    inbuf[sizeof(inbuf) - 1] = 0;
    LogStream::sendWarning( ) << host << " input overflow: " << inbuf << endl;
    writeConverted(msg_spam_warning( character ).c_str( ));
    return -1;
}


int Descriptor::inputTelnet( unsigned char i )
{
    switch(telnet.state) {
        case TNS_NORMAL:
            switch(i) {
                case IAC:
                    telnet.state = IAC;
                    break;
                default:
                    if(inputChar( i ) < 0)
                        return -1;
            }
            break;

        case IAC:
            switch(i) {
                case DO:
                case DONT:
                case WILL:
                case WONT:
                    telnet.state = i;
                    break;
                    
                case SB:
                    telnet.sn_ptr = 0;
                    telnet.state = TNS_SUBNEG;
                    break;
                    
                case IAC:
                    if(inputChar( i ) < 0)
                        return -1;
                    
                    /* FALL THROUGH */
                default:
                    telnet.state = TNS_NORMAL;
            }
            break;

        case TNS_SUBNEG:
            switch(i) {
                case IAC:
                    telnet.state = TNS_SUBNEG_IAC;
                    break;
                    
                default:
                    telnet.subneg[telnet.sn_ptr++] = i;
                    
                    if(telnet.sn_ptr > sizeof(telnet.subneg) - 5) {
                        LogStream::sendError() << "telnet: subneg overflow" << endl;
                        telnet.sn_ptr = 0;
                        telnet.state = TNS_NORMAL;
                    }
                    break;
            }
            break;
            
        case TNS_SUBNEG_IAC:
            switch(i) {
                case IAC:
                    telnet.subneg[telnet.sn_ptr++] = IAC;
                    
                    if(telnet.sn_ptr > sizeof(telnet.subneg) - 5) {
                        LogStream::sendError() << "telnet: subneg overflow" << endl;
                        telnet.sn_ptr = 0;
                        telnet.state = TNS_NORMAL;
                    } else
                        telnet.state = TNS_SUBNEG;
                    break;
                    
                case SE:
                    if(telnet.sn_ptr >= 5 && 
                            telnet.subneg[0] == TELOPT_VIA)
                    {
                        if (!peer_is_local_proxy( this )) {
                            LogStream::sendWarning( ) << "telnet: VIA from "
                                << realip << " ignored, not a local proxy" << endl;
                        } else {
                            telnet.subneg[telnet.sn_ptr] = 0;

                            ViaRecord v;

                            v.first = *(in_addr*)(telnet.subneg + 1);
                            v.second = (char*)telnet.subneg + 1 + sizeof(in_addr);

                            via.push_back(v);

                            LogStream::sendError()
                                << "got via: "
                                << v.second << "(" << inet_ntoa(v.first) << ")"
                                << endl;

                            if (banManager->checkVerbose( this, BAN_ALL ))
                                return -1;
                        }
                    }

                    if (telnet.sn_ptr >= 3 
                            && telnet.subneg[0] == TELOPT_TTYPE
                            && telnet.subneg[1] == TELQUAL_IS)
                    {
                        telnet.subneg[telnet.sn_ptr] = 0;
                        telnet.ttype = ttype_lookup((const char *)telnet.subneg + 2);

                        // Mudlet speaks UTF-8: answer the codepage menu on the player's behalf.
                        // The line goes through the input buffer and the usual nanny path.
                        // Backdoor and wrapped sockets sit in CON_CODEPAGE too but read a
                        // different first line, so they are left alone.
                        char choice = utf8_menu_choice( );
                        if (telnet.ttype == TTYPE_MUDLET && connected == CON_CODEPAGE && choice
                                && !ServerSocketContainer::isBackdoor( control )
                                && !ServerSocketContainer::isWrapped( control )) {
                            greeting_due = 0;
                            inputChar( choice );
                            inputChar( '\n' );
                        } else
                            NannyHandler::greet( this );
                    }
                    telnet.state = TNS_NORMAL;
                    break;
            }
            break;
            
        case DO:
            switch (i) {
                case TELOPT_COMPRESS:
                case TELOPT_COMPRESS2:
                    startMccp(i);
                    break;
                case GMCP:
                    outOfBandManager->run("protoInit", ProtoInitArgs(this, "GMCP"));
                    break;
                case TELOPT_MSSP:
                    mssp_send_telnet(this);
                    break;
                case TELOPT_EOR:
                    SET_BIT(oob_proto, OOB_EOR);
                    break;
                case TELOPT_MSP:
                    SET_BIT(oob_proto, OOB_MSP);
                    msp_ambience_reset(this);
                    break;
                case TELOPT_TM:
                    // Sent after IAC IP/AO (e.g. Ctrl-C): the client drops all
                    // our output until the timing mark is answered. WONT, not
                    // WILL: a naive client cannot take it as a fresh offer.
                    static const unsigned char tm_wont_str[] = { IAC, WONT, TELOPT_TM };
                    writeRaw(tm_wont_str, sizeof(tm_wont_str));
                    break;
            }
            telnet.state = TNS_NORMAL;
            break;

        case WONT:
            // A client that will not name itself gets the greeting at once.
            if (i == TELOPT_TTYPE)
                NannyHandler::greet( this );
            telnet.state = TNS_NORMAL;
            break;

        case WILL:
            switch (i) {
                case TELOPT_TTYPE:
                    static const unsigned char ttype_qry_str[] = { 
                        IAC, SB, TELOPT_TTYPE, TELQUAL_SEND, IAC, SE };
                    writeRaw(ttype_qry_str, sizeof(ttype_qry_str));
                    break;
            }
            telnet.state = TNS_NORMAL;
            break;

        case DONT:
            switch (i) {
                case TELOPT_COMPRESS:
                case TELOPT_COMPRESS2:
                    if (compressing == i)
                        stopMccp();
                    break;
                case TELOPT_EOR:
                    REMOVE_BIT(oob_proto, OOB_EOR);
                    break;
                case TELOPT_MSP:
                    REMOVE_BIT(oob_proto, OOB_MSP);
                    break;
            }
            telnet.state = TNS_NORMAL;
            break;

        default:
            LogStream::sendError() << "telnet: unknown state " << telnet.state << ":" << i << endl;
            telnet.state = TNS_NORMAL;
    }

    return i;
}



bool 
Descriptor::wsHandlePassThrough(unsigned char *buf, int rc)
{
    for(int i=0;i<rc;i++)
        if (!noTelnet()) {
            if(inputTelnet( buf[i] ) < 0)
                return false;
        } else {
            if(inputChar( buf[i] ) < 0)
                return false;
        }

    return true;
}


static void
translate(Json::Value &val)
{
    if(val.isString()) {
        val = utf2koi(val.asString());
        return;
    }

    for(Json::Value::iterator i=val.begin();i!=val.end();i++) {
        translate(*i);
    }
}

static int 
mprog_editorsave(Character *ch, const DLString &text)
{
    FENIA_CALL(ch, "EditorSave", "s", text.c_str());
    return 0;
}

RPCRUN(editor_save)
{
    DLString text = args[0];

    PCharacter *pch = ch->getPC();

    if(pch) {
        pch->getAttributes().handleEvent(WebEditorSaveArguments(pch, text));
        LogStream::sendNotice() << "editor_save: " << text << endl;
        mprog_editorsave(pch, text);
    }
}

extern Descriptor *widget_capture_desc; // defaultbufferhandler.cpp
extern DLString *widget_capture_sink;

/* Clears the capture even when the command throws. */
struct WidgetCapture {
    WidgetCapture(Descriptor *d, DLString *sink) {
        widget_capture_desc = d;
        widget_capture_sink = sink;
    }
    ~WidgetCapture() {
        widget_capture_desc = 0;
        widget_capture_sink = 0;
    }
};

/** The web client's widget help sheet: run one read-only info command and send
 *  its output back as widget_help_result instead of printing it in the terminal.
 *  Only the commands below: this is not a second console_in. */
RPCRUN(widget_help)
{
    Descriptor *d = ch->desc;
    if (!d || args.empty())
        return;

    DLString what = args[0];
    DLString arg = args.size() > 1 ? args[1] : DLString::emptyString;
    DLString line;

    if (what == "quest" || what == "affects") {
        line = what;
    } else if (what == "whois") {
        if (arg.empty() || arg.size() > 32)
            return;
        for (DLString::size_type i = 0; i < arg.size(); i++)
            if (!dl_isalpha(arg[i]))
                return;
        line = "whois " + arg;
    } else {
        return;
    }

    DLString text;
    {
        WidgetCapture capture(d, &text);
        interpret(ch, line.c_str());
    }

    Json::Value out;
    out["command"] = "widget_help_result";
    out["args"][0]["what"] = what;
    out["args"][0]["arg"] = arg;
    out["args"][0]["text"] = text;
    d->writeWSCommand(out);
}

// Defined in nannyhandler.cpp: the login-name availability check the nanny's name
// step uses, shared so the web-creation form's inline result cannot drift from it.
DLString nanny_check_login_name(const DLString &rawName);

/** One argument of an rpc frame as a string, or nothing.
 *
 * asString() converts a string, a number, a boolean and null; on an array or an
 * object it throws Json::LogicError. That is not our exception type, nothing on
 * this path catches it, and it reached std::terminate: ONE frame of the shape
 * {"command":"console_in","args":[["look"]]} took the whole world down, from any
 * client, logged in or not. Found by the settings dialog's hostile-input
 * battery; the hole is older than that command and reachable through every verb
 * that takes arguments. */
static bool ws_argument(const Json::Value &arg, DLString &out)
{
    if (arg.isArray() || arg.isObject())
        return false;

    out = arg.asString();
    return true;
}

bool
Descriptor::wsHandlePayload(const Json::Value &cmd)
{
    const Json::Value &verb = cmd["command"];
    if (verb.isArray() || verb.isObject()) {
        LogStream::sendError() << "WebSocket RPC: command is not a name" << endl;
        return true;
    }

    DLString name = verb.asString();
    std::vector<DLString> args;

    for(Json::Value::const_iterator i=cmd["args"].begin(); i != cmd["args"].end();i++) {
        DLString arg;
        if (!ws_argument(*i, arg)) {
            // A whole frame is dropped rather than half-read: an argument this
            // side cannot make sense of means the rest of them cannot be
            // trusted to line up either. The connection stays open, because a
            // broken client is not a reason to disconnect a player.
            LogStream::sendError() << "WebSocket RPC: '" << name.substr(0, 32)
                                   << "' got a non-scalar argument" << endl;
            return true;
        }

        args.push_back(arg);
    }

    /* Any frame from the player's own playing socket is proof the session is
     * alive, so it keeps the resume window open (resume.h). Without this the
     * token only moved on prompts: a player who sat idle past RESUME_TTL had
     * none left, and when the line then dropped the lostlink sweep quit them
     * at once. The web client pings while in the world for exactly this.
     * Switched into a mob, getPC() is the immortal (switchedFrom), the same
     * owner webPrompt issues the token to -- and resume refuses a switched
     * body anyway. A mob's own frames (never a web socket) give null. */
    if (character && connected == CON_PLAYING)
        resume_token_touch(character->getPC());

    // special case as we don't need Character to run console-in rpc
    if(name == "console_in") {
        // The args vector above is already checked; reading the raw json a
        // second time would walk straight back into the crash.
        string arg = args.empty() ? string() : args.front().c_str();
        for(string::iterator i = arg.begin();i != arg.end();i++) {
            unsigned char c = *i;

            // A browser never types control bytes, but a crafted link or frame
            // can carry them, and the line reader obeys backspace: a click that
            // looked like 'look <word>' could erase its own prefix and run
            // another command. Keep line breaks (multi-line paste), make a tab
            // a space, drop the rest.
            if (c == '\t')
                c = ' ';
            else if ((c < ' ' && c != '\n' && c != '\r') || c == 0x7f)
                continue;

            if(inputChar(c) < 0)
                return false;
        }
    } else if(name == "resume") {
        /* Also character-less, and necessarily so: this is what a returning web
         * client sends INSTEAD of logging in. The token never goes through
         * console_in, which would put a password-equivalent into the command
         * log. Either answer puts the client back on a known path -- resumed,
         * or told to start the ordinary login. */
        ResumeResult r = args.empty() ? RESUME_FINAL : resume_attach(this, args.front());
        if (r == RESUME_OK) {
            /* resume_attach spent the token, and the next one used to come
             * only with a prompt -- which a quiet resume never produces. Until
             * the player typed, a second drop found no token and the lostlink
             * sweep quit the body at once. Hand the fresh one over right here;
             * the client also takes this as "in the world" (keepalive on). */
            std::vector<DLString> ok;
            if (character && character->getPC())
                ok.push_back(resume_token_issue(character->getPC()));
            writeWSCommand("resume_ok", ok);
        } else {
            // 'final' -> the token is dead, log in now; 'retry' -> our own old
            // socket may just not be linkdead yet, ask again. Lets a deliberate
            // quit (token cleared) skip the client's whole retry budget.
            std::vector<DLString> reason;
            reason.push_back(r == RESUME_FINAL ? "final" : "retry");
            writeWSCommand("resume_failed", reason);
        }
    } else if(name == "account_enter") {
        /* Character-less like `resume`, and necessarily so: the web broker minted
         * a one-use token after proving the account's identity on the site, and
         * the client presents it here INSTEAD of a name and password. The token
         * never goes through console_in, so a password-equivalent stays out of the
         * command log. See entrytoken.cpp. */
        DLString reason;
        bool ok = !args.empty() && entry_token_redeem(this, args.front(), reason);
        std::vector<DLString> why;
        if (!ok && !reason.empty())
            why.push_back(reason);
        writeWSCommand(ok ? "account_enter_ok" : "account_enter_failed", why);
    } else if(name == "chat_subscribe") {
        /* Character-less like `ping`, and necessarily so: the chat panel is a
         * property of this browser tab, not of whoever is playing in it. A
         * client that reconnects and re-subscribes out of its own stored
         * preference does so at the login prompt, before there is a character
         * to hang the flag on; and once it is set, quitting to the prompt and
         * entering an alt on the same socket keeps the panel fed with no
         * second request. The flag dies with the descriptor, so there is
         * nothing to clean up and nothing stored per player. */
        bool off = !args.empty() && args.front() == "off";

        if (off)
            REMOVE_BIT(oob_proto, OOB_CHAT);
        else
            SET_BIT(oob_proto, OOB_CHAT);

        Json::Value out;
        out["command"] = "chat_state";
        out["args"][0]["on"] = off ? 0 : 1;
        out["args"][0]["playing"] = (character && connected == CON_PLAYING) ? 1 : 0;
        if (character && !character->is_npc())
            out["args"][0]["who"] = character->getNameC();
        writeWSCommand(out);
    } else if(name == "list_subscribe") {
        /* Character-less for the same reason as chat_subscribe: the frames are
         * wanted by this client, whoever plays in it. "off" stops them. */
        if (!args.empty() && args.front() == "off")
            REMOVE_BIT(oob_proto, OOB_LIST);
        else
            SET_BIT(oob_proto, OOB_LIST);
    } else if(name == "ping") {
        /* Character-less too, and its only job is to prove the socket still
         * carries traffic in both directions. A phone that has been suspended
         * hands the tab back with readyState still OPEN over a connection the
         * OS has already torn down; the client cannot tell the difference
         * until something it sends comes back. */
        writeWSCommand("pong", std::vector<DLString>());
    } else if(name == "check_name") {
        /* Character-less: the /newui web-creation form asks this while filling
         * the name field, BEFORE it commits the nanny's name step, so a taken
         * name shows inline instead of after submit. Availability only (letter
         * format is validated client-side); the nanny stays the authority and
         * re-asks if a name is taken in the gap. Echo the candidate so the client
         * can drop a stale reply that arrived after the field changed. */
        DLString candidate = args.empty() ? DLString::emptyString : args.front();
        DLString reason = nanny_check_login_name(candidate);
        Json::Value out;
        out["command"] = "check_name_result";
        out["args"][0]["name"] = candidate;
        out["args"][0]["ok"] = reason.empty();
        out["args"][0]["reason"] = reason;
        writeWSCommand(out);
    } else if(name == "client_src") {
        /* Character-less: the web client sends the ?src= label of the link
         * the visitor came by as soon as the socket opens, before any
         * character exists. Only a short slug is kept; the nanny stores it on
         * a newly created character for the newcomer reports. */
        DLString label;
        if (!args.empty())
            for (const char &c: args.front().substr(0, 32)) {
                char l = (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
                if ((l >= 'a' && l <= 'z') || (l >= '0' && l <= '9') || l == '-' || l == '_')
                    label += l;
            }
        client_src = label;
    } else if(name == "client_device") {
        /* Character-less, like client_src: a random id the web client mints
         * once per browser and sends on every fresh socket. Hex only, 16..64
         * chars; anything else is ignored and the old value stays. */
        DLString id = args.empty() ? DLString::emptyString : args.front();
        bool ok = id.size() >= 16 && id.size() <= 64;
        for (size_t i = 0; ok && i < id.size(); i++)
            ok = isxdigit((unsigned char)id[i]);
        if (ok) {
            id.toLower();
            client_device = id;
        }
    } else if(character) {
        RpcCommandManager::getThis()->run(character, name, args);
    } else {
        LogStream::sendError() << "no character for non-console-in RPC" << endl;
    }
        
    return true;
}


/** Largest websocket message we take, in payload bytes; past it the socket is
 *  closed instead of the message being buffered without limit. The big ones
 *  that are legitimate: editor_save of a web-edited Fenia script (the largest
 *  is ~140 KB of UTF-8 today, more once JSON-escaped) and script_put (~87 KB of
 *  base64). Twice the first, with room to grow. */
static const unsigned long long WS_MAX_MESSAGE = 512 * 1024;

/** Big-endian length of l bytes. False when the buffer does not hold them yet. */
static bool
read_uint(std::vector<unsigned char>::iterator begin, std::vector<unsigned char>::iterator end, int l, unsigned long long &rc)
{
    rc = 0;

    for(;l > 0;l--) {
        if(begin == end)
            return false;

        rc <<= 8;
        rc |= *begin++;
    }

    return true;
}

bool 
Descriptor::wsHandleFrame(unsigned char *buf, int rc)
{

    websock.frame.insert(websock.frame.end(), buf, buf + rc);

    for(;;) {
        if(websock.frame.size() < 2) {
            return true;
        }

        int hlen = 2;
        unsigned long long rawlen = websock.frame[1] & 0x7f;

        if(rawlen == 126) {
            if(!read_uint(websock.frame.begin() + 2, websock.frame.end(), 2, rawlen))
                return true;
            hlen += 2;
        } else if(rawlen == 127) {
            if(!read_uint(websock.frame.begin() + 2, websock.frame.end(), 8, rawlen))
                return true;
            hlen += 8;
        }

        // Checked as soon as the header is in, before the body is waited for: a
        // declared length past the ceiling, or a fragmented message growing
        // past it, closes the socket.
        if(rawlen > WS_MAX_MESSAGE || websock.payload.size() + rawlen > WS_MAX_MESSAGE) {
            LogStream::sendError() << "WebSock: message over " << WS_MAX_MESSAGE
                                   << " bytes from " << host << ", closing" << endl;
            return false;
        }

        int len = (int)rawlen;

        if(websock.frame[1] & 0x80) {
            hlen += 4;
        }

        if(websock.frame.size() < (size_t)(len + hlen))
            return true;
     
        switch(websock.frame[0] & 0xf) {
            case 0: // continuation
            case 1: // text?! (we never negotiated text)
            case 2: // binary
                if(websock.frame[1] & 0x80) // Apply mask
                    for(int i = hlen, j = 0; i < hlen + len;i++, j=((j+1) % 4))
                        websock.frame[i] ^= websock.frame[hlen - 4 + j];

                websock.payload.insert(websock.payload.end(), websock.frame.begin() + hlen, websock.frame.begin() + hlen + len);
                
                if(websock.frame[0] & 0x80) { // fin
                    string str(websock.payload.begin(), websock.payload.end());
                    std::vector<unsigned char>().swap(websock.payload);

                    Json::Value val;
                    Json::Reader reader;
                    
                    if(!reader.parse(str, val)) {
                        LogStream::sendError() << "Failed to parse WebSocket payload: " << reader.getFormattedErrorMessages() << endl 
                                                << str << endl;
                        return false;
                    }

                    if(!val.isObject()) {
                        LogStream::sendError() << "WebSocket RPC: expected object:" << endl
                                                 << str << endl;
                        return false;
                    }

                    translate(val);

                    if(!wsHandlePayload(val))
                        return false;
                }
                break;
            case 8: // close
                writeWebSock(0x8, &websock.payload[0], websock.payload.size()); // close
                LogStream::sendNotice( ) << "WebSock: received close from " << host << endl;
                return false;
            case 9: // ping
                writeWebSock(0xa, &websock.payload[0], websock.payload.size()); // pong
                std::vector<unsigned char>().swap(websock.payload);
                LogStream::sendNotice( ) << "WebSock: responding to ping from " << host << endl;
                break;
            default:
                LogStream::sendError( ) << "WebSock: opcode " << (websock.frame[0] & 0xf) << " is not supported" << endl;
                return false;
        }

        std::vector<unsigned char>(websock.frame.begin() + hlen + len, websock.frame.end()).swap(websock.frame);
    }

}

static void
sendVersion(Descriptor *d)
{
    Json::Value val;
    val["command"] = "version";
    val["args"][0] = "DreamLand Web Client/2.1";
    val["args"][1] = d->websock.nonce;
    LogStream::sendError( ) << "WebSock: sending server version" << endl;
    d->writeWSCommand(val);

    // The web client plays MSP lines only after this frame, and forgets it
    // on every 'version', so it goes right behind it.
    SET_BIT(d->oob_proto, OOB_MSP);
    Json::Value msp;
    msp["command"] = "msp";
    msp["args"][0] = true;
    d->writeWSCommand(msp);

    // The client dropped its ambience along with everything else: resend it.
    msp_ambience_reset(d);
}

bool 
Descriptor::wsHandleNeg(unsigned char *buf, int rc)
{
    websock.frame.insert(websock.frame.end(), buf, buf + rc);

    for(std::vector<unsigned char>::iterator i = websock.frame.begin();i != websock.frame.end();i++)
        switch(*i) {
            case '\0':
                LogStream::sendError( ) << "WebSock: negotiation failed: found null character in the header" << endl;
                return false;
            case '\r':
                websock.frame.erase(i);
                return wsHandleNeg(NULL, 0);
            case '\n':
                if(websock.cmd.empty()) {
                    websock.cmd = std::string(websock.frame.begin(), i);

                    LogStream::sendError( ) << " cmd=" << websock.cmd << endl;
                } else if(websock.frame.begin() != i) {
                    std::vector<unsigned char>::iterator colon = std::find(websock.frame.begin(), i, (unsigned char)':');
                    if(colon == i-1 || *(colon+1) != ' ') {
                        LogStream::sendError( ) << "WebSock: negotiation failed: no colon in the header" << endl;
                        return false;
                    }
                    DLString key(std::string(websock.frame.begin(), colon)), val(std::string(colon+2, i));

                    LogStream::sendError( ) << "WebSock: hdr: " << key << ": '" << val << "'" << endl;
                    websock.headers[key] = val;
                } else {
                    unsigned char hash[SHA_DIGEST_LENGTH];
                    DLString msg(websock.headers["Sec-WebSocket-Key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");

                    SHA1((const unsigned char*)msg.c_str(), msg.size(), hash);
                    std::string accept = base64_encode(hash, SHA_DIGEST_LENGTH);

                    LogStream::sendError( ) << "WebSock: accept=" << accept << endl;

                    writeFd( "HTTP/1.1 101 Switching Protocols\r\n" );
                    writeFd( "Server: WebSockify Python/2.7.12\r\n" );
                    writeFd( "Date: Wed, 25 Apr 2018 02:52:48 GMT\r\n");
                    writeFd( "Upgrade: websocket\r\n" );
                    writeFd( "Connection: Upgrade\r\n" );
                    writeFd( (DLString("Sec-WebSocket-Accept: ") + accept + "\r\n").c_str() );
                    writeFd( "Sec-WebSocket-Protocol: binary\r\n" );
                    writeFd( "\r\n" );
                    websock.state = WS_ESTABLISHED;

                    DLString proxyFor(websock.headers["X-Forwarded-For"]);

                    if(!proxyFor.empty()) {
                        DLString hop;

                        if (!peer_is_local_proxy( this )) {
                            LogStream::sendWarning( ) << "WebSock: X-Forwarded-For from "
                                << realip << " ignored, not a local proxy" << endl;
                        } else if ((hop = NetLists::lastHop( proxyFor )).empty( )) {
                            LogStream::sendWarning( ) << "WebSock: X-Forwarded-For '"
                                << proxyFor << "' ends in no address, ignored" << endl;
                        } else {
                            ViaRecord v;

                            if (!inet_aton( hop.c_str( ), &v.first ))
                                v.first.s_addr = 0;

                            v.second = hop;
                            via.push_back(v);

                            if (banManager->checkVerbose( this, BAN_ALL )) {
                                // Send the ban notice now: closing the socket
                                // drops whatever is still queued.
                                LogStream::sendWarning( ) << "WebSock: banned address "
                                    << hop << ", closing" << endl;
                                process_output( this, false );
                                return false;
                            }
                        }
                    }

                    // Generate unique client ID, to be used when creating secure clickable action links.
                    // It is the only thing that stops player text from forging an any-command link
                    // in the web client, so it must not be predictable: create_nonce() is rand().
                    websock.nonce = create_secure_nonce(8);

                    // Never the nonce: whoever reads the log could forge this session's links.
                    LogStream::sendNotice( ) << "WebSock: Success! " << host << endl;
                    sendVersion(this);

                    if (ServerSocketContainer::isBackdoor( control ))
                        BackdoorHandler::init( this );
                    else
                        NannyHandler::init( this );
                }

                std::vector<unsigned char>(i+1, websock.frame.end()).swap(websock.frame);
                
                if(websock.state == WS_ESTABLISHED) {
                    return wsHandleFrame(NULL, 0);
                }

                return wsHandleNeg(NULL, 0);
        }

    return true;
}

bool Descriptor::readInput( )
{
    unsigned char buf[256];

    for(;;) {
        int rc;

        rc = read(descriptor, (char *)buf, sizeof(buf));

        if ( rc > 0 ) {
            switch(websock.state) {
                case WS_NEGOTIATING:
                    if(!wsHandleNeg(buf, rc))
                        return false;
                    break;
                case WS_ESTABLISHED:
                    if(!wsHandleFrame(buf, rc))
                        return false;
                    break;
                case WS_DISABLED:
                    if(!wsHandlePassThrough(buf, rc))
                        return false;
                    break;
                default:
                    LogStream::sendWarning( ) << "Unknown WebSock state." << endl;
                    return false;
            }
            
        } else if ( rc == 0 ) {
            LogStream::sendWarning( ) << "EOF encountered on read." << endl;
            return false;
        } else if ( errno == EWOULDBLOCK ) {
            break;
        } else {
            LogStream::sendError( ) << "Read_from_descriptor::" << strerror( errno ) << endl;
            return false;
        }
    }
    
    return true;
}



bool Descriptor::noIAC( )
{
    return character && IS_SET(character->add_comm, COMM_NOIAC); 
}

bool Descriptor::noTelnet( )
{
    return connected == CON_PLAYING 
            && character 
            && IS_SET(character->add_comm, COMM_NOTELNET);
}

/*
 * Queue a telnet command behind the text already in the output buffer.
 * send() would run it through the codepage table or iconv, which turns
 * IAC GA into two Cyrillic letters in UTF-8 mode.
 */
void Descriptor::sendTelnet(const unsigned char *cmd, int len)
{
    if (websock.state != WS_DISABLED)
        return;

    while (outtop + len >= outsize) {
        if (outsize >= 6*32000) {
            LogStream::sendWarning( ) << "Buffer overflow for " << host << ". Closing." << endl;
            outtop = 0;
            close( );
            return;
        }

        char *buf = ( char* )malloc( 2 * outsize );
        memcpy( buf, outbuf, outtop );
        free( outbuf );
        outbuf = buf;
        outsize *= 2;
    }

    memcpy( outbuf + outtop, cmd, len );
    outtop += len;
}

