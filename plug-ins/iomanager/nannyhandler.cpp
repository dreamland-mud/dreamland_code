/* $Id$
 *
 * ruffina, 2004
 */
#include "logstream.h"
#include "plugininitializer.h"
#include "descriptor.h"
#include "colour.h"
#include "mudtags.h"
#include "codepage.h"
#include "defaultbufferhandler.h"
#include "interprethandler.h"
#include "ban.h"
#include "descriptorstatemanager.h"
#include "resume.h"
#include "comm.h"
#include "badnames.h"
#include "dl_ctype.h"
#include "xmlattributecoder.h"
#include "serversocketcontainer.h"

#include <jsoncpp/json/json.h>
#include "pcharacter.h"
#include "player_utils.h"
#include "string_utils.h"
#include "npcharacter.h"
#include "pcharactermanager.h"
#include "accountmanager.h"
#include "accountaudit.h"
#include "linkingcode.h"
#include "accountwall.h"
#include "emailcode.h"
#include "room.h"
#include "object.h"
#include "configurable.h"
#include "dreamland.h"
#include "alignment.h"
#include "loadsave.h"
#include "merc.h"

#include "websocketrpc.h"
#include "nannyhandler.h"
#include "iomanager.h"
#include "mssp.h"
#include "feniamanager.h"
#include "wrappermanagerbase.h"
#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"
#include "subr.h"
#include "native.h"

#include "def.h"

HOMETOWN(frigate);

using namespace Scripting;
NMI_INIT(NannyHandler, "няня");
bool password_check( PCMemoryInterface *pci, const DLString &input );

using namespace std;

/*
 * This descriptor's nanny handler, the keeper of the password proof.
 */
static NannyHandler::Pointer nanny_of( Descriptor *d )
{
    if (!d)
        return NannyHandler::Pointer( );

    for (handle_input_t::iterator i = d->handle_input.begin( ); i != d->handle_input.end( ); i++) {
        NannyHandler::Pointer nh = i->getDynamicPointer<NannyHandler>( );
        if (nh)
            return nh;
    }
    return NannyHandler::Pointer( );
}

/*
 * Did this login prove the password of the saved character it now carries?
 * Before the password the nanny's login shell already carries whatever name
 * was typed, so the name alone proves nothing.
 */
static bool password_proven( PCharacter *ch )
{
    Descriptor *d = ch->desc;

    if (!d || d->connected != CON_NANNY)
        return false;

    NannyHandler::Pointer nh = nanny_of( d );
    if (!nh || nh->provenName.getValue( ).empty( ) || nh->provenName.getValue( ) != ch->getName( ))
        return false;

    return PCharacterManager::find( ch->getName( ) ) != 0;
}

void NannyHandler::extractNewbie(Character *ch)
{
    ::Object *obj, *obj_next;

    // Creation is being abandoned (droplink / timeout / link close). Drop any
    // identity a redeem parked against this name, and any code this session minted
    // for it, so neither can later attach to a different person who reuses the
    // freed name. Every abandon path funnels here.
    // getName lives on the PC interface (Character has only getNameC/getNameP), and
    // getPC() is valid here -- quit() below dereferences it too.
    // A saved character keeps its codes: a code minted at the account wall must
    // outlive a dropped phone socket, and a stranger who only typed the name must
    // not be able to cancel it.
    AccountManager::clearPendingAttach( ch->getPC( )->getName( ) );
    if (PCharacterManager::find( ch->getPC( )->getName( ) ) == 0)
        LinkingCode::dropFor( ch->getPC( )->getName( ) );

    if (ch->in_room)
        char_from_room( ch );

    char_from_list( ch, &newbie_list );
    
    for (obj = ch->carrying; obj != 0; obj = obj_next) {
        obj_next = obj->next_content;
        extract_obj_1( obj, true );
    }

    for (Character *wch = char_list; wch != 0; wch = wch->next) {
        if (wch->reply == ch)
            wch->reply = 0;
    }
    
    PCharacterManager::quit( ch->getPC( ) );
    mprog_extract( ch, true );
    ddeallocate( ch );
}

