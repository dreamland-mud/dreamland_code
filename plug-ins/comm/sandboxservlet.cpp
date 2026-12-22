/* sandboxservlet -- /api/sandbox: a MORTAL synthetic test actor that lives across
 * requests, so fights, skills and mob reactions can run for real pulses with no
 * player character and no telnet session.
 *
 * One session at a time, always in room 1 (it keeps the test mobs). Actions:
 *   start {level, race, class, sex?, newbie?} -- build TestBot, raise it like
 *       'advance', train stats to the race/class cap, full heal. Remembers what
 *       room 1 held. newbie=false records 51 quest wins, so Player::isNewbie
 *       (and Fenia ch.newbie) is false and newbie-gated rules (the law) apply.
 *   cmd {commands: [..]}  -- run each through interpret(), return the output.
 *   read                  -- output gathered since the last call (fight rounds).
 *   stop                  -- extract the actor and its gear, and purge every mob
 *       and object in room 1 that was not there at start (corpses included).
 * The actor carries 'nosave' (PCharacter::save skips it) and 'sandbox' (raw_kill
 * parks it in LIMBO instead of a real death and marks 'sandbox_died'; the next
 * call reports it and ends the session). Idle 10 minutes = stopped by the reaper.
 * For the session the actor is in the player index (PCharacterManager::find), so
 * admin commands such as 'reward TestBot' reach it; sandbox_stop and extract_char
 * take it out again (fight_core/sandbox_index.h). 'nosave' keeps any pfile away.
 *
 * Lifecycle and the main-loop safety argument are the same as execservlet.cpp.
 * Auth: ops token.
 */
#include <set>
#include <time.h>

#include "servlet.h"
#include "servlet_utils.h"
#include "sandboxservlet.h"
#include "execcapture.h"
#include "commonattributes.h"
#include "xmlattributestatistic.h"
#include "class.h"
#include "exceptionclassnotfound.h"
#include "dlscheduler.h"
#include "iconvmap.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "npcharacter.h"
#include "core/object.h"
#include "race.h"
#include "pcrace.h"
#include "profession.h"
#include "descriptor.h"
#include "interp.h"
#include "commandinterpreter.h"
#include "commandbase.h"
#include "room.h"
#include "fight_extract.h"
#include "sandbox_index.h"
#include "loadsave.h"
#include "player_exp.h"
#include "math_utils.h"
#include "exception.h"
#include "logstream.h"
#include "merc.h"
#include "def.h"

static IconvMap utf2koi("utf-8", "koi8-u");

// Room 1: no exits, no_mob, test mobs. Its two aggressive blobs (vnum 190) leave
// the actor alone ONLY because a fresh PC's hometown is 'none' with recall 0, and
// 0 falls inside Limbo's vnum range (ai/aggression.cpp co-citizen rule). Give the
// actor a hometown or move the room and it dies on the first aggression pulse.
#define SANDBOX_ROOM 1
#define SANDBOX_IDLE 600

struct SandboxSession {
    PCharacter *ch;
    long long id;                      // pooled chars are recycled: match pointer AND id
    Descriptor *d;
    ExecCaptureBuffer *capture;
    time_t last;
    std::set<long long> mobs, objs;    // room 1 contents at start
};

static SandboxSession *session = 0;

enum { SANDBOX_CMD_UNKNOWN, SANDBOX_CMD_RAN, SANDBOX_CMD_REFUSED };

// By the command's own (English) name: every alias, language and prefix of
// these resolves to it. quit and account switch hand the session's descriptor
// to the nanny and swap the actor's index entry.
static const char *sandbox_denied[] = {
    "quit", "save", "switch", "delete", "remort", "password", "account", 0
};

/* interpret(), with the resolved command checked between lookup and run, so
 * the lookup and its side effects (hints, onUnknownCommand) happen once. */