void NannyHandler::close( Descriptor *d )
{
    Character *ch = d->character;

    if (ch) {
        LogStream::sendWarning( ) << "Closing nanny link to " << ch->getPC()->getName( ) << '.' << endl;
        extractNewbie(ch);
        d->character = NULL;
    }
}

void NannyHandler::init( Descriptor *d )
{
    NannyHandler *nanny = new NannyHandler;
    
    d->handle_input.clear( );
    d->handle_input.push_front( nanny );

    /* A plain telnet greeting waits until the client answers the TTYPE
     * question (Descriptor::inputTelnet calls greet()), at most GREETING_WAIT
     * seconds (IOManager::ioRead). Mudlet gets its codepage picked for it on
     * that answer and skips the greeting: otherwise the codepage menu flashed
     * up and was cleared away a moment later. */
    if (!is_websock( d )
        && !ServerSocketContainer::isWrapped( d->control )
        && !ServerSocketContainer::isBackdoor( d->control ))
    {
        d->greeting_due = dreamland->getCurrentTime( ) + GREETING_WAIT;
        return;
    }

    doGreeting( d );
}

void NannyHandler::greet( Descriptor *d )
{
    if (!d->greeting_due)
        return;

    d->greeting_due = 0;
    doGreeting( d );
}

void NannyHandler::initRemort( Descriptor *d )
{
    NannyHandler *nanny = new NannyHandler;

    d->handle_input.clear( );
    d->handle_input.push_back( nanny );
    nanny->doPlace( d );
}

void NannyHandler::doGreeting( Descriptor *d )
{
    time_t clock = dreamland->getCurrentTime( );
    struct tm * now = localtime( &clock );

    if(is_websock(d))
        return;

    d->send( ANSI_CLEARSCR ANSI_HOME ANSI_COLOR_RESET "\n\r" );
    
    if ((now->tm_mon == 11 && now->tm_mday >= 24)
        || (now->tm_mon == 0 && now->tm_mday <= 8))
    {
        do_help( d, "newyear", true );
    }
    else
        do_help( d, "greeting", false );
}

void NannyHandler::doCodepage( Descriptor *d, char *arg )
{
    int num;

    // Typed before the greeting went out: the menu below answers instead.
    d->greeting_due = 0;

    if (!arg[0] 
        || (num = arg[0] - '1') < 0
        || num >= NCODEPAGES)
    {
        ostringstream buf;

        for (int i = 0; i < NCODEPAGES; i++)
            buf << "  " << i + 1 << ") " << russian_codepages[i].name << endl;
        
        buf << endl << "Select your codepage: ";
        d->send( buf.str( ).c_str( ) );
        return;
    }

    d->buffer_handler = new DefaultBufferHandler( num );
    doPlace( d );
}

void NannyHandler::doPlace( Descriptor *d )
{
    static Scripting::IdRef ID_CONNECT( "onConnect" );
    
    d->send( "\r\n" ANSI_HOME ANSI_CLEARSCR );

    if (d->character == NULL)
        d->associate( PCharacterManager::getPCharacter( ) );
    
    d->connected = CON_NANNY;
    char_to_list( d->character, &newbie_list );
    
    if (!invoke( ID_CONNECT, d, Scripting::RegisterList( ) )) {
        d->send("Front door is closed, please use backdoor.\n");
        d->close( );
    }
}

void NannyHandler::doInterpret( Descriptor *d, char *arg )
{
    static Scripting::IdRef ID_INPUT( "onInput" );
    
    Scripting::RegisterList regList;

    regList.push_back( arg );
    invoke( ID_INPUT, d, regList ); 
}


int NannyHandler::handle(Descriptor *d, char *arg) 
{
    // MUD-list crawlers without telnet negotiation ask in plain text at the login screen.
    if (mssp_is_request(arg)) {
        mssp_send_plain(d);
        return 0;
    }

    switch (d->connected) {
    case CON_CODEPAGE:
        doCodepage( d, arg );
        break;
    
    case CON_NANNY:
        doInterpret( d, arg );
        break;

    default:
        LogStream::sendError( ) << "nanny: unknown descriptor state " << d->connected << endl;
        break;
    }

    return 0;
}

void NannyHandler::prompt( Descriptor *d )
{
    if (d->character 
        && !d->character->getPC()->getName( ).empty( )
        && d->echo)
    {
        d->character->send_to( "{R>{x ");
    }
}


void NannyHandler::setSelf( Scripting::Object * )
{
}

Scripting::Register NannyHandler::resolve(Descriptor *d)
{
    static Scripting::IdRef ID_TMP( "tmp" ), ID_NANNY( "nanny" ), ID_INTRO("intro");

    try {
        if (ServerSocketContainer::isNewNanny(d->control)) {
            return *(*Scripting::Context::root[ID_TMP])[ID_INTRO];
        }
        else {
            return *(*Scripting::Context::root[ID_TMP])[ID_NANNY];
        }
    }
    catch (const Scripting::Exception &e) {
        LogStream::sendWarning( ) << "nanny: " << e.what( ) << endl;
    }

    return Scripting::Register();
}

bool NannyHandler::invoke( Scripting::IdRef &id, Descriptor *d, Scripting::RegisterList regList )
{
    if (!FeniaManager::wrapperManager)
        return false;
        
    Scripting::Register tmpNanny = resolve(d);
    if (tmpNanny.type == Register::NONE)
        return false;

    try {
        regList.push_front( FeniaManager::wrapperManager->getWrapper( d->character ) );
        tmpNanny[id]( regList );
    }
    catch (const Scripting::Exception &e) {
        LogStream::sendWarning( ) << "nanny: " << e.what( ) << endl;
        return false;
    }
    
    return true;
}

/*--------------------------------------------------------------------------
 * nanny: login 
 *-------------------------------------------------------------------------*/
Character * NannyHandler::getCharacter( const RegisterList &args ) 
{
    Character *ch;

    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    FeniaManager::wrapperManager->getTarget( args.front( ), ch );
    return ch;
}

PCharacter * NannyHandler::getPlayer( const RegisterList &args ) 
{
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );

    return getPlayer( args.front( ) );
}

PCharacter * NannyHandler::getPlayer( const Register &arg ) 
{
    Character *ch;
    
    FeniaManager::wrapperManager->getTarget( arg, ch );

    if (ch->is_npc( ))
        throw Scripting::Exception("nanny invoked on npc");

    return ch->getPC( );
}

NMI_INVOKE( NannyHandler, generateDescription, "" )
{
    PCharacter *ch = getPlayer(args);
    DLString race = ch->getRace()->getName();
    DLString prof = ch->getProfession()->getName();
    DLString sex = sex_table.name(ch->getSex());
    
    Configurable::Pointer cfg = configReg->get("descriptions/" + race);
    if (!cfg) {
        LogStream::sendWarning() << "Nanny: auto-descr not found for " << ch->getName() << " race " << race << endl;
        return DLString::emptyString;
    }

    // A description entry is either a legacy flat RU string or a trilingual
    // { "en":.., "ru":.., "ua":.. } object. Serve the player's display
    // language, falling back to RU (the always-present slot).
    const Json::Value &entry = cfg->getValue()[prof][sex];
    if (entry.isString())
        return entry.asString() + "\n";

    static const char *langKeys[3] = { "en", "ru", "ua" };
    DLString text = entry[ langKeys[Player::displayLang(ch)] ].asString();
    if (text.empty())
        text = entry["ru"].asString();
    return text + "\n";
}

NMI_INVOKE( NannyHandler, checkPassword, "" )
{
    PCharacter *ch;
    DLString passwd;

    ch = getPlayer( args );
    passwd = args.back( ).toString( );

    if (!password_check( ch, passwd ))
        return Register( false );

    NannyHandler::Pointer nh = nanny_of( ch->desc );
    if (nh)
        nh->provenName.setValue( ch->getName( ) );
    return Register( true );
}