static int sandbox_interpret(Character *ch, const DLString &cmd)
{
    InterpretArguments iargs;
    static int phases [] = {
        CMDP_LOG_INPUT,
        CMDP_GRAB_WORD,
        CMDP_FIND,
        CMDP_LOG_CMD,
        0
    };

    iargs.d = ch->desc;
    iargs.ch = ch;
    iargs.line = cmd;
    iargs.phases = phases;

    CommandInterpreter::getThis( )->run( iargs );

    if (!iargs.pCommand)
        return SANDBOX_CMD_UNKNOWN;

    for (int i = 0; sandbox_denied[i]; i++)
        if (iargs.pCommand->getName( ) == sandbox_denied[i])
            return SANDBOX_CMD_REFUSED;

    if (iargs.pCommand->dispatch( iargs ) == RC_DISPATCH_OK) {
        InterpretActorGuard guard( ch );
        iargs.pCommand->entryPoint( ch, iargs.cmdArgs );
    }

    return SANDBOX_CMD_RAN;
}

static bool sandbox_actor_alive(SandboxSession *s)
{
    for (Character *wch = char_list; wch != 0; wch = wch->next)
        if (wch == s->ch && wch->getID() == s->id)
            return true;
    return false;
}

/* The session is over: the actor "died", or a command extracted it outright.
 * Only an actor found in char_list (pointer and id) is ever dereferenced. */
static bool sandbox_ended()
{
    return session && (!sandbox_actor_alive(session)
        || session->ch->getAttributes().isAvailable("sandbox_died"));
}

/* Tear everything down. Returns the actor's last output. Detaches the session
 * first, so a throw from an extract hook cannot leave it half torn down. */
static DLString sandbox_stop()
{
    if (!session)
        return DLString::emptyString;

    SandboxSession *s = session;
    session = 0;

    DLString out = s->capture->take();

    if (sandbox_actor_alive(s)) {
        // Back in its own body first: a mob left holding the session's
        // descriptor, or a switchedFrom pointing at the pooled actor, outlives
        // the delete below.
        char_unswitch(s->ch);
        // extract_char drops the index entry too; doing it here as well keeps
        // comm clean even next to an older fight_core.
        sandbox_unindex(s->ch);
        extract_char(s->ch, true);
    }

    s->d->character = 0;
    delete s->d;                 // owns the capture buffer

    Room *room = get_room_instance(SANDBOX_ROOM);
    if (room) {
        Character *rch, *rch_next;
        for (rch = room->people; rch; rch = rch_next) {
            rch_next = rch->next_in_room;
            if (rch->is_npc() && s->mobs.count(rch->getID()) == 0)
                extract_char(rch, true);
        }

        Object *obj, *obj_next;
        for (obj = room->contents; obj; obj = obj_next) {
            obj_next = obj->next_content;
            if (s->objs.count(obj->getID()) == 0)
                extract_obj(obj);
        }
    }

    delete s;
    return out;
}

static DLString sandbox_start(Room *room, int level, const DLString &race,
                              const DLString &prof, int sex, bool newbie)
{
    session = new SandboxSession();
    session->capture = new ExecCaptureBuffer();
    session->last = time(0);

    for (Character *rch = room->people; rch; rch = rch->next_in_room)
        if (rch->is_npc())
            session->mobs.insert(rch->getID());
    for (Object *obj = room->contents; obj; obj = obj->next_content)
        session->objs.insert(obj->getID());

    Descriptor *d = new Descriptor();
    d->descriptor = -1;
    d->buffer_handler.setPointer(session->capture);
    d->connected = CON_PLAYING;
    session->d = d;

    PCharacter *ch = PCharacterManager::getPCharacter();
    session->ch = ch;
    session->id = ch->getID();
    ch->setName("TestBot");
    ch->getAttributes().getAttr<XMLEmptyAttribute>("nosave");
    ch->getAttributes().getAttr<XMLEmptyAttribute>("sandbox");
    // No exp: a level-up would announce TestBot on infonet, Discord and Telegram.
    ch->getAttributes().getAttr<XMLEmptyAttribute>("noexp");
    // Findable by name for the session (registered below), so a login can
    // reach it too: an empty password matches an empty input (password_check's
    // plain-text fallback). sandbox_unindex also keys on this password.
    ch->setPassword(create_secure_nonce(32));
    ch->lines = 0;
    // One past the isNewbie limit of 50 wins. Gone with the actor: it is never saved.
    // Quest code reads "questdata" as XMLAttributeQuestData (quest plugin, a
    // Statistic subclass): a plain Statistic there is a null deref on the first
    // quest. comm can't include quest headers, so allocate it by class name.
    if (!newbie) {
        try {
            AllocateClass::Pointer p = Class::allocateClass("XMLAttributeQuestData");
            XMLAttribute::Pointer attr(p.getDynamicPointer<XMLAttribute>());
            XMLAttributeStatistic *stat = p.getDynamicPointer<XMLAttributeStatistic>();
            if (attr && stat) {
                ch->getAttributes().addAttribute(attr, "questdata");
                stat->setVictories("sandbox", 51);
            }
        } catch (const ExceptionClassNotFound &) {
            LogStream::sendWarning() << "sandbox: quest plugin not loaded, TestBot stays a newbie" << endl;
        }
    }
    d->associate(ch);           // early, so the raise below is captured too
    ch->setRace(race);
    ch->setProfession(prof);
    ch->setSex(sex);

    // The race-derived body, as PCharacter::load applies it after reading a pfile.
    ch->size        = ch->getRace()->getSize();
    ch->detection   = ch->getRace()->getDet();
    ch->affected_by = ch->getRace()->getAff();
    ch->imm_flags   = ch->getRace()->getImm();
    ch->res_flags   = ch->getRace()->getRes();
    ch->vuln_flags  = ch->getRace()->getVuln();
    ch->form        = ch->getRace()->getForm();
    ch->parts       = ch->getRace()->getParts();
    ch->wearloc.set(ch->getRace()->getWearloc());

    // Same raise as 'advance' from level 1.
    ch->setLevel(1);
    ch->exp = ch->getExpToLevel();
    ch->max_hit = 20;
    ch->max_mana = 100;
    ch->max_move = 100;
    Player::advanceLevel(ch);
    for (int lev = 1; lev < level; lev++) {
        ch->exp += ch->getExpToLevel();
        ch->setLevel(lev + 1);
        Player::advanceLevel(ch);
    }

    for (int i = 0; i < stat_table.size; i++)
        ch->perm_stat[i] = ch->getMaxTrain(i);

    ch->hit = ch->max_hit;
    ch->mana = ch->max_mana;
    ch->move = ch->max_move;
    ch->position = POS_STANDING;

    char_to_room(ch, room);
    char_to_list(ch, &char_list);

    // Only a finished actor in char_list goes into the index: sandbox_stop
    // extracts (and unindexes) only what sandbox_actor_alive finds there.
    // A real profile called TestBot keeps its entry: update() would load that
    // memory into the actor.
    if (PCharacterManager::find(ch->getName()))
        LogStream::sendWarning() << "api/sandbox: TestBot is already in the player index, not registering" << endl;
    else
        PCharacterManager::update(ch);

    return session->capture->take();
}

static int sandbox_int_arg(const Json::Value &params, const char *name, int def)
{
    const Json::Value &args = params["args"];
    if (!args.isObject() || !args.isMember(name))
        return def;
    const Json::Value &v = args[name];
    if (v.isInt())
        return v.asInt();
    if (v.isString() && DLString(v.asString()).isNumber())
        return DLString(v.asString()).toInt();
    return def;
}

static void sandbox_reply(HttpResponse &response, const DLString &output, bool ended)
{
    Json::Value reply;
    reply["output"] = output.c_str();       // koi8: servlet_response_200_json converts the body
    reply["active"] = session != 0;
    if (ended)
        reply["ended"] = true;
    servlet_response_200_json(response, reply);
}