NMI_INVOKE( NannyHandler, link, "" )
{
    PCharacter *ch;
    
    ch = getPlayer( args );
    PCharacterManager::update( ch );

    char_from_list( ch, &newbie_list );
    char_to_list( ch, &char_list );

    InterpretHandler::init( ch->desc );
    return Register( );
}

NMI_INVOKE( NannyHandler, load, "" )
{
    PCharacter *ch_old, *ch_new;
    Descriptor *d;
    Room *room;
    
    ch_old = getPlayer( args );
    d = ch_old->desc;
    room = ch_old->in_room;

    ch_new = PCharacterManager::create( ch_old->getName( ) );
    d->handle_input.front( )->close( d );
    d->associate( ch_new );
    PCharacterManager::update( ch_new );

    char_to_room( ch_new, room );
    char_to_list( ch_new, &newbie_list );
    
    return FeniaManager::wrapperManager->getWrapper( ch_new ); 
}

NMI_INVOKE( NannyHandler, notifyCreated, "" )
{
    Character *ch = getCharacter( args );

    // Only the new-character path calls this (remort carries created in cremort),
    // so stamping here can't clobber a remorted character's original date.
    if (!ch->is_npc( ) && ch->getPC( )->getCreated( ) == 0)
        ch->getPC( )->setCreated( dreamland->getCurrentTime( ) );

    DescriptorStateManager::getThis( )->handle( 
             CON_CREATE_DONE, 
             CON_READ_MOTD,
             ch->desc );
    return Register( );
}

NMI_INVOKE( NannyHandler, notifyPlaying, "" )
{
    DescriptorStateManager::getThis( )->handle( 
             CON_READ_MOTD,
             CON_PLAYING,
             getCharacter( args )->desc );
    return Register( );
}

NMI_INVOKE( NannyHandler, notifyReconnect, "" )
{
    DescriptorStateManager::getThis( )->handle( 
             CON_BREAK_CONNECT,
             CON_PLAYING,
             getCharacter( args )->desc );
    return Register( );
}

NMI_INVOKE( NannyHandler, reconnect, "" )
{
    Character *ch, *twin;
    Descriptor *d;

    if (args.size( ) != 2)
        throw Scripting::NotEnoughArgumentsException( );
    
    FeniaManager::wrapperManager->getTarget( args.front( ), ch );
    FeniaManager::wrapperManager->getTarget( args.back( ), twin );
    
    d = ch->desc;
    d->handle_input.front( )->close( d );
    // A switch left behind with no socket on the mob would follow the
    // player into their own body.
    if (!twin->is_npc( ))
        char_unswitch( twin->getPC( ) );
    d->associate( twin );
    InterpretHandler::init( d );
    // This front-door reconnect now owns the character, so any web resume token
    // for it is stale: drop it, or a suspended tab that still holds it could
    // later resume in and silently evict this fresh session.
    resume_token_clear( twin->getPC( ) );
    return Register( );
}

NMI_INVOKE( NannyHandler, reanimate, "" )
{
    Character *ch, *twin;
    Descriptor *d;

    if (args.size( ) != 2)
        throw Scripting::NotEnoughArgumentsException( );
    
    try {
        FeniaManager::wrapperManager->getTarget( args.front( ), ch );
        FeniaManager::wrapperManager->getTarget( args.back( ), twin );
        
        while (( d = descriptor_find_named( ch->desc, ch->getPC()->getName( ) ) ))
            d->close( );

        if (!PCharacterManager::findPlayer( ch->getPC()->getName( ) ))
            return false;
        
        d = ch->desc;
        d->handle_input.front( )->close( d );
        if (!twin->is_npc( ))
            char_unswitch( twin->getPC( ) );
        d->associate( twin );
        InterpretHandler::init( d );
        // See reconnect: a front-door takeover invalidates any web resume token.
        resume_token_clear( twin->getPC( ) );
        return true;
    }
    catch (const Scripting::Exception &) {
        return false;
    }
}

NMI_INVOKE( NannyHandler, checkBan, "" )
{
    PCMemoryInterface *pci;
    Character *ch;
    Descriptor *d;
    
    ch = getPlayer( args );
    d = ch->desc;
    
    if (banManager->check( d, BAN_ALL ))
        return "banall";

    if (( pci = PCharacterManager::find( ch->getPC()->getName( ) ) )) {
        if (pci->getAttributes( ).isAvailable( "deny" ))
            return "deny";

        if (pci->get_trust( ) < LEVEL_IMMORTAL && banManager->check( d, BAN_PLAYER ))
            return "banplayer";
    }
    else {
        if (dreamland->hasOption( DL_NEWLOCK ))
            return "newlock";

        if (banManager->check( d, BAN_NEWBIES ))
            return "bannewbie";
    }

    if (dreamland->hasOption( DL_WIZLOCK )) 
        if (!pci || (!pci->isOnline( ) && pci->get_trust( ) < LEVEL_HERO))
            return "wizlock";
    
    return Register( );
}

/*
 * Same-account simultaneous-login block: the name of ANOTHER of the account's
 * mortal characters already in the world, or "" to let the login through. Called
 * by the Fenia nanny after the password is accepted and before the reconnect
 * step, so it never fires on a legit reconnect (that is the same char, excluded).
 */
NMI_INVOKE( NannyHandler, accountConflict, "" )
{
    PCharacter *ch = getPlayer( args );

    // Immortals are exempt (they switch, test, run several). Read trust from the
    // persisted memory interface, NOT ch: on the main port ch is the nanny dummy
    // (a pooled getPCharacter(); the real char is loaded later, in taskGreet), so
    // ch->get_trust() is the pool's leftover, not this player's. checkBan reads
    // trust off find() for exactly this reason.
    PCMemoryInterface *pci = PCharacterManager::find( ch->getName( ) );
    if (pci != 0 && pci->get_trust( ) >= LEVEL_IMMORTAL)
        return DLString::emptyString;

    DLString conflict = AccountManager::conflictingOnlineChar( ch->getName( ) );
    if (!conflict.empty( )) {
        Json::Value fields;
        fields["char"] = ch->getName( );
        fields["conflict"] = conflict;
        fields["channel"] = "nanny";
        AccountAudit::record( "login_block_conflict", fields );
    }

    return conflict;
}

/*
 * The account wall (accountwall.h): true when this login must link an account
 * before it enters the world. The Fenia nanny asks it right after the password
 * and walks the player through the link. A new character is not asked: its first
 * session is free, the wall meets it at the next login.
 */
NMI_INVOKE( NannyHandler, accountWall, "(ch): true, если персонаж ch не войдет в мир без аккаунта (стена аккаунтов, config/accounts.json)" )
{
    PCharacter *ch = getPlayer( args );
    return Register( account_wall_applies( ch->getName( ) ) );
}

/*
 * Midnight of the account wall deadline in server time (unix seconds), or 0 when
 * no deadline is set. accountnag reads it to tell a player the date ahead.
 */
NMI_INVOKE( NannyHandler, accountWallDeadline, "(): дата стены аккаунтов (unix-время, полночь по серверу) или 0, если не задана" )
{
    return Register( (int)account_wall_deadline( ) );
}

/*
 * The account wall's three doors, for the Fenia nanny after the password:
 * "link" (a code for the bots), "email" with one address word (a code by mail),
 * "code" with one code word (the digits from the letter). The `account` command
 * is not a nanny command, and must not become one: at the name prompt the login
 * shell already carries the typed name, password or not. So the wall runs the
 * command's own functions (comm registers them, accountwall.h), in these three
 * shapes only, for a walled character whose password this login proved.
 * Returns "" when nothing ran (no proof, not walled, a bad shape, or comm not
 * loaded: the wall tells the player to log in again), "sent" when a code was
 * mailed, "ok" otherwise.
 */