SERVLET_HANDLE(api_sandbox, "/sandbox")
{
    Json::Value params;

    if (!servlet_parse_params(request, response, params))
        return;

    if (!servlet_auth_ops(params, response))
        return;

    DLString action;
    if (!servlet_get_arg(params, response, "action", action))
        return;

    try {
        if (action == "start") {
            if (session) {
                servlet_response_400(response, "a sandbox session is already running, stop it first");
                return;
            }

            int level = sandbox_int_arg(params, "level", 0);
            if (level < 1 || level > LEVEL_HERO) {
                servlet_response_400(response, "level must be 1.." + DLString(LEVEL_HERO));
                return;
            }

            DLString raceName, profName;
            servlet_get_arg(params, "race", raceName);
            servlet_get_arg(params, "class", profName);
            Race *race = raceManager->findExisting(raceName);
            if (!race || !race->isValid() || !race->getPC() || !race->getPC()->isPC()) {
                servlet_response_400(response, "race must be a player race");
                return;
            }
            Profession *prof = professionManager->findExisting(profName);
            if (!prof || !prof->isValid() || !prof->isPlayed()) {
                servlet_response_400(response, "class must be a player class");
                return;
            }

            int sex = sandbox_int_arg(params, "sex", SEX_MALE);
            if (sex != SEX_MALE && sex != SEX_FEMALE) {
                servlet_response_400(response, "sex must be 1 (male) or 2 (female)");
                return;
            }

            Room *room = get_room_instance(SANDBOX_ROOM);
            if (!room) {
                servlet_response_404(response, "sandbox room not found");
                return;
            }

            const Json::Value &nb = params["args"]["newbie"];
            bool newbie = !(nb.isBool() && !nb.asBool());

            DLString out = sandbox_start(room, level, race->getName(), prof->getName(), sex, newbie);
            sandbox_reply(response, out, false);
            return;
        }

        if (!session) {
            servlet_response_400(response, "no sandbox session, start one first");
            return;
        }
        session->last = time(0);

        if (action == "cmd") {
            const Json::Value &cmds = params["args"]["commands"];
            if (!cmds.isArray() || cmds.empty()) {
                servlet_response_400(response, "commands must be a non-empty array of strings");
                return;
            }

            DLString out;
            for (const auto &c: cmds) {
                if (!c.isString())
                    continue;
                DLString cmd = utf2koi(c.asString());
                out += "> " + cmd + "\n";
                if (sandbox_ended())
                    break;
                int rc = sandbox_interpret(session->ch, cmd);
                if (rc == SANDBOX_CMD_REFUSED)
                    out += "[sandbox: refused]\n";
                else if (rc == SANDBOX_CMD_UNKNOWN)
                    out += "[sandbox: command not recognized]\n";
                out += session->capture->take();
                if (sandbox_ended())
                    break;
            }

            bool ended = sandbox_ended();
            if (ended)
                out += sandbox_stop();
            sandbox_reply(response, out, ended);
            return;
        }

        if (action == "read") {
            DLString out = session->capture->take();
            bool ended = sandbox_ended();
            if (ended)
                out += sandbox_stop();
            sandbox_reply(response, out, ended);
            return;
        }

        if (action == "stop") {
            DLString out = sandbox_stop();
            sandbox_reply(response, out, true);
            return;
        }

        servlet_response_400(response, "action must be start | cmd | read | stop");

    } catch (const ::Exception &e) {
        LogStream::sendError() << "api/sandbox: " << action << ": " << e.what() << endl;
        servlet_response_400(response, DLString("sandbox exception: ") + e.what());
    }
}

void SandboxReaper::run( )
{
    if (session && time(0) - session->last > SANDBOX_IDLE) {
        LogStream::sendNotice() << "api/sandbox: idle session stopped" << endl;
        try {
            sandbox_stop();
        } catch (const std::exception &e) {
            LogStream::sendError() << "api/sandbox: idle stop: " << e.what() << endl;
        }
    }

    DLScheduler::getThis()->putTaskInSecond(60, Pointer(this));
}

int SandboxReaper::getPriority( ) const
{
    return SCDP_AUTO;
}

void SandboxReaper::destruction( )
{
    try {
        sandbox_stop();
    } catch (const std::exception &e) {
        LogStream::sendError() << "api/sandbox: stop on unload: " << e.what() << endl;
    }
    SchedulerTaskRoundPlugin::destruction();
}

void SandboxReloadListener::initialization( )
{
    eventBus->subscribe( typeid( PluginReloadEvent ), Pointer( this ) );
}

void SandboxReloadListener::destruction( )
{
    eventBus->unsubscribe( typeid( PluginReloadEvent ), Pointer( this ) );
}

void SandboxReloadListener::handleEvent( const type_index &eventType, const Event &event ) const
{
    if (eventType != typeid( PluginReloadEvent ) || !session)
        return;

    LogStream::sendNotice() << "api/sandbox: session stopped before a plugin reload" << endl;
    try {
        sandbox_stop();
    } catch (const std::exception &e) {
        LogStream::sendError() << "api/sandbox: stop before reload: " << e.what() << endl;
    }
}