NMI_INVOKE( NannyHandler, accountWallRun, "(ch, action, arg): стена аккаунтов после пароля: аккаунт связать (link), аккаунт почта arg (email), аккаунт код arg (code); \"\" -- не выполнено, \"sent\" -- код отправлен на почту, \"ok\" -- выполнено" )
{
    PCharacter *ch = getPlayer( args );
    RegisterList::const_iterator i = args.begin( );
    DLString action, arg;

    if (++i == args.end( ))
        throw Scripting::NotEnoughArgumentsException( );
    action = i->toString( );
    if (++i != args.end( ))
        arg = i->toString( );

    if (!password_proven( ch ) || !account_wall_applies( ch->getName( ) ))
        return DLString::emptyString;

    if (action != "link") {
        if (action != "email" && action != "code")
            return DLString::emptyString;
        if (arg.empty( ) || arg.find_first_of( " \t" ) != DLString::npos)
            return DLString::emptyString;
    }

    AccountWallRunner runner = account_wall_runner( );
    if (!runner)
        return DLString::emptyString;

    return runner( ch, action, arg );
}

/*
 * True while a mailed code is waiting for this walled character (the wall says
 * "when the letter arrives" only then). Same password proof as accountWallRun.
 */
NMI_INVOKE( NannyHandler, accountWallMailPending, "(ch): стена аккаунтов: true, если для ch ждет код, отправленный на почту" )
{
    PCharacter *ch = getPlayer( args );
    DLString email;

    if (!password_proven( ch ))
        return Register( false );

    return Register( EmailCode::pending( ch->getName( ), email ) );
}

/*
 * attach-at-creation commit: apply the verified identity a redeem parked against
 * this newly created character (nanny V2 / Phase 4). Called by the Fenia nanny at
 * taskGreetNewbie, AFTER the character is saved and in allList -- attachChar keys
 * off that in-RAM index, so an earlier call would find nothing. A no-op when
 * nothing was parked, so it is safe to call on every new character. Returns "ok"
 * on a real attach, "" otherwise.
 */
NMI_INVOKE( NannyHandler, commitPendingAttach, "" )
{
    PCharacter *ch = getPlayer( args );

    bool attached = AccountManager::commitPendingAttach( ch->getName( ) );
    if (attached) {
        Json::Value fields;
        fields["char"] = ch->getName( );
        fields["account"] = AccountManager::accountOf( ch->getName( ) );
        AccountAudit::record( "pending_attach_commit", fields );
    }

    return attached ? DLString( "ok" ) : DLString::emptyString;
}

/*
 * attach-at-creation code mint (nanny V2 / Phase 4). The Fenia nanny's account
 * step calls this to hand a still-in-creation character a linking code marked
 * pendingCreation: a redeem parks the verified identity against the creating
 * name (recordPendingAttach), and commitPendingAttach applies it after the
 * character saves. Returns "DL-XXXXX", or "" when minting is not yet open
 * (LinkingCode::mintingEnabled -- the accounts half of the two-switch cutover,
 * flipped after the nanny soak). Gating here keeps the account step honest: the
 * nanny degrades an empty return to a "link later with the account command"
 * nudge instead of showing a code the redeem surface will refuse. Mirrors the
 * mintingEnabled/immortal gate in account.cpp account_link.
 */
NMI_INVOKE( NannyHandler, mintPendingLink, "" )
{
    PCharacter *ch = getPlayer( args );

    if (!LinkingCode::mintingEnabled( ) && !ch->is_immortal( ))
        return DLString::emptyString;

    DLString code = LinkingCode::mint( ch->getName( ), true );

    Json::Value fields;
    fields["char"] = ch->getName( );
    fields["channel"] = "nanny";
    AccountAudit::record( "code_mint_pending", fields );

    return code;
}

/*
 * A login session that holds a name only because its player walked away mid-creation:
 * a phone that locks drops the websocket without a FIN, and the server keeps the
 * descriptor until the hourly login sweep. Such a holder blocks every retry of the
 * same name with "already connected". It counts as abandoned when it is still in the
 * nanny, has no saved character (a new char reaches allList only at link; a
 * mid-remort char is registered, so it never counts) and has been silent for
 * STALE_CREATION_IDLE seconds -- so a player actively creating keeps the name.
 */
static const int STALE_CREATION_IDLE = 120;

static bool is_stale_creation( Descriptor *d )
{
    if (d->connected != CON_NANNY)
        return false;

    PCharacter *pc = d->character->getPC( );

    if (PCharacterManager::find( pc->getName( ) ))
        return false;

    return IOManager::getThis( )->idleSeconds( d ) >= STALE_CREATION_IDLE;
}

/*
 * Login-name availability, shared with the /newui web-creation front (the
 * character-less `check_name` WS command in Descriptor::wsHandlePayload). Mirrors the
 * availability half of the nanny's name step so the form's inline result cannot
 * disagree with what the nanny will accept. Letter-format is validated client-side;
 * this answers availability only. Returns "" when the name is free, else a short
 * reason the client maps to a message: "empty", "reserved" (badnames / mixed script),
 * "online" (someone connected under it), "exists" (a saved character owns it).
 *
 * The nanny accepts BOTH Latin and Cyrillic names (a Cyrillic name is transliterated
 * to a Latin login internally), so the check branches on script exactly as ackName
 * does. badNames->checkName's isalpha() is ASCII-only (the engine sets no LC_CTYPE),
 * so feeding it a KOI8 Cyrillic name would reject every RU/UA name -- the majority
 * here. The inbound WS frame is already koi8, so a Cyrillic name arrives as KOI8 bytes.
 */
DLString nanny_check_login_name(const DLString &rawName)
{
    DLString name = rawName;
    name.capitalize();

    if (name.empty())
        return "empty";

    // Classify the script: all-Latin, all-Cyrillic, or neither. A mixed or junk name
    // is never a valid login (the old ASCII-only path rejected this by accident; keep
    // that property explicitly).
    bool anyLatin = false, anyCyr = false, anyOther = false;
    for (int i = 0; i < (int)name.size(); i++) {
        char c = name[i];
        unsigned char uc = (unsigned char)c;
        if ((uc >= 'A' && uc <= 'Z') || (uc >= 'a' && uc <= 'z'))
            anyLatin = true;
        else if (dl_is_cyrillic(c))
            anyCyr = true;
        else
            anyOther = true;
    }

    if (anyOther || (anyLatin && anyCyr))
        return "reserved";

    if (anyCyr) {
        // Cyrillic name: the Russian badnames list, then find() -- which resolves a
        // Cyrillic name through the declension-aware russianName scan (the nanny's own
        // name step relies on the same, newbie/nanny ackName).
        if (!badNames->checkRussianName(name).empty())
            return "reserved";
        // Best-effort "someone is connecting under this name right now" hint. The stored
        // login is the ROMANISED name, so match against the Latin transliteration.
        // translitToLatin (C++) is context-free while the nanny's own login translit
        // (fenia utils/translit) is positional, so the two can differ for some names
        // (initial е -> Ye vs E, a few UA letters) and this hint then silently misses --
        // harmless, because the authoritative online-collision guard is ackName ->
        // checkName (descriptor_find_named on the real login) at submit, not this pre-check.
        Descriptor *holder = descriptor_find_named(NULL, String::translitToLatin(name));
        if (holder && !is_stale_creation(holder))
            return "online";
        if (PCharacterManager::find(name) != 0)
            return "exists";
        return DLString::emptyString;
    }

    // All-Latin name.
    if (!badNames->checkName(name).empty())
        return "reserved";
    Descriptor *holder = descriptor_find_named(NULL, name);
    if (holder && !is_stale_creation(holder))
        return "online";
    if (PCharacterManager::find(name) != 0)
        return "exists";

    return DLString::emptyString;
}

/*--------------------------------------------------------------------------
 * nanny: character creation
 *-------------------------------------------------------------------------*/
NMI_INVOKE( NannyHandler, checkName, "" )
{
    DLString name, rc;
    
    if (args.empty( ))
       throw Scripting::NotEnoughArgumentsException( );
    
    name = args.front( ).toString( );
    if (!(rc = badNames->checkName(name)).empty())
        return rc;

    // Close abandoned creations holding the name (that extracts their unfinished
    // character); a live holder still wins. close() nulls d->character, so the
    // next lookup moves past the closed one.
    Descriptor *d;
    while (( d = descriptor_find_named( NULL, name ) )) {
        if (!is_stale_creation( d ))
            return "already_connected";

        LogStream::sendNotice( ) << "Nanny: closing abandoned creation of " << name
                                 << " on descriptor " << d->descriptor << " from " << d->host << endl;
        IOManager::getThis( )->kickDescriptor( d );
    }

    return DLString::emptyString;
}

NMI_INVOKE( NannyHandler, checkRussianName, "" )
{
    DLString name;
    
    if (args.empty( ))
       throw Scripting::NotEnoughArgumentsException( );
    
    name = args.front( ).toString( );
    return badNames->checkRussianName( name );
}

NMI_INVOKE( NannyHandler, setupStats, "initial, non-random stat setup" )
{
    static const int STAT_DELTAS [] = {
        -4, // str
        -3, // int
        -3, // wis
        -3, // dex
        -3, // con
        -8, // cha
    };
    PCharacter *target;

    target = getPlayer( args );
    
    if (target->getHometown( ) != home_frigate && !target->isCoder( ))
        throw Scripting::Exception( "setupStats requested on non-newbie" );

    for (int i = 0; i < stat_table.size; i++) {
        int max_train = target->getMaxTrain( i );
        target->perm_stat[i] = max_train + STAT_DELTAS[i];
    }

    return Register( );
}

static int get_max_train( PCharacter *target, int stat )
{
    int max_train = target->getMaxTrain( stat );

    if (stat == STAT_CHA)
        max_train -= 5;
    
    return max_train;
}

NMI_INVOKE( NannyHandler, randomizeStats, "randomize player stats during rolling" )
{
    int i, sum;
    vector<int> marks;
    static const int MIN_THROW = 10;
    static const int MIN_SUM = 20;
    PCharacter *target;

    target = getPlayer( args );
    
    if (target->getHometown( ) != home_frigate && !target->isCoder( ))
        throw Scripting::Exception( "randomizeStats requested on non-newbie" );

    for (i = 0, sum = 0; i < stat_table.size; i++) {
        int max_train = get_max_train( target, i );
        target->perm_stat[i] = max( MIN_THROW, 
                                max_train - number_range( 0, 5 ) );
        sum += max_train - target->perm_stat[i];
    }
    
    marks.resize( stat_table.size, 0 );

    while (sum != MIN_SUM) {
        int j, m, d;
        
        for (j = 0, m = 0; j < stat_table.size; j++)
            m += marks[j];

        m /= stat_table.size;
        
        for ( ; ; ) {
            j = number_range( 0, stat_table.size - 1 );

            if (marks[j] == m) {
                marks[j] = m + 1;
                break;
            }
        }
        
        if (sum > MIN_SUM)
            d = min( get_max_train( target, j ) - target->perm_stat[j], 
                     number_range( 0, sum - MIN_SUM ) );
        else
            d = max( MIN_THROW - target->perm_stat[j], 
                     number_range( sum - MIN_SUM, 0 ) );
        
        target->perm_stat[j] += d;
        sum -= d;
    }

    return Register( );
}

NMI_INVOKE( NannyHandler, alignMin, "" )
{
    int a_min = ALIGN_EVIL;
    int a_max = ALIGN_GOOD;
    align_get_ranges(getPlayer(args), a_min, a_max);
    return a_min;
}

NMI_INVOKE( NannyHandler, alignMax, "" )
{
    int a_min = ALIGN_EVIL;
    int a_max = ALIGN_GOOD;
    align_get_ranges(getPlayer(args), a_min, a_max);
    return a_max;
}

NMI_INVOKE( NannyHandler, help, "" )
{
    DLString a;
    Character *target;

    if (args.size( ) != 2)
       throw Scripting::NotEnoughArgumentsException( );
    
    target = getCharacter( args );
    a = args.back( ).toString( );

    do_help( target, a.c_str( ) );
    return Register( );
}
