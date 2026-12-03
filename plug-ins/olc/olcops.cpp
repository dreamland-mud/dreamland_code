#include <time.h>
#include <algorithm>
#include <ctype.h>
#include <unistd.h>
#include <stdio.h>
#include <list>
#include <map>
#include <set>
#include <sstream>
#include <vector>
#include <utility>
#include <functional>

#include "olcops.h"
#include "olcvalidate.h"
#include "olcservlet.h"
#include "olchome.h"
#include "directions.h"
#include "capturebufferhandler.h"
#include "redit.h"
#include "medit.h"
#include "oedit.h"
#include "aedit.h"
#include "qedit.h"
#include "hedit.h"
#include "areahelp.h"
#include "helpmanager.h"
#include "resetops.h"
#include "wearlocation.h"
#include "olc.h"
#include "xmlmultistring.h"
#include "xmlroom.h"
#include "xmlarea.h"
#include "xmlmobilefactory.h"
#include "xmlobjectfactory.h"
#include "xmldocument.h"
#include "exceptionxmlerror.h"
#include "areautils.h"
#include "areaquest.h"
#include "pcharacter.h"
#include "room.h"
#include "descriptor.h"
#include "behavior.h"
#include "globalbitvector.h"
#include "iconvmap.h"
#include "dlfileop.h"
#include "exceptiondbio.h"
#include "dreamland.h"
#include "wiznet.h"
#include "logstream.h"
#include "arg_utils.h"
#include "loadsave.h"
#include "pcharactermanager.h"
#include "pcmemoryinterface.h"
#include "accountmanager.h"
#include "npcharacter.h"
#include "object.h"
#include "save.h"
#include "fight_extract.h"
#include "move_utils.h"
#include "string_utils.h"
#include "merc.h"
#include "vnum.h"
#include "def.h"

extern void help_save_ids();

static IconvMap utf2koi("utf-8", "koi8-u");
static IconvMap koi2utf("koi8-u", "utf-8");

/*--------------------------------------------------------------------------
 * Text conversion
 *-------------------------------------------------------------------------*/

bool OlcOps::toKoi(const std::string &utf, DLString &koi, DLString &error)
{
    // Game text is ASCII punctuation only (KOI8 engine): map the usual
    // typographic characters instead of refusing them. KOI8-U holds the
    // no-break space, but OLC text uses a plain one.
    std::string mapped = IconvMap::typographyToAscii(utf);
    const std::string nbsp = "\xC2\xA0";
    std::string::size_type pos = 0;

    while ((pos = mapped.find(nbsp, pos)) != std::string::npos) {
        mapped.replace(pos, nbsp.size(), " ");
        pos += 1;
    }

    koi = utf2koi(mapped);

    std::string back = koi2utf(koi);
    if (back == mapped)
        return true;

    std::string::size_type bad = 0;
    while (bad < back.size() && bad < mapped.size() && back[bad] == mapped[bad])
        bad++;

    if (bad >= mapped.size()) {
        error = "Text does not convert to KOI8-U";
        return false;
    }

    // Step back to the lead byte of the character, count characters before it.
    while (bad > 0 && (mapped[bad] & 0xC0) == 0x80)
        bad--;

    int offset = 0;
    for (std::string::size_type i = 0; i < bad; i++)
        if ((mapped[i] & 0xC0) != 0x80)
            offset++;

    std::string::size_type end = bad + 1;
    while (end < mapped.size() && (mapped[end] & 0xC0) == 0x80)
        end++;

    // The character itself has no KOI8 form: name its code point and offset.
    unsigned int code;
    unsigned char lead = mapped[bad];
    int extra = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
    code = extra ? (lead & (0x3F >> extra)) : lead;
    for (std::string::size_type i = bad + 1; i < end; i++)
        code = (code << 6) | (mapped[i] & 0x3F);

    char hex[16];
    snprintf(hex, sizeof(hex), "U+%04X", code);

    error = DLString("Character ") + hex + " at offset " + DLString(offset)
            + " has no KOI8-U form";
    return false;
}

/*--------------------------------------------------------------------------
 * Journal
 *-------------------------------------------------------------------------*/

// In the directory of the immortal command log, wherever the config puts it.
static DLString journal_file_name()
{
    const DLString &immLog = dreamland->getImmLogFile();
    DLString::size_type slash = immLog.rfind('/');

    if (slash == DLString::npos)
        return "olc-journal.log";

    return immLog.substr(0, slash + 1) + "olc-journal.log";
}

void olc_journal(const DLString &actor, const DLString &profile, const DLString &source,
                 const DLString &kind, int vnum, const DLString &cmd, const DLString &args)
{
    char stamp[32];
    time_t now = dreamland->getCurrentTime();
    struct tm tmNow;

    gmtime_r(&now, &tmNow);
    strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", &tmNow);

    // KOI8 is one byte per character, so a byte cut never splits a letter.
    DLString fullArgs = args.size() > 500 ? DLString(args.substr(0, 500) + "...") : args;

    Json::Value line;
    line["time"] = stamp;
    line["actor"] = koi2utf(actor);
    line["profile"] = profile;
    line["source"] = source;
    line["kind"] = kind;
    line["vnum"] = vnum;
    line["cmd"] = cmd;
    line["args"] = koi2utf(fullArgs);

    try {
        Json::FastWriter writer;
        DLFileAppend(dreamland->getBasePath(), journal_file_name()).write(writer.write(line));
    } catch (const ExceptionDBIO &ex) {
        LogStream::sendError() << "OLC journal: " << ex.what() << endl;
    }

    DLString shortArgs = args.size() > 60 ? DLString(args.substr(0, 60) + "...") : args;
    wiznet(WIZ_SECURE, 0, 0, "OLC %s (%s %s): %s %d %s %s{x",
           actor.c_str(), profile.c_str(), source.c_str(),
           kind.c_str(), vnum, cmd.c_str(), shortArgs.c_str());
}

/*--------------------------------------------------------------------------
 * Policy
 *-------------------------------------------------------------------------*/

const char * OlcOps::policyName(OlcPolicy policy)
{
    switch (policy) {
    case OLC_POLICY_IMMORTAL: return "immortal";
    case OLC_POLICY_PLAYER:   return "player";
    default:                  return "agent";
    }
}

bool OlcOps::policyLookup(const DLString &name, OlcPolicy &policy)
{
    if (name == "immortal")
        policy = OLC_POLICY_IMMORTAL;
    else if (name == "agent")
        policy = OLC_POLICY_AGENT;
    else if (name == "player")
        policy = OLC_POLICY_PLAYER;
    else
        return false;

    return true;
}

/*--------------------------------------------------------------------------
 * Ops
 *-------------------------------------------------------------------------*/

/** A reset as the player profile's dry run tracks it. */
struct OlcPlannedReset {
    char command;
    int arg1, arg3;

    OlcPlannedReset(char c, int a1, int a3) : command(c), arg1(a1), arg3(a3) { }
};

/** What a plot held before a batch: rooms, object prototypes and object
 *  vnums taken until the next boot (deleted ones too). */
struct OlcPlotStart {
    int rooms, objs, objVnums;

    OlcPlotStart() : rooms(0), objs(0), objVnums(0) { }
};

struct OlcOpContext {
    PCharacter *ch;
    CaptureBufferHandler *capture;
    OlcPolicy policy;
    bool dryRun;
    bool verbose;
    int opIndex;
    // Vnums of this batch's creates by their 'ref' name, for "$name" in later ops.
    std::map<DLString, int> refs;
    // Dry run: the vnums this batch's creates would take, per kind.
    std::map<DLString, std::set<int> > planned;
    // Dry run: the file and vnum range of each area create.
    std::map<DLString, std::pair<int, int> > plannedAreas;
    // Every room the batch puts, collected up front: exits may lead to a
    // room put later in the same batch.
    std::set<int> batchRooms;
    // Rooms a real run's put applied, checked for dangling exits at the end.
    std::set<int> putRooms;
    // Quests whose steps this batch touched, checked for step pairing at the end.
    std::set<int> quests;
    // Prototypes a 'validate' op named; area vnums mean every prototype of the area.
    std::set<std::pair<DLString, int> > validate;
    // Mob and object shorts as they were before the batch's first subcommand
    // on the prototype, for the case proposal made once after every op, with
    // the gender the batch ended with. A put is the author's exact text and
    // is never snapshotted.
    std::map<std::pair<DLString, int>, XMLMultiString> casesBefore;
    // Player homes in a dry run: the plot of each room and object it would
    // create, the owner and suburb of each plot it would claim.
    std::map<int, int> plannedRoomPlot, plannedObjPlot;
    std::map<int, DLString> plannedPlotOwner;
    std::map<int, AreaIndexData *> plannedPlotArea;
    std::map<int, const PlotKind *> plannedPlotKind;
    // (room, direction) -> target (0 = deleted) and door flags of the exits
    // a player dry run linked, deleted or toggled.
    std::map<std::pair<int, int>, int> plannedExits;
    std::map<std::pair<int, int>, bitstring_t> plannedExitFlags;
    // Room -> its resets after a player dry run's adds and deletes.
    std::map<int, std::vector<OlcPlannedReset> > plannedResets;
    // (kind, vnum) -> extra description keywords a player dry run added.
    std::map<std::pair<DLString, int>, std::set<DLString> > plannedEds;
    // Object vnum -> item type of the objects a player dry run made.
    std::map<int, int> plannedObjType;
    // Plot -> what it held before the batch's first op, for every plot a
    // create names by number (plot_start): the caps stop growth only.
    std::map<int, OlcPlotStart> plotStart;
    Json::Value *warnings;
};

/** Remember a mob or object short before the batch's first subcommand on it. */
static void cases_snapshot(OlcOpContext &ctx, const DLString &kind, int vnum)
{
    std::pair<DLString, int> key(kind, vnum);

    if (ctx.dryRun || ctx.casesBefore.count(key))
        return;

    if (kind == "mob") {
        MOB_INDEX_DATA *pMob = get_mob_index(vnum);
        if (pMob)
            ctx.casesBefore[key] = pMob->short_descr;
    }
    else if (kind == "obj") {
        OBJ_INDEX_DATA *pObj = get_obj_index(vnum);
        if (pObj)
            ctx.casesBefore[key] = pObj->short_descr;
    }
}

/** The parsed op, every string already KOI8. */
struct OlcOpLine {
    DLString cmdName;       // subcommand as typed
    DLString requiredName;  // 'set' only: the resolved subcommand must be exactly this
    DLString arguments;
    DLString text;
    bool hasText;
    // '<dir> +flag -flag' (exit_flag_delta): the exit flags the line leaves,
    // and whether they are already so
    bool flagDelta;
    bool flagNoop;
    bitstring_t flagWant;

    OlcOpLine() : hasText(false), flagDelta(false), flagNoop(false), flagWant(0) { }
};

static void op_warning(OlcOpContext &ctx, const DLString &text)
{
    ctx.warnings->append("#" + DLString(ctx.opIndex) + ": " + text);
}

static void op_journal(OlcOpContext &ctx, const DLString &kind, int vnum,
                       const DLString &cmd, const DLString &args)
{
    olc_journal(ctx.ch->getName(), OlcOps::policyName(ctx.policy), "api", kind, vnum, cmd, args);
}

static std::string::size_type capture_mark(OlcOpContext &ctx)
{
    return ctx.capture ? ctx.capture->getString().size() : 0;
}

static DLString captured(OlcOpContext &ctx, std::string::size_type mark)
{
    if (!ctx.capture)
        return DLString::emptyString;

    DLString out = DLString(ctx.capture->getString().substr(mark)).colourStrip();
    out.stripWhiteSpace();
    return out;
}

/** Result of an editor function that talks to the actor: false is a failed op
 *  in the editor's own words. */
static bool direct_result(OlcOpContext &ctx, bool ok, std::string::size_type mark,
                          Json::Value &res, DLString &error)
{
    DLString out = captured(ctx, mark);

    res["changed"] = ok;
    if (ctx.verbose && !out.empty())
        res["output"] = out;

    if (!ok)
        error = out.empty() ? DLString("Refused") : out;

    return ok;
}

static bool is_planned(OlcOpContext &ctx, const DLString &kind, int vnum)
{
    return ctx.dryRun && ctx.planned[kind].count(vnum) > 0;
}

// A whole-node put or a delete under an open editor would be undone by the
// editor's 'done' (medit/oedit commit their copy) or crash it (a deleted
// help). Editors journal as the same kind and vnum the ops use.
static bool editor_refusal(const DLString &kind, int vnum, DLString &error)
{
    for (Descriptor *d = descriptor_list; d; d = d->next)
        for (auto &h: d->handle_input) {
            OLCState::Pointer state = h.getDynamicPointer<OLCState>();
            if (!state || state->getJournalKind() != kind || state->getJournalVnum() != vnum)
                continue;

            DLString name = d->character && d->character->getPC() ? d->character->getPC()->getName() : DLString("somebody");
            error = kind + " " + DLString(vnum) + " is open in " + name + "'s editor";
            return false;
        }

    return true;
}

// The editors' 'behaviors X' replaces the whole list and drops the props of
// every behavior it removes. Over the API it is additive: 'X' adds,
// '-X' (or -'x y', '-x y') removes, '= X Y' replaces the list as typed. Props of the behaviors
// that stay are untouched by editBehaviors, so nothing needs restoring.
static bool additive_behaviors(const GlobalBitvector &current, DLString &arguments, DLString &error)
{
    DLString args = arguments;
    args.stripWhiteSpace();

    if (args.empty() || arg_is_clear(args))
        return true;

    if (args.at(0) == '=') {
        arguments = args.substr(1);
        arguments.stripWhiteSpace();
        return true;
    }

    std::set<int> final = current.toSet();
    DLString word;

    for (;;) {
        args.stripLeftWhiteSpace();
        if (args.empty())
            break;

        // Both -'random weapon' and '-random weapon' remove: getOneArgument
        // honours a quote only as the first character of a word.
        bool remove = args.at(0) == '-';
        if (remove)
            args.erase(0, 1);

        word = args.getOneArgument();
        if (!remove && !word.empty() && word.at(0) == '-') {
            remove = true;
            word.erase(0, 1);
        }

        if (word.empty()) {
            error = "Behavior name missing after '-'";
            return false;
        }

        Behavior *bhv = behaviorManager->findExisting(word);
        if (!bhv)
            bhv = behaviorManager->findUnstrict(word);

        if (!bhv || !bhv->isValid()) {
            error = "Behavior '" + word + "' not found";
            return false;
        }

        if (remove)
            final.erase(bhv->getIndex());
        else
            final.insert(bhv->getIndex());
    }

    if (final.empty()) {
        arguments = "clear";
        return true;
    }

    arguments.clear();
    for (auto b: final)
        arguments += "'" + behaviorManager->find(b)->getName() + "' ";

    arguments.stripWhiteSpace();
    return true;
}

/** Run one subcommand line on a fresh editor state, the way the servlets do:
 *  base attach (no char-side state to restore), handle, commit, base detach.
 *  Room, mob and object states commit after every subcommand but 'show' (their
 *  handlers may edit without reporting it); area and quest states only after a
 *  change, since their commit has side effects of its own. */
template <typename State>
static bool run_on_state(::Pointer<State> state, OlcOpContext &ctx, OlcOpLine &line,
                         const GlobalBitvector &behaviors, Json::Value &res, DLString &error,
                         bool commitAlways = true,
                         std::function<DLString()> commitRefusal = nullptr)
{
    CommandBase::Pointer cmd = state->findCommand(ctx.ch, line.cmdName);
    if (!cmd) {
        error = "Unknown " + state->getJournalKind() + " subcommand: " + line.cmdName;
        return false;
    }

    const DLString &name = cmd->getName();

    if (!line.requiredName.empty() && name != line.requiredName) {
        error = "No '" + line.requiredName + "' field on " + state->getJournalKind();
        return false;
    }

    // The player whitelist (player_refusal) judged the name as typed:
    // a prefix or an alias resolving to another subcommand must not pass it.
    if (ctx.policy == OLC_POLICY_PLAYER && name != line.cmdName) {
        error = "The player profile takes subcommands by their full name: " + line.cmdName + " is " + name;
        return false;
    }

    // 'quest' attaches a quest editor that nobody would commit.
    if (name == "quest" && state->getJournalKind() == "area") {
        error = "Area quests are kind quest ops: create, set, step, delete";
        return false;
    }

    error = olc_servlet_refusal(name, line.arguments, line.hasText);
    if (!error.empty())
        return false;

    if (name == "behaviors" && !additive_behaviors(behaviors, line.arguments, error))
        return false;

    if (ctx.dryRun)
        return true;

    state->journalProfile = OlcOps::policyName(ctx.policy);
    state->journalSource = "api";

    olc_servlet_seed_buffer(ctx.ch, line.text);

    DLString cmdLine = name;
    if (!line.arguments.empty())
        cmdLine += " " + line.arguments;

    std::vector<char> buf(cmdLine.begin(), cmdLine.end());
    buf.push_back(0);

    std::string::size_type mark = capture_mark(ctx);

    DLString refusal;
    // The interpreter runs the room's, the objects' and the characters'
    // command triggers before the editor: one may have taken the line or
    // moved the actor off the fenced room. Nothing was edited then, and a
    // player batch must not read as built.
    bool lost = false;

    state->OLCState::attach(ctx.ch);
    try {
        state->handle(ctx.ch->desc, &buf[0]);
        // The next op points the actor at another room, the end deletes it.
        olc_servlet_unplace_char(ctx.ch);
        lost = ctx.policy == OLC_POLICY_PLAYER && !state->reached;
        if (!lost && name != "show" && (commitAlways || state->lastChanged)) {
            if (commitRefusal)
                refusal = commitRefusal();
            if (refusal.empty())
                state->commit();
        }
        // A 'gen' op queued a job from this state's copy: the state ends
        // here, as 'done' would end an editor, so tell the worker to land it
        // (it drops a mob or object job whose editor went without one).
        if (state->aiAsked)
            olc_ai_done(state.getPointer(), ctx.ch, state->getJournalKind(), state->getJournalVnum());
    } catch (...) {
        state->OLCState::detach(ctx.ch);
        throw;
    }
    state->OLCState::detach(ctx.ch);

    // The state is a copy: dropping it uncommitted changes nothing.
    if (!refusal.empty()) {
        error = refusal;
        return false;
    }

    if (lost) {
        error = name + " did not reach the editor: a command trigger took it or moved the actor";
        return false;
    }

    res["changed"] = res.isMember("changed") && res["changed"].asBool() ? true : state->lastChanged;

    DLString output;
    if (ctx.capture)
        output = DLString(ctx.capture->getString().substr(mark)).colourStrip();

    // Read-only and refused subcommands answer in the editor's own words, and
    // so does 'cases', whose answer is the forms it shows or writes.
    if (ctx.verbose || !state->lastChanged || name == "cases")
        res["output"] = output;

    // A 'set' the editor turned down is a failed op, not a no-op.
    if (!line.requiredName.empty() && !state->lastChanged) {
        error = line.requiredName + " not changed: " + output;
        return false;
    }

    return true;
}

/** "$name" of an earlier create's ref becomes its vnum. */
static void expand_refs(OlcOpContext &ctx, DLString &s)
{
    if (ctx.refs.empty() || s.find('$') == DLString::npos)
        return;

    DLString out;
    DLString::size_type i = 0;

    while (i < s.size()) {
        if (s[i] == '$') {
            DLString::size_type j = i + 1;
            while (j < s.size() && (isalnum((unsigned char)s[j]) || s[j] == '_'))
                j++;

            auto r = ctx.refs.find(s.substr(i + 1, j - i - 1));
            if (j > i + 1 && r != ctx.refs.end()) {
                out += DLString(r->second);
                i = j;
                continue;
            }
        }

        out += s[i];
        i++;
    }

    s = out;
}

static bool op_string(const Json::Value &op, const char *key, DLString &out, DLString &error)
{
    if (!op.isMember(key))
        return true;

    const Json::Value &v = op[key];

    if (v.isString()) {
        if (OlcOps::toKoi(v.asString(), out, error))
            return true;
        error = DLString(key) + ": " + error;
        return false;
    }

    if (v.isNumeric()) {
        out = v.asString();
        return true;
    }

    error = DLString(key) + " must be a string";
    return false;
}

static bool op_bool(const Json::Value &op, const char *key)
{
    return op.isMember(key) && op[key].isBool() && op[key].asBool();
}

/** A number, a numeric string or "$ref". minValue guards the index lookups:
 *  a negative vnum reaching them crashes the server. */
static bool op_number(OlcOpContext &ctx, const Json::Value &op, const char *key, int &out,
                      DLString &error, int minValue = 1)
{
    const Json::Value &v = op[key];

    if (v.isInt())
        out = v.asInt();
    else if (v.isString() && !v.asString().empty() && v.asString()[0] == '$') {
        DLString ref = v.asString().substr(1);
        auto r = ctx.refs.find(ref);
        if (r == ctx.refs.end()) {
            error = DLString(key) + ": no create with ref '" + ref + "' earlier in this batch";
            return false;
        }
        out = r->second;
    }
    else if (v.isString() && DLString(v.asString()).isNumber())
        out = DLString(v.asString()).toInt();
    else {
        error = DLString(key) + " is required and must be a number";
        return false;
    }

    if (out < minValue) {
        error = DLString(key) + " must be at least " + DLString(minValue);
        return false;
    }

    return true;
}

static bool op_number_or(OlcOpContext &ctx, const Json::Value &op, const char *key, int &out,
                         int dflt, DLString &error, int minValue = 1)
{
    if (!op.isMember(key)) {
        out = dflt;
        return true;
    }

    return op_number(ctx, op, key, out, error, minValue);
}

static const char *textFields[] = {
    "name", "short", "long", "desc", "sound", "smell",
    "message", "speedwalk", "preposition", "title", 0
};

static bool is_text_field(const DLString &field)
{
    for (int i = 0; textFields[i]; i++)
        if (field == textFields[i])
            return true;
    return false;
}

/** Turn a 'cmd' or 'set' op into a subcommand line. */
static bool op_line(OlcOpContext &ctx, const Json::Value &op, const DLString &action,
                    OlcOpLine &line, DLString &error)
{
    line.hasText = false;

    if (action == "cmd") {
        DLString cmd;
        if (!op_string(op, "cmd", cmd, error) || !op_string(op, "text", line.text, error))
            return false;

        expand_refs(ctx, cmd);

        // getOneArgument trims only the left side: a desc set inline keeps
        // its trailing newline, as in game.
        line.arguments = cmd;
        line.cmdName = line.arguments.getOneArgument();
        line.hasText = !line.text.empty();

        if (line.cmdName.empty()) {
            error = "cmd is required for action cmd";
            return false;
        }
        return true;
    }

    DLString field, value, lang;
    if (!op_string(op, "field", field, error) || !op_string(op, "value", value, error)
        || !op_string(op, "lang", lang, error))
        return false;

    if (field.empty()) {
        error = "field is required for action set";
        return false;
    }

    // 'rudesc' / 'uaname' name the language in the field itself.
    DLString base = field;
    if (field.size() > 2 && (field.substr(0, 2) == "ru" || field.substr(0, 2) == "ua")
        && is_text_field(field.substr(2)))
    {
        DLString fieldLang = field.substr(0, 2);
        if (!lang.empty() && lang != fieldLang) {
            error = "field " + field + " and lang " + lang + " disagree";
            return false;
        }
        lang = fieldLang;
        base = field.substr(2);
    }

    bool clear = op_bool(op, "clear");

    if (is_text_field(base)) {
        DLString prefix;
        if (lang.empty() || lang == "en")
            prefix = "";
        else if (lang == "ru" || lang == "ua")
            prefix = lang;
        else {
            error = "lang must be en, ru or ua";
            return false;
        }

        if (value.empty() && !clear) {
            error = "value is empty: send clear:true to empty the field";
            return false;
        }

        if (!value.empty() && clear) {
            error = "clear:true takes no value";
            return false;
        }

        // Through paste, so a value like 'copy' or 'web' is never read as an
        // editor keyword. An empty buffer pasted on purpose clears the field.
        line.cmdName = prefix + base;
        line.requiredName = line.cmdName;
        line.arguments = "paste";
        line.text = value;
        line.hasText = true;
        return true;
    }

    if (!lang.empty()) {
        error = field + " has no language variants";
        return false;
    }

    if (clear) {
        error = "clear:true is for text fields; other fields take their own value, e.g. 'clear' or 'none'";
        return false;
    }

    if (value.empty()) {
        error = "value is required for action set";
        return false;
    }

    expand_refs(ctx, value);

    line.cmdName = field;
    line.requiredName = field;
    line.arguments = value;
    return true;
}

/*--------------------------------------------------------------------------
 * Reads: the save serializers' XML tree as compact JSON
 *-------------------------------------------------------------------------*/

static bool is_element(const XMLNode::Pointer &n)
{
    return n->getType() == XMLNode::XML_NODE || n->getType() == XMLNode::XML_LEAF;
}

static bool has_elements(const XMLNode::Pointer &n)
{
    for (auto &k: n->getNodeList())
        if (is_element(k))
            return true;
    return false;
}

static DLString node_text(const XMLNode::Pointer &n)
{
    DLString text;

    for (auto &k: n->getNodeList())
        if (!is_element(k))
            text += k->getCData();

    return text;
}

/** Text-only element: a string. Otherwise an object of attributes and child
 *  elements; a repeated child becomes an array, and the per-language siblings
 *  of a multi-string (<name l="ru">) fold into one {en, ru, ua} object. */
static Json::Value xml_node_json(const XMLNode::Pointer &node)
{
    const XMLNode::AttributeListType &attrs = node->getAttributes();

    if (!has_elements(node) && attrs.empty())
        return Json::Value(node_text(node));

    Json::Value obj(Json::objectValue);

    for (auto &a: attrs)
        obj[a.first] = a.second;

    DLString text = node_text(node);
    if (!text.empty())
        obj["text"] = text;

    std::set<DLString> arrays;

    for (auto &k: node->getNodeList()) {
        if (!is_element(k))
            continue;

        const DLString &name = k->getName();

        if (k->getAttributes().size() == 1 && k->hasAttribute("l") && !has_elements(k)
            && (!obj.isMember(name) || (obj[name].isObject() && !arrays.count(name))))
        {
            obj[name][k->getAttribute("l")] = node_text(k);
            continue;
        }

        Json::Value v = xml_node_json(k);

        if (!obj.isMember(name)) {
            obj[name] = v;
            continue;
        }

        if (!arrays.count(name)) {
            Json::Value first = obj[name];
            obj[name] = Json::Value(Json::arrayValue);
            obj[name].append(first);
            arrays.insert(name);
        }

        obj[name].append(v);
    }

    return obj;
}

template <typename Serializer>
static XMLNode::Pointer to_node(const Serializer &x, const char *name)
{
    XMLNode::Pointer node(NEW);
    node->setName(name);
    x.toXML(node);
    return node;
}

/** A prototype as the area save serializer writes it. Any copy works: the
 *  index entry or an editor's copy of it. */
static XMLNode::Pointer room_node(RoomIndexData *pRoom)
{
    XMLRoom xr;
    xr.init(pRoom);
    return to_node(xr, "room");
}

static XMLNode::Pointer mob_node(const mob_index_data *pMob)
{
    XMLMobileFactory f;
    f.init(pMob);
    return to_node(f, "mobile");
}

static XMLNode::Pointer obj_node(const obj_index_data *pObj)
{
    XMLObjectFactory f;
    f.init(pObj);
    return to_node(f, "object");
}

/** The node as an XML document, in KOI8 like every other result string:
 *  XMLDocument::save writes UTF-8 and the response converts the whole JSON. */
static DLString node_xml(XMLNode::Pointer node)
{
    XMLDocument::Pointer root(NEW);
    ostringstream os;

    root->appendChild(node);
    root->save(os);
    return utf2koi(os.str());
}

static bool get_result(OlcOpContext &ctx, const Json::Value &op, XMLNode::Pointer node,
                       const Json::Value &extra, Json::Value &res, DLString &error,
                       const char *defaultFormat = "json")
{
    DLString format = defaultFormat;
    if (!op_string(op, "format", format, error))
        return false;

    if (format == "xml") {
        res["xml"] = node_xml(node);
        return true;
    }

    if (format != "json") {
        error = "format must be json or xml";
        return false;
    }

    Json::Value data = xml_node_json(node);
    if (!data.isObject())
        data = Json::Value(Json::objectValue);

    for (auto &key: extra.getMemberNames())
        data[key] = extra[key];

    if (op.isMember("fields")) {
        const Json::Value &fields = op["fields"];
        if (!fields.isArray()) {
            error = "fields must be an array of top-level field names";
            return false;
        }

        Json::Value picked(Json::objectValue);
        for (auto &f: fields) {
            if (!f.isString()) {
                error = "fields must be an array of top-level field names";
                return false;
            }
            if (data.isMember(f.asString()))
                picked[f.asString()] = data[f.asString()];
        }
        data = picked;
    }

    res["data"] = data;
    return true;
}

Json::Value olc_room_json(RoomIndexData *pRoom)
{
    return xml_node_json(room_node(pRoom));
}

Json::Value olc_mob_json(const mob_index_data *pMob)
{
    return xml_node_json(mob_node(pMob));
}

Json::Value olc_obj_json(const obj_index_data *pObj)
{
    return xml_node_json(obj_node(pObj));
}

/*--------------------------------------------------------------------------
 * Whole-node writes
 *-------------------------------------------------------------------------*/

/** The root element of an XML text in UTF-8. doc owns the tree: nodes point
 *  back at their parent, so it lives as long as the caller uses the node. */
static XMLNode::Pointer parse_xml_text(const std::string &utf8, XMLDocument::Pointer &doc, DLString &error)
{
    std::istringstream is(utf8);
    doc = XMLDocument::Pointer(NEW);

    try {
        doc->load(is);
    } catch (const ExceptionXMLError &e) {
        error = DLString("xml: ") + e.what();
        return XMLNode::Pointer();
    }

    for (auto &n: doc->getNodeList())
        if (is_element(n))
            return n;

    error = "xml has no root element";
    return XMLNode::Pointer();
}

/** The root element of op's xml, parsed as parse_xml_text does. */
static XMLNode::Pointer parse_xml(const Json::Value &op, XMLDocument::Pointer &doc, DLString &error)
{
    if (!op["xml"].isString()) {
        error = "xml is required for action put";
        return XMLNode::Pointer();
    }

    // toKoi checks every character has a KOI8 form; the parser itself reads
    // UTF-8 (the default prolog encoding) and decodes to KOI8.
    DLString koi;
    if (!OlcOps::toKoi(op["xml"].asString(), koi, error)) {
        error = "xml: " + error;
        return XMLNode::Pointer();
    }

    return parse_xml_text(koi2utf(koi), doc, error);
}

static int ndx_type(const DLString &kind)
{
    if (kind == "mob")
        return OLC_NDX_MOB;
    if (kind == "obj")
        return OLC_NDX_OBJ;
    return OLC_NDX_ROOM;
}

static bool index_exists(const DLString &kind, int vnum)
{
    if (kind == "mob")
        return get_mob_index(vnum) != 0;
    if (kind == "obj")
        return get_obj_index(vnum) != 0;
    if (kind == "room")
        return get_room_index(vnum) != 0;
    return false;
}

/** The checks of 'create <vnum>|next' in the editor's own words. */
static int create_vnum(OlcOpContext &ctx, const DLString &kind, AreaIndexData *nextArea,
                       const DLString &arg, DLString &error)
{
    if (ctx.dryRun && arg.isNumber())
        for (auto &p: ctx.plannedAreas)
            if (arg.toInt() >= p.second.first && arg.toInt() <= p.second.second) {
                error = "vnum " + arg + " is in area " + p.first + ", made by this batch: a dry run can't "
                        "place prototypes in it, create the area in a batch of its own first";
                return -1;
            }

    std::string::size_type mark = capture_mark(ctx);
    int vnum = olc_create_vnum(ctx.ch, nextArea, arg.c_str(), ndx_type(kind),
                               ctx.dryRun ? &ctx.planned[kind] : 0);

    if (vnum < 0) {
        error = captured(ctx, mark);
        if (error.empty())
            error = "Refused";
    }

    return vnum;
}

static bool room_target_known(OlcOpContext &ctx, int target)
{
    // -1 is what the serializer writes for an exit with no room behind it
    // (xmlmisc.cpp); boot loads it as a dead-end exit, so put must too.
    if (target == -1)
        return true;

    return target > 0
           && (get_room_index(target) || is_planned(ctx, "room", target) || ctx.batchRooms.count(target));
}

/** Why a reset can't load: its mob or object prototype, or the container a
 *  'P' reset puts into, does not exist. Empty when it can. */
static DLString reset_proto_refusal(const reset_data &r)
{
    bool mob = r.command == 'M';
    bool obj = r.command == 'O' || r.command == 'P' || r.command == 'G' || r.command == 'E';

    if ((mob || obj) && (r.arg1 <= 0 || !index_exists(mob ? "mob" : "obj", r.arg1)))
        return DLString("A reset loads ") + (mob ? "mob " : "obj ") + DLString(r.arg1) + ", which doesn't exist";

    if (r.command == 'P' && (r.arg3 <= 0 || !get_obj_index(r.arg3)))
        return "A reset puts an item into obj " + DLString(r.arg3) + ", which doesn't exist";

    return DLString::emptyString;
}

/** A room from XML may only point at rooms, mobs and objects that exist or
 *  that this batch puts. */
static bool room_xml_refusal(OlcOpContext &ctx, XMLRoom &xr, int vnum, DLString &error)
{
    for (auto &e: xr.exits) {
        int target = e.second.target.getValue();
        if (target != vnum && !room_target_known(ctx, target)) {
            error = "Exit " + e.first + " leads to room " + DLString(target) + ", which doesn't exist";
            return false;
        }

        // An archived home comes back through this door.
        int held = home_reserved_door(vnum, olc_direction_index(e.first));
        if (held > 0) {
            error = "reserved by archived home " + DLString(held) + ": exit " + e.first + " of room "
                    + DLString(vnum) + " is its street door";
            return false;
        }
    }

    for (auto &e: xr.extraExits) {
        int target = e.second.target.getValue();
        if (target != vnum && !room_target_known(ctx, target)) {
            error = "Extra exit " + e.first + " leads to room " + DLString(target) + ", which doesn't exist";
            return false;
        }
    }

    for (auto &r: xr.resets) {
        error = reset_proto_refusal(r);
        if (!error.empty())
            return false;
    }

    return true;
}

static bool op_put(OlcOpContext &ctx, const DLString &kind, int vnum, const Json::Value &op,
                   Json::Value &res, DLString &error)
{
    XMLDocument::Pointer doc;
    XMLNode::Pointer node = parse_xml(op, doc, error);
    if (!node)
        return false;

    // The op's vnum wins over whatever the XML says.
    node->insertAttribute("vnum", DLString(vnum));

    bool exists = index_exists(kind, vnum);

    // A new vnum gets its rights check from create_vnum below.
    if (exists && !OLCState::can_edit(ctx.ch, vnum)) {
        error = "You can't build at vnum " + DLString(vnum);
        return false;
    }

    if (!exists && !is_planned(ctx, kind, vnum)) {
        if (create_vnum(ctx, kind, 0, DLString(vnum), error) < 0)
            return false;

        // The rest of a dry run sees the prototype this put would create.
        if (ctx.dryRun)
            ctx.planned[kind].insert(vnum);
    }

    if (kind == "mob") {
        OLCStateMobile::Pointer state(NEW, vnum);
        state->mob.fromXML(node);
        if (ctx.dryRun)
            return true;
        state->commit();
    }
    else if (kind == "obj") {
        OLCStateObject::Pointer state(NEW, vnum);
        state->obj.fromXML(node);
        if (ctx.dryRun)
            return true;
        // A runtime counter, not in the XML: commit would zero it.
        if (exists)
            state->obj.reset_num = get_obj_index(vnum)->reset_num;
        state->commit();
    }
    else {
        XMLRoom xr;
        xr.fromXML(node);

        if (!room_xml_refusal(ctx, xr, vnum, error))
            return false;

        if (ctx.dryRun)
            return true;

        ctx.putRooms.insert(vnum);

        if (exists) {
            // In place: characters, objects, other rooms' exits and saved
            // rooms all hold this prototype and its instance.
            OLCStateRoom::replaceRoom(get_room_index(vnum), xr.compat(vnum));
        } else {
            RoomIndexData *pRoom = xr.compat(vnum);
            OLCStateRoom::registerRoom(pRoom);
            // Boot resolves every exit after the whole world loads; this room
            // joins a world that is already there. Rooms later in the batch
            // are resolved again when it ends.
            OLCStateRoom::resolveInstance(pRoom);
        }
    }

    OLCState::get_vnum_area(vnum)->changed = true;
    op_journal(ctx, kind, vnum, "put", exists ? "replace" : "new");
    res["changed"] = true;
    return true;
}

/*--------------------------------------------------------------------------
 * Prototype kinds: room, mob, obj
 *-------------------------------------------------------------------------*/

/** 'area': an area vnum, for 'next' and for a quest. 0 when absent. */
static bool op_area(OlcOpContext &ctx, const Json::Value &op, AreaIndexData *&pArea, DLString &error)
{
    pArea = 0;

    if (!op.isMember("area"))
        return true;

    int avnum;
    if (!op_number(ctx, op, "area", avnum, error, 0))
        return false;

    if (is_planned(ctx, "area", avnum)) {
        error = "area " + DLString(avnum) + " is made by this batch: a dry run can't place anything in it, "
                "create the area in a batch of its own first";
        return false;
    }

    pArea = AreaUtils::getByVnum(avnum);
    if (!pArea) {
        error = "Area vnum " + DLString(avnum) + " not found";
        return false;
    }

    if (!OLCState::can_edit(ctx.ch, pArea)) {
        error = "You can't build in area " + DLString(avnum);
        return false;
    }

    return true;
}

/** 'vnum' of a create: a number or "next" with 'area'. Fills arg for olc_create_vnum. */
static bool op_create_arg(OlcOpContext &ctx, const Json::Value &op, DLString &arg,
                          AreaIndexData *&pArea, DLString &error)
{
    if (!op_area(ctx, op, pArea, error))
        return false;

    if (op["vnum"].isString() && op["vnum"].asString() == "next") {
        if (!pArea) {
            error = "vnum next needs an area (the area's vnum)";
            return false;
        }
        arg = "next";
        return true;
    }

    int vnum;
    if (!op_number(ctx, op, "vnum", vnum, error))
        return false;

    if (pArea && (vnum < pArea->min_vnum || vnum > pArea->max_vnum)) {
        error = "vnum " + DLString(vnum) + " is outside area " + DLString(pArea->vnum)
                + " (" + DLString(pArea->min_vnum) + "-" + DLString(pArea->max_vnum) + ")";
        return false;
    }

    arg = DLString(vnum);
    return true;
}

/*--------------------------------------------------------------------------
 * Player homes: plots (olchome.h) as this batch sees them, the dry run's
 * creates, links, deletes and resets laid over the prototypes
 *-------------------------------------------------------------------------*/

static int count_resets_of(const DLString &kind, int vnum);
static int obj_reset_count(OlcOpContext &ctx, int obj);

static int room_plot(OlcOpContext &ctx, int vnum)
{
    auto p = ctx.plannedRoomPlot.find(vnum);
    if (p != ctx.plannedRoomPlot.end())
        return p->second;

    RoomIndexData *pRoom = vnum > 0 ? get_room_index(vnum) : 0;
    return pRoom ? plot_edit(pRoom->props) : 0;
}

static int obj_plot(OlcOpContext &ctx, int vnum)
{
    auto p = ctx.plannedObjPlot.find(vnum);
    if (p != ctx.plannedObjPlot.end())
        return p->second;

    OBJ_INDEX_DATA *pObj = vnum > 0 ? get_obj_index(vnum) : 0;
    if (!pObj || IS_SET(pObj->extra_flags, ITEM_DELETED))
        return 0;

    return plot_edit(pObj->props);
}

/** The owner of a plot the player profile may change, of any kind; empty
 *  when the vnum is no such plot. */
static DLString plot_owner(OlcOpContext &ctx, int plot)
{
    auto p = ctx.plannedPlotOwner.find(plot);
    if (p != ctx.plannedPlotOwner.end())
        return p->second;

    RoomIndexData *pRoom = plot > 0 ? get_room_index(plot) : 0;
    if (!pRoom || plot_edit(pRoom->props) != plot)
        return DLString::emptyString;

    return plot_owner_field(pRoom->props);
}

/** The kind of a plot as this batch sees it, 0 for no plot. */
static const PlotKind *plot_kind_at(OlcOpContext &ctx, int plot)
{
    auto p = ctx.plannedPlotKind.find(plot);
    if (p != ctx.plannedPlotKind.end())
        return p->second;

    RoomIndexData *pRoom = plot > 0 ? get_room_index(plot) : 0;
    return pRoom && plot_stamp(pRoom->props) == plot ? plot_kind_of(pRoom->props) : 0;
}

/** The state what the batch adds to a plot is stamped with: a home's
 *  owned, a public build's the state its first room has (draft for one the
 *  batch claims). */
static DLString plot_state_at(OlcOpContext &ctx, int plot, const PlotKind &kind)
{
    if (&kind == &plotKindHome)
        return "owned";

    if (ctx.plannedPlotKind.count(plot))
        return "draft";

    RoomIndexData *pRoom = plot > 0 ? get_room_index(plot) : 0;
    return pRoom ? plot_state(pRoom->props) : DLString("draft");
}

/** A legacy home, built by hand before phase 5: its room count is frozen. A
 *  plot the batch claims is never one. */
static bool plot_legacy(OlcOpContext &ctx, int plot)
{
    if (ctx.plannedPlotOwner.count(plot))
        return false;

    RoomIndexData *pRoom = plot > 0 ? get_room_index(plot) : 0;
    return pRoom && home_edit_plot(pRoom->props) == plot && home_any_plot(pRoom->props) != plot;
}

static AreaIndexData *plot_area(OlcOpContext &ctx, int plot)
{
    auto p = ctx.plannedPlotArea.find(plot);
    if (p != ctx.plannedPlotArea.end())
        return p->second;

    RoomIndexData *pRoom = plot > 0 ? get_room_index(plot) : 0;
    return pRoom ? pRoom->areaIndex : 0;
}

/** The blueprint the plot's first room carries, for what is added later. */
static DLString plot_blueprint(int plot)
{
    RoomIndexData *pRoom = plot > 0 ? get_room_index(plot) : 0;
    const PlotKind *kind = pRoom ? plot_kind_of(pRoom->props) : 0;
    const Json::Value *m = kind ? plot_props(pRoom->props, *kind) : 0;

    if (m && (*m)["blueprint"].isString() && !(*m)["blueprint"].asString().empty())
        return (*m)["blueprint"].asString();

    return "p5";
}

/** The player profile's fence: the actor owns this plot, as one of the
 *  names of a legacy home's owner field. */
static bool actor_owns(OlcOpContext &ctx, int plot)
{
    return plot > 0 && home_owner_is(plot_owner(ctx, plot), ctx.ch->getName());
}

/** Rooms or objects of a plot of any kind, a legacy home's too, the dry
 *  run's creates and deletes counted. */
static int plot_count(OlcOpContext &ctx, const DLString &kind, int plot)
{
    std::set<int> found;

    if (kind == "room")
        plot_rooms(plot, found);
    else
        plot_objs(plot, found);

    const std::map<int, int> &planned = kind == "room" ? ctx.plannedRoomPlot : ctx.plannedObjPlot;
    for (auto &p: planned)
        if (p.second == plot)
            found.insert(p.first);
        else
            found.erase(p.first);

    return (int)found.size();
}

/** Object vnums a plot holds until the next boot: live, deleted (a deleted
 *  prototype keeps its vnum until the area reloads) and planned. */
static int plot_obj_vnums(OlcOpContext &ctx, int plot)
{
    std::set<int> found;
    plot_objs(plot, found, true);

    for (auto &p: ctx.plannedObjPlot)
        if (p.second == plot)
            found.insert(p.first);

    return (int)found.size();
}

/** Write down what a plot holds before the batch's first op runs. */
static void plot_start(OlcOpContext &ctx, int plot)
{
    if (plot <= 0 || ctx.plotStart.count(plot))
        return;

    OlcPlotStart &s = ctx.plotStart[plot];
    s.rooms = plot_count(ctx, "room", plot);
    s.objs = plot_count(ctx, "obj", plot);
    s.objVnums = plot_obj_vnums(ctx, plot);
}

/** A cap that stops growth only: the ceiling, or what the plot held before
 *  the batch when that is more (a legacy home can be bigger than a built
 *  one may grow). A plot the batch claims starts empty. */
static int plot_cap(OlcOpContext &ctx, int plot, int ceiling, int OlcPlotStart::*held)
{
    auto s = ctx.plotStart.find(plot);
    return s != ctx.plotStart.end() ? std::max(ceiling, s->second.*held) : ceiling;
}

/** The item type of an object as this batch sees it, -1 for none. */
static int obj_type(OlcOpContext &ctx, int vnum)
{
    auto p = ctx.plannedObjType.find(vnum);
    if (p != ctx.plannedObjType.end())
        return p->second;

    OBJ_INDEX_DATA *pObj = vnum > 0 ? get_obj_index(vnum) : 0;
    return pObj ? pObj->item_type : -1;
}

/** A blueprint id: a job id or a short word, safe to print to anybody. */
static bool blueprint_ok(const DLString &b)
{
    if (b.empty() || b.size() > 40 || b == "legacy")
        return false;

    for (auto c: b)
        if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9')
            && c != '_' && c != '-')
            return false;

    return true;
}

// What a home may be furnished with: no weapons, armor, portals, potions.
static const int homeTemplateTypes[] = {
    ITEM_FURNITURE, ITEM_CONTAINER, ITEM_FOUNTAIN, ITEM_LIGHT, ITEM_TREASURE, ITEM_TRASH, ITEM_KEY, -1
};

/** True when a catalog template serves this kind of plot: the words of its
 *  props.catalog.use (space separated: home, commons) name the kind. No tag
 *  serves a home only. */
static bool template_serves(OBJ_INDEX_DATA *pObj, const PlotKind &kind)
{
    const Json::Value &props = pObj->props;

    if (!props.isObject() || !props["catalog"].isObject() || !props["catalog"]["use"].isString())
        return &kind == &plotKindHome;

    for (auto &w: DLString(props["catalog"]["use"].asString()).split(" "))
        if (w == kind.name)
            return true;

    return false;
}

/** Why an object may not serve as a template for this kind of plot, or an
 *  empty string. A public build takes no container and no key: no storage
 *  for everybody, nothing to lock. */
static DLString template_refusal(OBJ_INDEX_DATA *pObj, int vnum, const PlotKind &kind)
{
    if (!pObj || IS_SET(pObj->extra_flags, ITEM_DELETED))
        return "obj " + DLString(vnum) + " not found";

    if (!home_is_catalog(pObj))
        return "obj " + DLString(vnum) + " is not a build catalog template";

    // Grants are affects too.
    if (!pObj->affected.empty() || pObj->level != 0 || pObj->cost != 0)
        return "catalog template " + DLString(vnum) + " carries affects, a level or a cost: fix the template";

    if (!template_serves(pObj, kind)
        || (&kind != &plotKindHome && (pObj->item_type == ITEM_CONTAINER || pObj->item_type == ITEM_KEY)))
        return "catalog template " + DLString(vnum) + " is not for a " + kind.name + " plot";

    for (int i = 0; homeTemplateTypes[i] >= 0; i++)
        if (pObj->item_type == homeTemplateTypes[i])
            return DLString::emptyString;

    return "catalog template " + DLString(vnum)
           + " is not furniture, a container, fountain, light, treasure, trash or key: fix the template";
}

/** A new object, copied from a template and stamped for a plot of this
 *  kind when given. */
static void obj_create(int vnum, OBJ_INDEX_DATA *pFrom, int plot, const PlotKind &kind, const DLString &owner,
                       const DLString &blueprint, const DLString &stampState)
{
    OLCStateObject::Pointer state(NEW, vnum);

    if (pFrom) {
        state->copyParameters(pFrom);
        state->copyDescriptions(pFrom);
    }

    if (plot > 0)
        plot_stamp_write(state->obj.props, kind, owner, plot, blueprint, stampState);

    state->commit();
}

/** Where an exit leads as this batch sees it: a vnum, 0 for no exit, -1 for
 *  an exit that leads nowhere. */
static int exit_target(OlcOpContext &ctx, int vnum, int door)
{
    auto p = ctx.plannedExits.find(std::make_pair(vnum, door));
    if (p != ctx.plannedExits.end())
        return p->second;

    RoomIndexData *pRoom = vnum > 0 ? get_room_index(vnum) : 0;
    EXIT_DATA *pexit = pRoom ? pRoom->exit[door] : 0;
    if (!pexit)
        return 0;

    return pexit->u1.vnum > 0 ? pexit->u1.vnum : -1;
}

static bitstring_t exit_flags_of(OlcOpContext &ctx, int vnum, int door)
{
    auto p = ctx.plannedExitFlags.find(std::make_pair(vnum, door));
    if (p != ctx.plannedExitFlags.end())
        return p->second;

    RoomIndexData *pRoom = vnum > 0 ? get_room_index(vnum) : 0;
    EXIT_DATA *pexit = pRoom ? pRoom->exit[door] : 0;
    return pexit ? pexit->exit_info_default : 0;
}

/** A dry run's exit: a new link (no flags yet) or, with target 0, a delete. */
static void plan_exit(OlcOpContext &ctx, int vnum, int door, int target)
{
    ctx.plannedExits[std::make_pair(vnum, door)] = target;
    ctx.plannedExitFlags[std::make_pair(vnum, door)] = 0;
}

/** '<dir> +flag -flag': sets and clears exit flags where the exit editor only
 *  toggles, so a batch run twice leaves them as the first run did. The line
 *  becomes a toggle of the bits that differ; when none differ (flagNoop) it
 *  names the asked flags, for the player fence, and never reaches the editor.
 *  A line whose first word has no sign is the editor's as typed. */
static bool exit_flag_delta(OlcOpContext &ctx, int vnum, OlcOpLine &line, DLString &error)
{
    int door = olc_direction_index(line.cmdName);
    if (door < 0)
        return true;

    DLString args = line.arguments;
    args.stripWhiteSpace();
    if (args.empty() || (args.at(0) != '+' && args.at(0) != '-'))
        return true;

    bitstring_t add = 0, remove = 0;
    DLString word;

    while (!(word = args.getOneArgument()).empty()) {
        char sign = word.at(0);
        if (sign != '+' && sign != '-') {
            error = line.cmdName + " " + word + ": give every exit flag a + or a -, or none (bare flags toggle)";
            return false;
        }

        bitstring_t bit = exit_flags.bitstring(word.substr(1));
        if (bit == NO_FLAG) {
            error = line.cmdName + " " + word + ": no such exit flag (? exit_flags)";
            return false;
        }

        if (sign == '+')
            add |= bit;
        else
            remove |= bit;
    }

    if (add & remove) {
        error = line.cmdName + ": both + and - on " + exit_flags.names(add & remove);
        return false;
    }

    if (exit_target(ctx, vnum, door) == 0) {
        error = "room " + DLString(vnum) + " has no exit " + line.cmdName;
        return false;
    }

    bitstring_t cur = exit_flags_of(ctx, vnum, door);
    line.flagDelta = true;
    line.flagWant = (cur | add) & ~remove;
    line.flagNoop = line.flagWant == cur;
    line.arguments = exit_flags.names(line.flagNoop ? (add | remove) : (cur ^ line.flagWant));
    return true;
}

/** After the refusals: a dry run remembers the flags for later ops, and a
 *  flag line with nothing to change answers here instead of in the editor. */
static bool exit_flag_delta_done(OlcOpContext &ctx, int vnum, const OlcOpLine &line, Json::Value &res)
{
    if (!line.flagDelta)
        return false;

    if (ctx.dryRun)
        ctx.plannedExitFlags[std::make_pair(vnum, olc_direction_index(line.cmdName))] = line.flagWant;

    if (!line.flagNoop)
        return false;

    DLString now = exit_flags.names(line.flagWant);
    res["changed"] = res.isMember("changed") && res["changed"].asBool();
    res["output"] = line.cmdName + " unchanged: exit flags already " + (now.empty() ? DLString("none") : now);
    return true;
}

/** A room of a plot that a room outside it leads into: the street door, or
 *  a legacy home's second door. Exits the player profile never changes. */
static bool plot_entrance(OlcOpContext &ctx, RoomIndexData *pRoom, int plot)
{
    std::set<int> outside;

    for (int d = 0; d < DIR_SOMEWHERE; d++) {
        EXIT_DATA *pexit = pRoom->exit[d];
        if (pexit && pexit->u1.vnum > 0 && room_plot(ctx, pexit->u1.vnum) != plot)
            outside.insert(pexit->u1.vnum);
    }

    for (auto &eexit: pRoom->extra_exits)
        if (eexit->u1.vnum > 0 && room_plot(ctx, eexit->u1.vnum) != plot)
            outside.insert(eexit->u1.vnum);

    for (int vnum: outside) {
        RoomIndexData *pOut = get_room_index(vnum);
        if (!pOut)
            continue;

        for (int d = 0; d < DIR_SOMEWHERE; d++)
            if (pOut->exit[d] && pOut->exit[d]->u1.vnum == pRoom->vnum)
                return true;

        for (auto &eexit: pOut->extra_exits)
            if (eexit->u1.vnum == pRoom->vnum)
                return true;
    }

    return false;
}

/** The rooms of a plot reachable from its first room and its other
 *  entrances. With skipRoom, the exit skipDoor of it and its way back, when
 *  that leads back, are left out: the exit editor's delete takes both. A
 *  named exit (a legacy home's) is a way too: the player profile never
 *  changes one. */
static void plot_reach(OlcOpContext &ctx, int plot, int skipRoom, int skipDoor, std::set<int> &seen)
{
    int back = skipRoom > 0 ? exit_target(ctx, skipRoom, skipDoor) : 0;
    int rev = skipRoom > 0 ? dirs[skipDoor].rev : -1;
    std::list<int> queue;
    std::set<int> rooms;

    seen.insert(plot);
    queue.push_back(plot);

    plot_rooms(plot, rooms);
    for (int vnum: rooms) {
        RoomIndexData *pRoom = get_room_index(vnum);
        if (pRoom && room_plot(ctx, vnum) == plot && plot_entrance(ctx, pRoom, plot)
            && seen.insert(vnum).second)
            queue.push_back(vnum);
    }

    while (!queue.empty()) {
        int vnum = queue.front();
        queue.pop_front();

        for (int d = 0; d < DIR_SOMEWHERE; d++) {
            int target = exit_target(ctx, vnum, d);

            if (vnum == skipRoom && d == skipDoor)
                continue;
            if (back > 0 && vnum == back && d == rev && target == skipRoom)
                continue;
            if (target <= 0 || room_plot(ctx, target) != plot || !seen.insert(target).second)
                continue;

            queue.push_back(target);
        }

        RoomIndexData *pRoom = get_room_index(vnum);
        if (pRoom)
            for (auto &eexit: pRoom->extra_exits) {
                int target = eexit->u1.vnum;
                if (target > 0 && room_plot(ctx, target) == plot && seen.insert(target).second)
                    queue.push_back(target);
            }
    }
}

/** Both sides of a street door get these: the key, the default door names,
 *  locked, pick-proof and pass-proof. */
static void home_door(RoomIndexData *pFrom, int door, RoomIndexData *pTo, int key)
{
    OLCStateRoom::create_exit(pFrom, door, pTo);

    bitstring_t flags = EX_ISDOOR | EX_CLOSED | EX_LOCKED | EX_PICKPROOF | EX_NOPASS;
    EXIT_DATA *sides[] = { pFrom->exit[door], pFrom->room->exit[door] };

    for (EXIT_DATA *e: sides) {
        e->exit_info_default = flags;
        e->exit_info = flags;
        e->key = key;
        e->keyword[EN] = direction_doorname(0, EN);
        e->keyword[RU] = direction_doorname(0, RU);
        e->keyword[UA] = direction_doorname(0, UA);
        e->short_descr[EN] = direction_door_pad(EN);
        e->short_descr[RU] = direction_door_pad(RU);
        e->short_descr[UA] = direction_door_pad(UA);
    }
}

/** 'create': a number or next in an area; or next in a plot's suburb with
 *  'plot', the new room or object stamped for it; an object may copy a
 *  template with 'from'. The player profile creates in its own plot only,
 *  objects from build catalog templates other than keys only. */
static bool op_create(OlcOpContext &ctx, const DLString &kind, const Json::Value &op,
                      Json::Value &res, int &vnum, DLString &error)
{
    DLString arg, ref, blueprint, owner, stampState;
    AreaIndexData *pArea = 0;
    OBJ_INDEX_DATA *pFrom = 0;
    const PlotKind *plotKind = 0;
    int plot, from;
    bool player = ctx.policy == OLC_POLICY_PLAYER;

    if (!op_string(op, "ref", ref, error) || !op_string(op, "blueprint", blueprint, error)
        || !op_number_or(ctx, op, "plot", plot, 0, error)
        || !op_number_or(ctx, op, "from", from, 0, error))
        return false;

    if (player && (kind == "mob" || plot == 0)) {
        error = "The player profile creates rooms and objects of its own plot: name the plot";
        return false;
    }

    // A player's work carries the plot's blueprint, never a word of its own.
    if (player)
        blueprint.clear();
    else if (!blueprint.empty() && !blueprint_ok(blueprint)) {
        error = "blueprint is 1-40 letters, digits, _ or -, and not legacy";
        return false;
    }

    if (from > 0) {
        if (kind != "obj") {
            error = "from is for objects";
            return false;
        }

        pFrom = get_obj_index(from);
        if (!pFrom) {
            error = "obj " + DLString(from) + " not found";
            return false;
        }

        // A plot's kind decides which templates serve it; a create outside
        // any plot is the immortal's and agent's, held to a home's set.
        const PlotKind *fromKind = plot > 0 ? plot_kind_at(ctx, plot) : 0;
        if (player && !(error = template_refusal(pFrom, from, fromKind ? *fromKind : plotKindHome)).empty())
            return false;

        if (player && pFrom->item_type == ITEM_KEY) {
            error = "The key comes with the home: catalog keys are not for players";
            return false;
        }
    }
    else if (player && kind == "obj") {
        error = "The player profile makes objects from build catalog templates: name from";
        return false;
    }

    if (plot > 0) {
        if (kind == "mob") {
            error = "A plot holds rooms and objects";
            return false;
        }

        owner = plot_owner(ctx, plot);
        plotKind = plot_kind_at(ctx, plot);
        if (owner.empty() || !plotKind) {
            error = "plot " + DLString(plot) + " is not a home or a public build open to change";
            return false;
        }

        if (player && !actor_owns(ctx, plot)) {
            error = "plot " + DLString(plot) + " is not yours";
            return false;
        }

        if (op.isMember("area") || !op["vnum"].isString() || op["vnum"].asString() != "next") {
            error = "A plot's create takes vnum next and no area: the plot's suburb is the area";
            return false;
        }

        if (player && kind == "room" && plot_legacy(ctx, plot)) {
            error = "plot " + DLString(plot) + " is a home the gods built: it keeps the rooms it has";
            return false;
        }

        int cap = kind == "room" ? plot_cap(ctx, plot, plotKind->rooms, &OlcPlotStart::rooms)
                                 : plot_cap(ctx, plot, plotKind->objs, &OlcPlotStart::objs);
        if (plot_count(ctx, kind, plot) >= cap) {
            error = "plot " + DLString(plot) + " already has " + DLString(cap)
                    + (kind == "room" ? " rooms" : " objects");
            return false;
        }

        int vnumCap = plot_cap(ctx, plot, plotKind->objVnums, &OlcPlotStart::objVnums);
        if (kind == "obj" && plot_obj_vnums(ctx, plot) >= vnumCap) {
            error = "plot " + DLString(plot) + " has used " + DLString(vnumCap)
                    + " object vnums since the last reboot, deleted objects included: they free up at the next reboot";
            return false;
        }

        pArea = plot_area(ctx, plot);
        if (!pArea) {
            error = "plot " + DLString(plot) + " has no area";
            return false;
        }

        arg = "next";
        if (blueprint.empty())
            blueprint = plot_blueprint(plot);
        stampState = plot_state_at(ctx, plot, *plotKind);
    }
    else if (!op_create_arg(ctx, op, arg, pArea, error))
        return false;

    if (!ref.empty() && ctx.refs.count(ref)) {
        error = "ref '" + ref + "' is already used in this batch";
        return false;
    }

    vnum = create_vnum(ctx, kind, pArea, arg, error);
    if (vnum < 0)
        return false;

    res["vnum"] = vnum;
    if (plot > 0)
        res["plot"] = plot;
    if (!ref.empty())
        ctx.refs[ref] = vnum;

    if (ctx.dryRun) {
        ctx.planned[kind].insert(vnum);
        if (plot > 0 && kind == "room")
            ctx.plannedRoomPlot[vnum] = plot;
        else if (plot > 0)
            ctx.plannedObjPlot[vnum] = plot;
        if (pFrom)
            ctx.plannedObjType[vnum] = pFrom->item_type;
        return true;
    }

    if (kind == "room") {
        RoomIndexData *pRoom = OLCStateRoom::createRoom(vnum);
        if (plot > 0) {
            plot_stamp_write(pRoom->props, *plotKind, owner, plot, blueprint, stampState);
            home_room_derive(pRoom);
        }
    }
    else if (kind == "mob") {
        OLCStateMobile::Pointer state(NEW, vnum);
        state->commit();
    }
    else
        obj_create(vnum, pFrom, plot, plotKind ? *plotKind : plotKindHome, owner, blueprint, stampState);

    OLCState::get_vnum_area(vnum)->changed = true;
    op_journal(ctx, kind, vnum, "create", arg + (from > 0 ? " from " + DLString(from) : DLString()));
    if (plot > 0)
        op_journal(ctx, kind, vnum, plotKind->name, "plot " + DLString(plot) + " owner " + owner);
    res["changed"] = true;
    return true;
}

/** Why a home can't be stamped to this name, or an empty string: some
 *  character must hold it, and owner is rewritten in that character's case. */
static DLString home_owner_refusal(DLString &owner)
{
    PCMemoryInterface *pci = PCharacterManager::find(owner);
    if (!pci || !(pci->getName() ^ owner))
        return "no character is named " + owner;

    owner = pci->getName();
    return DLString::emptyString;
}

/** The open public build of owner or of a character of owner's account (any
 *  state but public), as "plot N of Name", or empty: one at a time per
 *  account, as Fenia holds it too. */
static DLString commons_open_of(const DLString &owner)
{
    DLString account = AccountManager::accountOf(owner);

    for (auto &r: roomIndexMap) {
        const Json::Value &props = r.second->props;
        if (!plot_props(props, plotKindCommons) || plot_stamp(props) != r.first || plot_state(props) == "public")
            continue;

        DLString builder = plot_owner_field(props);
        if ((builder ^ owner) || (!account.empty() && AccountManager::accountOf(builder) == account))
            return "plot " + DLString(r.first) + " of " + builder;
    }

    return DLString::emptyString;
}

/** 'home claim' and 'commons claim', for the build service: a new plot behind
 *  a street door. A home: the immortal and agent profiles; a public build:
 *  the agent profile. The player profile may claim its own in a dry run only,
 *  to preview the first build: a dry run writes nothing. The first room (its
 *  vnum is the plot) is made, for a home a key copied from a build catalog
 *  key too, then the door on both sides, straight on the prototypes: nothing
 *  between the creates and the door can fail. A public build's door takes no
 *  key: the name lock (Fenia) opens it until the gods approve the build. No
 *  account owns two homes or two open public builds. A home's key attribute
 *  (mkey) is the caller's next step. */
static bool plot_claim(OlcOpContext &ctx, const PlotKind &kind, const Json::Value &op, Json::Value &res,
                       int &vnum, DLString &error)
{
    bool home = &kind == &plotKindHome;
    int doorstep, key = 0;
    DLString dirName, owner, blueprint, ref, keyRef;

    if (!op_number(ctx, op, "doorstep", doorstep, error) || (home && !op_number(ctx, op, "key", key, error))
        || !op_string(op, "dir", dirName, error) || !op_string(op, "owner", owner, error)
        || !op_string(op, "blueprint", blueprint, error) || !op_string(op, "ref", ref, error)
        || !op_string(op, "keyRef", keyRef, error))
        return false;

    if (owner.empty()) {
        error = "owner is required";
        return false;
    }

    // The stamp is a name. One no character holds (deleted between the
    // player's apply and this claim) would wait for whoever takes it next:
    // the delete has passed and nothing would restamp it.
    error = home_owner_refusal(owner);
    if (!error.empty())
        return false;

    if (ctx.policy == OLC_POLICY_PLAYER && (!ctx.dryRun || !(owner ^ ctx.ch->getName()))) {
        error = DLString("A ") + (home ? "home" : "public build")
                + " is claimed by the build service: the player profile previews its own claim in a dry run only";
        return false;
    }

    if (!home && ctx.policy == OLC_POLICY_IMMORTAL) {
        error = "A public build is claimed by the build service: the agent profile";
        return false;
    }

    if (blueprint.empty())
        blueprint = "p5";
    if (!blueprint_ok(blueprint)) {
        error = "blueprint is 1-40 letters, digits, _ or -, and not legacy";
        return false;
    }

    int door = olc_direction_index(dirName);
    if (door < 0) {
        error = "dir must be north, east, south, west, up or down";
        return false;
    }

    RoomIndexData *pStreet = get_room_index(doorstep);
    error = home_doorstep_refusal(pStreet);
    if (!error.empty())
        return false;

    if (!pStreet->room) {
        error = "room " + DLString(doorstep) + " has no instance";
        return false;
    }

    if (exit_target(ctx, doorstep, door) != 0) {
        error = "room " + DLString(doorstep) + " already has an exit " + dirName;
        return false;
    }

    // An archived home comes back through this door.
    int held = home_reserved_door(doorstep, door);
    if (held > 0) {
        error = "reserved by archived home " + DLString(held) + ": exit " + dirName + " of room "
                + DLString(doorstep) + " is its street door";
        return false;
    }

    // One plot of a kind per account: the build service checks the account
    // before it claims, a hand-run claim for an alt must not slip past that.
    // A dry run has claimed nothing yet, so a claim planned earlier in the
    // batch counts too.
    DLString account = AccountManager::accountOf(owner);
    for (auto &p: ctx.plannedPlotOwner) {
        auto pk = ctx.plannedPlotKind.find(p.first);
        if (pk == ctx.plannedPlotKind.end() || pk->second != &kind)
            continue;

        if (p.second ^ owner) {
            error = owner + " already has a " + kind.name + " plot planned in this batch: plot " + DLString(p.first);
            return false;
        }

        if (!account.empty() && AccountManager::accountOf(p.second) == account) {
            error = "the account of " + owner + " already has a " + kind.name + " plot planned in this batch: plot "
                    + DLString(p.first) + " of " + p.second;
            return false;
        }
    }

    if (home)
        error = home_account_refusal(owner, 0);
    else if (!(error = commons_open_of(owner)).empty())
        error = "the account of " + owner + " already has an open public build: " + error;
    if (!error.empty())
        return false;

    OBJ_INDEX_DATA *pKey = 0;
    if (home) {
        pKey = get_obj_index(key);
        error = template_refusal(pKey, key, kind);
        if (!error.empty())
            return false;

        if (pKey->item_type != ITEM_KEY) {
            error = "obj " + DLString(key) + " is not a key";
            return false;
        }
    }

    if ((!ref.empty() && ctx.refs.count(ref)) || (home && !keyRef.empty() && ctx.refs.count(keyRef))) {
        error = "ref already used in this batch";
        return false;
    }

    AreaIndexData *pArea = pStreet->areaIndex;

    vnum = create_vnum(ctx, "room", pArea, "next", error);
    if (vnum < 0)
        return false;

    int keyVnum = 0;
    if (home) {
        keyVnum = create_vnum(ctx, "obj", pArea, "next", error);
        if (keyVnum < 0)
            return false;
    }

    int rev = dirs[door].rev;
    DLString state = home ? "owned" : "draft";

    res["vnum"] = vnum;
    res["plot"] = vnum;
    res["kind"] = kind.name;
    if (home)
        res["key"] = keyVnum;
    res["owner"] = owner;
    if (!ref.empty())
        ctx.refs[ref] = vnum;
    if (home && !keyRef.empty())
        ctx.refs[keyRef] = keyVnum;

    if (ctx.dryRun) {
        ctx.planned["room"].insert(vnum);
        ctx.plannedRoomPlot[vnum] = vnum;
        if (home) {
            ctx.planned["obj"].insert(keyVnum);
            ctx.plannedObjPlot[keyVnum] = vnum;
            ctx.plannedObjType[keyVnum] = ITEM_KEY;
        }
        ctx.plannedPlotOwner[vnum] = owner;
        ctx.plannedPlotArea[vnum] = pArea;
        ctx.plannedPlotKind[vnum] = &kind;
        plan_exit(ctx, doorstep, door, vnum);
        plan_exit(ctx, vnum, rev, doorstep);
        return true;
    }

    RoomIndexData *pRoom = OLCStateRoom::createRoom(vnum);
    plot_stamp_write(pRoom->props, kind, owner, vnum, blueprint, state);
    if (home)
        obj_create(keyVnum, pKey, vnum, kind, owner, blueprint, state);

    home_door(pStreet, door, pRoom, keyVnum);
    home_door(pRoom, rev, pStreet, keyVnum);

    home_room_derive(pRoom);
    OLCStateRoom::resolveInstance(pRoom);
    OLCStateRoom::resolveInstance(pStreet);
    pArea->changed = true;

    DLString doorFlags = (home ? " key " + DLString(keyVnum) : DLString()) + " isdoor closed locked pickproof nopass";
    op_journal(ctx, "room", vnum, "create", "next");
    op_journal(ctx, "room", vnum, kind.name, "claim " + DLString(doorstep) + " " + dirName + " owner " + owner);
    if (home) {
        op_journal(ctx, "obj", keyVnum, "create", "next from " + DLString(key));
        op_journal(ctx, "obj", keyVnum, kind.name, "plot " + DLString(vnum) + " owner " + owner);
    }
    op_journal(ctx, "room", doorstep, dirName, "link " + DLString(vnum) + doorFlags);
    op_journal(ctx, "room", vnum, dirs[rev].name, "link " + DLString(doorstep) + doorFlags);

    res["changed"] = true;
    return true;
}

/** Every exit of a plot's rooms that leaves the plot (dir: a direction or
 *  "named", name: a named exit's keywords), every named exit inside it, and
 *  the fixtures: mobs and objects its resets place that are not the plot's.
 *  None of them is the player profile's to change. */
static void home_get_fixed(const std::set<int> &rooms, const std::set<int> &objs, Json::Value &res)
{
    res["out"] = Json::Value(Json::arrayValue);
    res["named"] = Json::Value(Json::arrayValue);
    res["fixtures"] = Json::Value(Json::arrayValue);

    for (int vnum: rooms) {
        RoomIndexData *pRoom = get_room_index(vnum);
        if (!pRoom)
            continue;

        for (int door = 0; door < DIR_SOMEWHERE; door++) {
            EXIT_DATA *pexit = pRoom->exit[door];
            if (!pexit || rooms.count(pexit->u1.vnum))
                continue;

            Json::Value e;
            e["room"] = vnum;
            e["dir"] = dirs[door].name;
            e["to"] = pexit->u1.vnum;
            res["out"].append(e);
        }

        for (auto &eexit: pRoom->extra_exits) {
            Json::Value e;
            e["room"] = vnum;
            e["dir"] = "named";
            e["name"] = String::toString(eexit->keyword);
            e["to"] = eexit->u1.vnum;
            res[rooms.count(eexit->u1.vnum) ? "named" : "out"].append(e);
        }

        std::set<std::pair<char, int> > seen;
        for (auto &reset: pRoom->resets) {
            char kind = reset->command == 'M' ? 'M'
                      : (reset->command == 'O' || reset->command == 'P' || reset->command == 'G'
                         || reset->command == 'E') ? 'O' : 0;
            if (!kind || (kind == 'O' && objs.count(reset->arg1))
                || !seen.insert(std::make_pair(kind, reset->arg1)).second)
                continue;

            Json::Value f;
            f["room"] = vnum;
            f["kind"] = kind == 'M' ? "mob" : "obj";
            f["vnum"] = reset->arg1;
            res["fixtures"].append(f);
        }
    }
}

/** 'home get': a plot by 'plot' or 'owner', plot 0 when there is no home.
 *  owner finds a built home only; plot reads a legacy one too (legacy
 *  true), and a plot of any kind (kind home or commons). The player profile
 *  reads a plot it may change and learns nothing of others. */
static bool home_get(OlcOpContext &ctx, const Json::Value &op, Json::Value &res, int &vnum,
                     DLString &error)
{
    int plot;
    DLString owner;

    if (!op_number_or(ctx, op, "plot", plot, 0, error) || !op_string(op, "owner", owner, error))
        return false;

    if (ctx.policy == OLC_POLICY_PLAYER) {
        int own = home_plot_of(ctx.ch->getName());
        if ((!owner.empty() && !(owner ^ ctx.ch->getName()))
            || (plot > 0 && plot != own && !actor_owns(ctx, plot))) {
            error = "The player profile reads its own home only";
            return false;
        }
        if (plot == 0)
            plot = own;
    }
    else if (plot == 0) {
        if (owner.empty()) {
            error = "home get takes plot or owner";
            return false;
        }
        plot = home_plot_of(owner);
    }

    vnum = plot;
    res["vnum"] = plot;
    res["plot"] = 0;

    RoomIndexData *pPlot = plot > 0 ? get_room_index(plot) : 0;
    if (!pPlot || plot_stamp(pPlot->props) != plot) {
        if (plot > 0 && ctx.policy != OLC_POLICY_PLAYER && owner.empty()) {
            error = "plot " + DLString(plot) + " is not a home";
            return false;
        }
        return true;
    }

    const PlotKind *kind = plot_kind_of(pPlot->props);
    const Json::Value *m = plot_props(pPlot->props, *kind);
    res["plot"] = plot;
    res["kind"] = kind->name;
    res["owner"] = (*m)["owner"];
    res["blueprint"] = (*m)["blueprint"];
    res["state"] = (*m)["state"];
    res["legacy"] = kind == &plotKindHome && home_any_plot(pPlot->props) != plot;
    res["area"] = pPlot->areaIndex->vnum;
    if (kind != &plotKindHome) {
        res["approver"] = (*m)["approver"];
        res["approvedAt"] = (*m)["approvedAt"];
    }

    std::set<int> rooms, objs;
    plot_rooms(plot, rooms);
    plot_objs(plot, objs);

    res["rooms"] = Json::Value(Json::arrayValue);
    for (int r: rooms)
        res["rooms"].append(r);

    res["objs"] = Json::Value(Json::arrayValue);
    for (int o: objs)
        res["objs"].append(o);

    for (int door = 0; door < DIR_SOMEWHERE; door++) {
        EXIT_DATA *pexit = pPlot->exit[door];
        if (pexit && !rooms.count(pexit->u1.vnum)) {
            res["door"]["dir"] = dirs[door].name;
            res["door"]["doorstep"] = pexit->u1.vnum;
            res["door"]["key"] = pexit->key;
            break;
        }
    }

    home_get_fixed(rooms, objs, res);

    res["entrances"] = Json::Value(Json::arrayValue);
    for (int r: rooms) {
        RoomIndexData *pRoom = get_room_index(r);
        if (pRoom && plot_entrance(ctx, pRoom, plot))
            res["entrances"].append(r);
    }
    return true;
}

/** 'home transfer': a plot to another owner by hand, the way a rename or a
 *  delete moves it (an undelete, a frozen home given back). A held plot is
 *  owned again, the new owner gets the key right. Not for the player profile. */
static bool home_transfer_op(OlcOpContext &ctx, const Json::Value &op, Json::Value &res, int &vnum,
                             DLString &error)
{
    int plot;
    DLString owner;

    if (ctx.policy == OLC_POLICY_PLAYER) {
        error = "The player profile can't transfer a home";
        return false;
    }

    if (!op_number(ctx, op, "plot", plot, error) || !op_string(op, "owner", owner, error))
        return false;

    vnum = plot;
    res["vnum"] = plot;

    RoomIndexData *pPlot = get_room_index(plot);
    if (!pPlot || home_any_plot(pPlot->props) != plot) {
        error = "plot " + DLString(plot) + " is not a home";
        return false;
    }

    if (owner.empty()) {
        error = "owner is required";
        return false;
    }

    error = home_owner_refusal(owner);
    if (!error.empty())
        return false;

    // One home per account: a home frozen, a new one built on another
    // character of the account, then the first undeleted, would give it two.
    error = home_account_refusal(owner, plot);
    if (!error.empty())
        return false;

    DLString from = home_owner(pPlot->props);
    // Owned or open is live; anything else (held) the transfer revives.
    bool held = home_plot(pPlot->props) != plot;

    res["plot"] = plot;
    res["owner"] = owner;
    res["from"] = from;

    if ((from ^ owner) && !held) {
        res["changed"] = false;
        return true;
    }

    if (ctx.dryRun)
        return true;

    std::set<int> plots;
    plots.insert(plot);
    home_transfer(plots, from, owner, true, ctx.ch->getName(), OlcOps::policyName(ctx.policy), "api");
    home_grant_keys(plots, owner);

    res["changed"] = true;
    return true;
}

/*--------------------------------------------------------------------------
 * Home archive: a home nobody owns leaves the world and comes back
 * (OLC_P5_HOMES.md section 13). Every error starts with a code word the
 * caller reads: gone, archived, wired, busy, write, partial, none, taken,
 * street, owner.
 *-------------------------------------------------------------------------*/

/** Floor items, contents included, that the drop format keeps. */
static int drop_saved_count(Object *list)
{
    int n = 0;

    for (Object *obj = list; obj; obj = obj->next_content)
        if (obj_drop_saved(obj))
            n += 1 + drop_saved_count(obj->contains);

    return n;
}

/** The objects a drop file holds whole: its "#O" record heads and "End"
 *  record tails, which fwrite_obj_0 writes first and last; -1 when it can't
 *  be read, or a record was cut between the two. */
static int drop_file_count(const DLString &path)
{
    DLString text;
    if (!home_read_file(path, text))
        return -1;

    std::istringstream is(text);
    int heads = 0, tails = 0;

    for (std::string line; std::getline(is, line); )
        if (line == "#O")
            heads++;
        else if (line == "End")
            tails++;

    return heads == tails ? heads : -1;
}

/** An NPC one of the plot's own resets loaded: they load it again after a
 *  restore, so it goes instead of out to the street. */
static bool plot_reset_npc(Character *ch, const std::set<int> &rooms)
{
    return ch->is_npc() && rooms.count(ch->getNPC()->reset_room) > 0;
}

/** What an NPC carries that its own reset did not give it (a player handed
 *  it over): a reboot keeps that, so the archive does too. */
static void npc_spare_items(Character *ch, std::vector<Object *> &out)
{
    for (Object *obj = ch->carrying; obj; obj = obj->next_content)
        if (obj->reset_mob != ch->getID())
            out.push_back(obj);
}

static int npc_spare_count(Character *ch)
{
    std::vector<Object *> spare;
    int n = 0;

    npc_spare_items(ch, spare);
    for (Object *obj: spare)
        if (obj_drop_saved(obj))
            n += 1 + drop_saved_count(obj->contains);

    return n;
}

/** Where the plot meets the world: the one street exit into it, and
 *  whatever else leads in (exits, extra exits, resets that load into it). */
struct HomeWiring {
    int street, door, entry;
    StringList wired;

    HomeWiring() : street(0), door(-1), entry(0) { }
};

static void home_wiring(const std::set<int> &rooms, HomeWiring &w)
{
    for (auto &r: roomIndexMap) {
        RoomIndexData *other = r.second;
        if (rooms.count(other->vnum))
            continue;

        for (int door = 0; door < DIR_SOMEWHERE; door++) {
            EXIT_DATA *pexit = other->exit[door];
            if (!pexit || !rooms.count(pexit->u1.vnum))
                continue;

            if (w.street == 0) {
                w.street = other->vnum;
                w.door = door;
                w.entry = pexit->u1.vnum;
            }
            else
                w.wired.push_back("room " + DLString(other->vnum) + " exit " + dirs[door].name
                                  + " to " + DLString(pexit->u1.vnum));
        }

        for (auto &eexit: other->extra_exits)
            if (rooms.count(eexit->u1.vnum))
                w.wired.push_back("room " + DLString(other->vnum) + " extra exit '"
                                  + String::toString(eexit->keyword) + "' to " + DLString(eexit->u1.vnum));

        for (auto &reset: other->resets)
            if ((reset->command == 'M' || reset->command == 'O') && rooms.count(reset->arg3))
                w.wired.push_back("a reset in room " + DLString(other->vnum) + " loads into "
                                  + DLString(reset->arg3));
    }
}

/** An exit as the area saver writes it, KOI8. */
static DLString exit_xml(exit_data *pexit)
{
    XMLExitDir xe;
    xe.init(pexit);
    return node_xml(to_node(xe, "exit"));
}

static Json::Value vnum_array(const std::set<int> &vnums)
{
    Json::Value a(Json::arrayValue);
    for (int v: vnums)
        a.append(v);
    return a;
}

static DLString file_stamp()
{
    char stamp[32];
    time_t now = dreamland->getCurrentTime();
    struct tm tmNow;

    gmtime_r(&now, &tmNow);
    strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tmNow);
    return stamp;
}

/** Every plot room in one document, each as the area saver writes it
 *  (resets, exits and props included), in UTF-8. */
static DLString rooms_xml(const std::set<int> &rooms)
{
    XMLDocument::Pointer doc(NEW);
    XMLNode::Pointer top(NEW);
    ostringstream os;

    top->setName("rooms");
    for (int vnum: rooms) {
        XMLNode::Pointer node = room_node(get_room_index(vnum));
        node->insertAttribute("vnum", DLString(vnum));
        top->appendChild(node);
    }

    doc->appendChild(top);
    doc->save(os);
    return os.str();
}

/** The answer fields archive, restore and forget share. */
static void archive_answer(Json::Value &res, int plot, int rooms, int items, int people,
                           int street, int door)
{
    res["plot"] = plot;
    res["rooms"] = rooms;
    res["items"] = items;
    res["people"] = people;
    res["street"] = street;
    res["dir"] = door >= 0 && door < DIR_SOMEWHERE ? dirs[door].name : "";
}

/** 'home archive' {plot, reason orphan|idle, owners [{name, born, acct}],
 *  dry}: everybody inside goes out to the street (a vampire in a grave dug
 *  there is dug out first), what the plot's own reset NPCs were handed goes
 *  to the floor, the rooms and floor items go to homes-archive/<plot>, and
 *  only once that is on disk (the item files read back) do the NPCs and the
 *  rooms leave the world. Object prototypes stay. Not for the player profile. */
static bool home_archive(OlcOpContext &ctx, const Json::Value &op, Json::Value &res, int &vnum,
                         DLString &error)
{
    int plot;
    DLString reason;

    if (ctx.policy == OLC_POLICY_PLAYER) {
        error = "The player profile can't archive a home";
        return false;
    }

    if (!op_number(ctx, op, "plot", plot, error) || !op_string(op, "reason", reason, error))
        return false;

    vnum = plot;
    res["vnum"] = plot;

    Json::Value owners(Json::arrayValue);
    if (op.isMember("owners") && !op["owners"].isArray()) {
        error = "owners must be an array of {name, born, acct}";
        return false;
    }

    for (auto &o: op["owners"]) {
        DLString name, born, acct;

        if (!o.isObject()) {
            error = "owners must be an array of {name, born, acct}";
            return false;
        }

        if (!op_string(o, "name", name, error) || !op_string(o, "born", born, error)
            || !op_string(o, "acct", acct, error))
            return false;

        Json::Value row(Json::objectValue);
        row["name"] = name;
        row["born"] = born;
        row["acct"] = acct;
        owners.append(row);
    }

    bool dry = ctx.dryRun || op_bool(op, "dry");

    // An archived plot has no rooms left: archived is the better answer.
    if (DLFile(home_archive_dir(plot) + "/meta.json").exist() || home_reserved_room(plot) > 0) {
        error = "archived: plot " + DLString(plot) + " already has an archive";
        return false;
    }

    std::set<int> rooms;
    plot_rooms(plot, rooms);
    if (rooms.empty()) {
        error = "gone: no room carries plot " + DLString(plot);
        return false;
    }

    // A home leaves orphaned or idle; a public build rejected, stale or
    // with nobody left to build it.
    const PlotKind *kind = plot_kind_of(get_room_index(*rooms.begin())->props);
    if (kind == &plotKindHome ? reason != "orphan" && reason != "idle"
                              : reason != "reject" && reason != "stale" && reason != "orphan") {
        error = kind == &plotKindHome ? "reason must be orphan or idle"
                                      : "reason must be reject, stale or orphan for a public build";
        return false;
    }

    HomeWiring w;
    home_wiring(rooms, w);

    if (w.street == 0)
        w.wired.push_back("no street exit leads into plot " + DLString(plot));

    if (!w.wired.empty()) {
        error = "wired: " + w.wired.join("; ");
        return false;
    }

    RoomIndexData *pStreet = get_room_index(w.street);
    if (!pStreet->room) {
        error = "wired: street room " + DLString(w.street) + " has no instance";
        return false;
    }

    // A vampire asleep in a grave dug here is not in the room: undig puts
    // him back into was_in_room, which would be a removed room.
    std::vector<Character *> digged;
    for (Character *wch = char_list; wch; wch = wch->next)
        if (DIGGED(wch) && wch->was_in_room && rooms.count(wch->was_in_room->vnum))
            digged.push_back(wch);

    int items = 0, people = digged.size();

    for (int r: rooms) {
        RoomIndexData *pRoom = get_room_index(r);

        error = OLCStateRoom::keepRefusal(pRoom);
        if (!error.empty()) {
            error = "busy: " + error;
            return false;
        }

        if (!pRoom->room)
            continue;

        items += drop_saved_count(pRoom->room->contents);
        for (Character *rch = pRoom->room->people; rch; rch = rch->next_in_room)
            if (plot_reset_npc(rch, rooms))
                items += npc_spare_count(rch);
            else
                people++;
    }

    archive_answer(res, plot, rooms.size(), items, people, w.street, w.door);

    if (dry)
        return true;

    for (Character *wch: digged) {
        undig(wch);

        if (DIGGED(wch) || !wch->in_room || !rooms.count(wch->in_room->vnum)) {
            error = "busy: " + DLString(wch->getNameC()) + " could not be dug out of a grave in plot "
                    + DLString(plot);
            return false;
        }
    }

    // Out to the street first: they are not part of the archive. The plot's
    // own reset NPCs stay until the archive is on disk.
    MultiMessage selfLeave("The house is shut, and you find yourself outside, in the street.",
                           "Дом запирают, и ты оказываешься снаружи, на улице.",
                           "Дім зачиняють, і ти опиняєшся надворі, на вулиці.");
    MultiMessage roomEnter("%1$^C1 is out in the street.",
                           "%1$^C1 оказывается на улице.",
                           "%1$^C1 опиняється на вулиці.");

    for (int r: rooms) {
        Room *room = get_room_index(r)->room;
        if (!room)
            continue;

        std::vector<Character *> inside;
        for (Character *rch = room->people; rch; rch = rch->next_in_room)
            inside.push_back(rch);

        for (Character *rch: inside)
            if (rch->in_room == room && !plot_reset_npc(rch, rooms))
                transfer_char(rch, 0, pStreet->room, MultiMessage(), selfLeave, roomEnter);

        for (Character *rch = room->people; rch; rch = rch->next_in_room)
            if (!plot_reset_npc(rch, rooms)) {
                error = "busy: " + DLString(rch->getNameC()) + " could not leave room " + DLString(r);
                return false;
            }
    }

    // What a player handed a reset NPC goes to the floor and rides the archive.
    {
        NoItemSaves noSaves;

        for (int r: rooms) {
            Room *room = get_room_index(r)->room;
            if (!room)
                continue;

            for (Character *rch = room->people; rch; rch = rch->next_in_room) {
                std::vector<Object *> spare;
                npc_spare_items(rch, spare);

                for (Object *obj: spare) {
                    obj_from_char(obj);
                    obj_to_room(obj, room);
                }
            }
        }
    }

    for (int r: rooms)
        if (get_room_index(r)->room)
            save_items(get_room_index(r)->room);

    // The archive on disk, synced and read back, before anything leaves the world.
    DLString dir = home_archive_dir(plot);
    DLString objDir = dir + "/objects";

    if (!home_make_dir(home_archive_root()) || !home_make_dir(dir) || !home_make_dir(objDir)) {
        error = "write: cannot make " + dir;
        return false;
    }

    Json::Value roomItems(Json::objectValue);
    items = 0;

    for (int r: rooms) {
        Room *room = get_room_index(r)->room;
        if (!room)
            continue;

        DLString file = objDir + "/" + DLString(r);
        int want = drop_saved_count(room->contents);

        if (!save_room_objects_to(room, file.c_str(), true)) {
            error = "write: floor items of room " + DLString(r);
            return false;
        }

        // fwrite_obj_0 logs a record it could not write and goes on.
        int got = drop_file_count(file);
        if (got != want) {
            error = "write: room " + DLString(r) + ": " + (got < 0 ? DLString("a cut record or no file")
                    : DLString(got) + " of " + DLString(want) + " items") + " on disk";
            return false;
        }

        roomItems[DLString(r)] = want;
        items += want;
    }

    res["items"] = items;

    if (!home_sync_dir(objDir) || !home_write_durable(dir + "/rooms.xml", rooms_xml(rooms), false)) {
        error = "write: " + dir + "/rooms.xml";
        return false;
    }

    RoomIndexData *pPlot = rooms.count(plot) ? get_room_index(plot) : get_room_index(*rooms.begin());
    RoomIndexData *pEntry = get_room_index(w.entry);
    int rev = dirs[w.door].rev;
    EXIT_DATA *plotExit = pEntry->exit[rev];

    HomeReservation reserved;
    reserved.rooms = rooms;
    plot_objs(plot, reserved.objs, true);
    reserved.street = w.street;
    reserved.door = w.door;

    Json::Value meta(Json::objectValue);
    meta["plot"] = plot;
    meta["state"] = "partial";
    meta["partial"] = "the rooms are not removed yet";
    meta["area"] = pPlot->areaIndex->vnum;
    meta["areaFile"] = pPlot->areaIndex->area_file->file_name;
    meta["kind"] = kind->name;
    meta["owner"] = plot_owner_field(pPlot->props);
    if (plot_props(pPlot->props, *kind))
        meta[kind->key] = *plot_props(pPlot->props, *kind);
    meta["street"] = w.street;
    meta["dir"] = dirs[w.door].name;
    meta["entry"] = w.entry;
    meta["streetExit"] = exit_xml(pStreet->exit[w.door]);
    meta["plotExit"] = plotExit && plotExit->u1.vnum == w.street ? exit_xml(plotExit) : DLString::emptyString;
    meta["roomVnums"] = vnum_array(reserved.rooms);
    meta["objVnums"] = vnum_array(reserved.objs);
    meta["rooms"] = (int)rooms.size();
    meta["items"] = items;
    meta["roomItems"] = roomItems;
    meta["people"] = people;
    meta["reason"] = reason;
    meta["owners"] = owners;
    meta["at"] = (Json::Int64)dreamland->getCurrentTime();
    meta["actor"] = ctx.ch->getName();
    meta["profile"] = OlcOps::policyName(ctx.policy);

    if (!home_archive_meta_write(plot, meta)) {
        error = "write: " + dir + "/meta.json";
        return false;
    }

    if (!home_reserve(plot, reserved)) {
        // No index entry, no archive: a meta.json alone would say "archived"
        // about a home still in the world.
        ::unlink((dir + "/meta.json").c_str());
        error = "write: " + home_archive_root() + "/reserved.json";
        return false;
    }

    // From here on the archive holds everything; what fails leaves it partial.
    // A room that stays has lost its exits and resets: its area saves too.
    std::set<AreaIndexData *> areas;
    areas.insert(pStreet->areaIndex);

    for (int r: rooms) {
        areas.insert(get_room_index(r)->areaIndex);

        // The plot's own reset NPCs: their resets load them again after a restore.
        Room *room = get_room_index(r)->room;
        if (!room)
            continue;

        std::vector<Character *> npcs;
        for (Character *rch = room->people; rch; rch = rch->next_in_room)
            npcs.push_back(rch);

        for (Character *rch: npcs)
            if (rch->in_room == room && plot_reset_npc(rch, rooms))
                extract_char(rch);
    }

    {
        NoItemSaves noSaves;

        for (int r: rooms) {
            Room *room = get_room_index(r)->room;
            if (!room)
                continue;

            Object *obj_next;
            for (Object *obj = room->contents; obj; obj = obj_next) {
                obj_next = obj->next_content;
                extract_obj(obj);
            }
        }
    }

    // Empty drop files now: a room that stays must not bring the items back at boot.
    for (int r: rooms)
        if (get_room_index(r)->room)
            save_items(get_room_index(r)->room);

    OLCStateRoom::delete_exit(pStreet, w.door);
    OLCStateRoom::resolveInstance(pStreet);
    op_journal(ctx, "room", w.street, dirs[w.door].name, "delete: home " + DLString(plot) + " archived");

    // The plot's own ways between its rooms and its resets: deleteRefusal
    // refuses a room another room still leads to or loads into.
    for (int r: rooms) {
        RoomIndexData *pRoom = get_room_index(r);

        for (int door = 0; door < DIR_SOMEWHERE; door++)
            if (pRoom->exit[door] && pRoom->room)
                OLCStateRoom::delete_exit(pRoom, door);
            else
                pRoom->exit[door] = 0;

        pRoom->extra_exits.clear();

        for (int n = pRoom->resets.size(); n > 0; n--)
            reset_delete(ctx.ch, pRoom, n);
    }

    StringList left;

    for (int r: rooms) {
        RoomIndexData *pRoom = get_room_index(r);
        DLString refusal = OLCStateRoom::deleteRefusal(pRoom);

        if (!refusal.empty()) {
            left.push_back(refusal);
            continue;
        }

        OLCStateRoom::unregisterRoom(pRoom);
        unlink_room_saves(r);
        op_journal(ctx, "room", r, "home", "archive " + reason);
    }

    // olc-push carries the removal to git from the saved files.
    DLString failed;
    if (!home_save_areas(areas, &failed))
        op_warning(ctx, "area " + failed + " did not save, the autosave retries");

    res["changed"] = true;

    if (!left.empty()) {
        meta["partial"] = left.join("; ");
        bool marked = home_archive_meta_write(plot, meta);
        home_alarm("Home archive partial: plot " + DLString(plot),
                   "the archive stopped half way: " + left.join("; ") + ". homes-archive/"
                   + DLString(plot) + " is marked partial"
                   + (marked ? DLString() : DLString(" (from before the removals: this detail did not write)"))
                   + ", restore refuses it until it is finished or forgotten by hand.");
        error = "partial: " + left.join("; ");
        return false;
    }

    meta["state"] = "archived";
    meta.removeMember("partial");
    if (!home_archive_meta_write(plot, meta)) {
        home_alarm("Home archive partial: plot " + DLString(plot),
                   "every room left, but meta.json could not be marked archived: restore"
                   " refuses it until meta.json says state archived.");
        op_warning(ctx, "meta.json still says partial: restore refuses it until a god fixes it");
    }

    LogStream::sendNotice() << "homes: plot " << plot << " archived (" << reason << "), "
                            << rooms.size() << " room(s), " << items << " item(s)" << endl;
    return true;
}

/** An archive's rooms.xml as vnum -> room. False with error when it does
 *  not parse. */
static bool archive_rooms(int plot, std::map<int, XMLRoom> &out, DLString &error)
{
    DLString text;
    DLString path = home_archive_dir(plot) + "/rooms.xml";

    if (!home_read_file(path, text)) {
        error = "cannot read " + path;
        return false;
    }

    XMLDocument::Pointer doc;
    XMLNode::Pointer top = parse_xml_text(text, doc, error);
    if (!top)
        return false;

    try {
        for (auto &n: top->getNodeList()) {
            if (!is_element(n) || n->getName() != "room")
                continue;

            DLString v = n->getAttribute("vnum");
            if (!v.isNumber() || v.toInt() <= 0) {
                error = "a room in " + path + " has no vnum";
                return false;
            }

            out[v.toInt()].fromXML(n);
        }
    } catch (const std::exception &e) {
        error = path + ": " + e.what();
        return false;
    }

    return true;
}

/** The character meta.json names as an owner, if it is still that
 *  character: the name exists, and its creation time matches the owners
 *  list where the list knows it. The game hands a deleted name out again. */
static PCMemoryInterface *archived_owner(const DLString &name, const Json::Value &owners)
{
    PCMemoryInterface *pci = PCharacterManager::find(name);
    if (!pci || !(pci->getName() ^ name))
        return 0;

    if (owners.isArray())
        for (auto &o: owners) {
            if (!o.isObject() || !o["name"].isString() || !(DLString(o["name"].asString()) ^ name)
                || !o["born"].isString())
                continue;

            DLString born(o["born"].asString());
            if (born.isNumber() && born.toLong() > 0 && pci->getCreated() != born.toLong())
                return 0;
        }

    return pci;
}

/** Whose a held home was: what a delete wrote into meta.json while it was
 *  archived, else the held stamp it was archived with, else the owner whose
 *  name is gone or taken, with the creation time and account the owners list
 *  gave at the archive. heldFrom is the lower-case name, as a delete writes it. */
static void archived_held(const Json::Value &meta, DLString &from, long &born, DLString &acct)
{
    const Json::Value &src = meta.isMember("heldFrom") ? meta : meta["mansion"];

    from = src["heldFrom"].isString() ? DLString(src["heldFrom"].asString()) : DLString();
    acct = src["heldAcct"].isString() ? DLString(src["heldAcct"].asString()) : DLString();

    DLString b = src["heldBorn"].isString() ? DLString(src["heldBorn"].asString()) : DLString();
    born = b.isNumber() ? b.toLong() : 0;

    if (!from.empty() || !meta["owner"].isString())
        return;

    from = DLString(meta["owner"].asString()).toLower();

    if (meta["owners"].isArray())
        for (auto &o: meta["owners"]) {
            if (!o.isObject() || !o["name"].isString() || !(DLString(o["name"].asString()) ^ from))
                continue;

            DLString ob = o["born"].isString() ? DLString(o["born"].asString()) : DLString();
            born = ob.isNumber() ? ob.toLong() : 0;
            acct = o["acct"].isString() ? DLString(o["acct"].asString()) : DLString();
            break;
        }
}

/** 'home restore' {plot, owner, dry}: the rooms back on the same vnums, the
 *  street door as it was, the floor items. A built home is stamped: owner
 *  given -> that owner; none -> the owner in meta.json while that character
 *  still exists, else held with whose it was. A legacy home keeps its stamp.
 *  Items that did not come back answer lost and scream; a failed area save
 *  keeps the archive and its reservation and answers partial. The archive
 *  dir moves to homes-archive/restored/<plot>-<time>. Not for the player
 *  profile. */
static bool home_restore(OlcOpContext &ctx, const Json::Value &op, Json::Value &res, int &vnum,
                         DLString &error)
{
    int plot;
    DLString owner;

    if (ctx.policy == OLC_POLICY_PLAYER) {
        error = "The player profile can't restore a home";
        return false;
    }

    if (!op_number(ctx, op, "plot", plot, error) || !op_string(op, "owner", owner, error))
        return false;

    vnum = plot;
    res["vnum"] = plot;

    bool dry = ctx.dryRun || op_bool(op, "dry");

    Json::Value meta;
    if (!home_archive_meta(plot, meta)) {
        error = "none: plot " + DLString(plot) + " has no archive";
        return false;
    }

    if (meta["state"].asString() != "archived") {
        error = "partial: the archive of plot " + DLString(plot) + " is "
                + meta["state"].asString() + ": " + meta["partial"].asString();
        return false;
    }

    HomeReservation r;
    home_reservation_parse(meta, r);

    std::map<int, XMLRoom> xrooms;
    if (!archive_rooms(plot, xrooms, error)) {
        error = "partial: " + error;
        return false;
    }

    for (int v: r.rooms) {
        if (!xrooms.count(v)) {
            error = "partial: rooms.xml has no room " + DLString(v);
            return false;
        }

        if (get_room_index(v)) {
            error = "taken: room " + DLString(v) + " exists";
            return false;
        }

        if (!OLCState::get_vnum_area(v)) {
            error = "taken: no area holds vnum " + DLString(v) + " now";
            return false;
        }
    }

    if (r.rooms.size() != xrooms.size()) {
        error = "partial: rooms.xml and meta.json name different rooms";
        return false;
    }

    int entry = meta["entry"].isInt() ? meta["entry"].asInt() : 0;
    if (r.door < 0 || !r.rooms.count(entry)) {
        error = "partial: meta.json names no street door";
        return false;
    }

    RoomIndexData *pStreet = get_room_index(r.street);
    if (!pStreet || !pStreet->room) {
        error = "street: room " + DLString(r.street) + " is gone";
        return false;
    }

    if (pStreet->exit[r.door]) {
        error = "street: room " + DLString(r.street) + " has an exit " + dirs[r.door].name
                + " to " + DLString(pStreet->exit[r.door]->u1.vnum) + " now";
        return false;
    }

    XMLDocument::Pointer exitDoc;
    XMLNode::Pointer exitNode = parse_xml_text(koi2utf(meta["streetExit"].asString()), exitDoc, error);
    if (!exitNode) {
        error = "partial: streetExit in meta.json: " + error;
        return false;
    }

    XMLExitDir xe;
    try {
        xe.fromXML(exitNode);
    } catch (const std::exception &e) {
        error = DLString("partial: streetExit in meta.json: ") + e.what();
        return false;
    }

    // Who the home comes back to. Only a built home is stamped here; Fenia
    // keeps the owners of a legacy one.
    Json::Value stampProps(Json::objectValue);
    stampProps["mansion"] = meta["mansion"];

    bool built = home_any_plot(stampProps) == plot;
    bool stampHeld = built && home_plot(stampProps) != plot;
    DLString archivedOwner = home_owner(stampProps);
    DLString stamped = archivedOwner, heldFrom, heldAcct;
    long heldBorn = 0;
    bool held = false;

    if (built) {
        if (owner.empty()) {
            DLString metaOwner = meta["owner"].isString() ? DLString(meta["owner"].asString()) : DLString();
            PCMemoryInterface *pci = metaOwner.empty() ? 0 : archived_owner(metaOwner, meta["owners"]);

            if (pci && !stampHeld)
                stamped = pci->getName();
            else {
                archived_held(meta, heldFrom, heldBorn, heldAcct);
                stamped = DLString::emptyString;
                held = true;
            }
        }
        else {
            error = home_owner_refusal(owner);
            if (!error.empty()) {
                error = "owner: " + error;
                return false;
            }
            stamped = owner;
        }

        // One home per account, as transfer holds it: one built while this
        // one was archived refuses the restore, the archive stays.
        if (!held) {
            error = home_account_refusal(stamped, plot);
            if (!error.empty()) {
                error = "owner: " + error;
                return false;
            }
        }
    }

    if (!built && !owner.empty())
        op_warning(ctx, "owner ignored: plot " + DLString(plot)
                        + (meta.isMember(plotKindHome.key) ? DLString(" is a legacy home, its owners are Fenia's")
                                                           : DLString(" is not a home, it keeps its stamp")));

    // Resets whose prototype went while the home was away would complain at
    // every area reset.
    // The G and E lines after a dropped M would give its gear to the mob
    // before it, or to none.
    for (auto &x: xrooms) {
        bool mobDropped = false;

        for (auto it = x.second.resets.begin(); it != x.second.resets.end(); ) {
            DLString why = reset_proto_refusal(*it);

            if (it->command == 'M')
                mobDropped = !why.empty();
            else if (it->command == 'O')
                mobDropped = false;
            else if ((it->command == 'G' || it->command == 'E') && mobDropped && why.empty())
                why = "it equips the mob of a dropped reset";

            if (why.empty()) {
                it++;
                continue;
            }

            op_warning(ctx, "room " + DLString(x.first) + ": reset dropped: " + why);
            it = x.second.resets.erase(it);
        }
    }

    int archivedItems = meta["items"].isInt() ? meta["items"].asInt() : 0;

    archive_answer(res, plot, r.rooms.size(), archivedItems, 0, r.street, r.door);
    res["owner"] = stamped;
    res["itemsArchived"] = archivedItems;
    res["lost"] = false;

    if (dry)
        return true;

    std::set<AreaIndexData *> areas;
    areas.insert(pStreet->areaIndex);

    for (auto &x: xrooms) {
        RoomIndexData *pRoom = x.second.compat(x.first);
        OLCStateRoom::registerRoom(pRoom);
        areas.insert(pRoom->areaIndex);
    }

    EXIT_DATA *pexit = xe.compat();
    pexit->orig_door = r.door;
    pexit->u1.vnum = entry;
    pStreet->exit[r.door] = pexit;
    pStreet->room->exit[r.door] = pexit->create();
    OLCStateRoom::resolveInstance(pStreet);
    op_journal(ctx, "room", r.street, dirs[r.door].name, "link " + DLString(entry) + ": home " + DLString(plot) + " restored");

    // A room an exit of the home led to may have gone while it was away.
    for (int v: r.rooms) {
        RoomIndexData *pRoom = get_room_index(v);

        for (auto &d: OLCStateRoom::dropDanglingExits(pRoom))
            op_warning(ctx, "room " + DLString(v) + ": exit " + d + " dropped, that room is gone");

        OLCStateRoom::resolveInstance(pRoom);
        op_journal(ctx, "room", v, "home", "restore");
    }

    if (built) {
        std::set<int> plots;
        plots.insert(plot);
        DLString actor = ctx.ch->getName();
        DLString profile = OlcOps::policyName(ctx.policy);

        // A stamp held at the archive keeps its own held fields unless a
        // delete was seen while it was away.
        if (held) {
            if (!stampHeld || meta.isMember("heldFrom"))
                home_transfer(plots, heldFrom, DLString::emptyString, false, actor, profile, "api",
                              heldBorn, heldAcct);
        }
        else {
            // A delete seen while it was away leaves the stamp owned by the
            // old name: a new character of that name is a transfer too.
            if (!(stamped ^ archivedOwner) || stampHeld || meta.isMember("heldFrom"))
                home_transfer(plots, archivedOwner, stamped, !owner.empty(), actor, profile, "api");

            if (!owner.empty())
                home_grant_keys(plots, stamped);
        }
    }

    // The drop reader unlinks what it read: it reads copies, the archive keeps
    // the originals. Every room is counted against what the archive wrote.
    DLString dir = home_archive_dir(plot);
    DLString loadDir = dir + "/load";
    const Json::Value &roomItems = meta["roomItems"];
    StringList lost;
    int items = 0;

    {
        NoItemSaves noSaves;

        if (!home_make_dir(loadDir))
            lost.push_back("cannot make " + loadDir);
        else {
            std::vector<char> path(loadDir.begin(), loadDir.end());
            path.push_back(0);

            for (int v: r.rooms) {
                DLString key(v), src = dir + "/objects/" + key, text;
                Room *room = get_room_index(v)->room;
                int want = roomItems.isObject() && roomItems[key].isInt() ? roomItems[key].asInt() : -1;

                if (!room || !DLFile(src).exist()) {
                    if (want > 0)
                        lost.push_back("room " + key + ": " + DLString(want) + " item(s), no file to load");
                    continue;
                }

                if (!home_read_file(src, text)) {
                    lost.push_back("room " + key + ": " + src + " unreadable");
                    continue;
                }

                if (!home_write_durable(loadDir + "/" + key, text, false)) {
                    lost.push_back("room " + key + ": cannot copy " + src);
                    continue;
                }

                int before = drop_saved_count(room->contents);
                load_room_objects(room, &path[0], true);

                int got = drop_saved_count(room->contents) - before;
                items += got;
                if (want >= 0 && got != want)
                    lost.push_back("room " + key + ": " + DLString(got) + " of " + DLString(want) + " item(s) loaded");
            }

            ::rmdir(loadDir.c_str());
        }
    }

    for (int v: r.rooms)
        if (get_room_index(v)->room)
            save_items(get_room_index(v)->room);

    if (lost.empty() && items != archivedItems)
        lost.push_back(DLString(items) + " of " + DLString(archivedItems) + " item(s) loaded");

    res["items"] = items;
    res["lost"] = !lost.empty();
    if (!lost.empty())
        res["lostDetail"] = lost.join("; ");
    res["changed"] = true;

    // Until the area files hold the rooms, the archive is the only copy that
    // survives a crash: it stays, reserved, and restore refuses it.
    DLString failed;
    if (!home_save_areas(areas, &failed)) {
        meta["state"] = "partial";
        meta["partial"] = "restore: the rooms are back in the world but " + failed
                          + " did not save; forget the archive once the area files hold them";
        bool marked = home_archive_meta_write(plot, meta);
        home_alarm("Home restore partial: plot " + DLString(plot),
                   "the rooms and items are back in the world, but " + failed + " did not save."
                   " The archive stays in " + dir + ", reserved, "
                   + (marked ? DLString("marked partial") : DLString("and meta.json could not be marked partial:"
                      " it still says archived, a restore answers taken"))
                   + ". Forget it once the autosave has written the area"
                   + (lost.empty() ? DLString(".") : ". Items not back: " + lost.join("; ")));
        error = "partial: area save: " + failed;
        return false;
    }

    // Kept, not deleted. An index entry left behind lets go at the next load.
    DLString restoredDir = home_archive_root() + "/restored";
    DLString target = restoredDir + "/" + DLString(plot) + "-" + file_stamp();
    bool moved = home_make_dir(restoredDir) && ::rename(dir.c_str(), target.c_str()) == 0;

    if (moved)
        home_sync_dir(home_archive_root());
    else {
        op_warning(ctx, "the archive stays in " + dir + ": move it away by hand or it is reserved again at the next load");
        home_alarm("Home restore: plot " + DLString(plot) + " archive not moved",
                   "the home is back, but " + dir + " could not move to " + target
                   + ". Move it by hand, or the next load reserves the plot's vnums again.");
    }

    if (!home_unreserve(plot))
        op_warning(ctx, "reserved.json not rewritten: plot " + DLString(plot) + " stays reserved until the next load");

    if (!lost.empty())
        home_alarm("Home restore: plot " + DLString(plot) + " items not all back",
                   lost.join("; ") + ". The archived items are in " + (moved ? target : dir) + "/objects.");

    LogStream::sendNotice() << "homes: plot " << plot << " restored, "
                            << r.rooms.size() << " room(s), " << items << " item(s)" << endl;
    return true;
}

/** 'home archives': every archive in homes-archive, one row each. */
static bool home_archives(OlcOpContext &ctx, const Json::Value &op, Json::Value &res, int &vnum,
                          DLString &error)
{
    if (ctx.policy == OLC_POLICY_PLAYER) {
        error = "The player profile can't list archived homes";
        return false;
    }

    std::set<int> plots;
    if (!home_archive_plots(plots)) {
        error = "busy: " + home_archive_root() + " can't be read, see the game log";
        return false;
    }

    vnum = 0;
    res["archives"] = Json::Value(Json::arrayValue);

    for (int plot: plots) {
        Json::Value meta, row(Json::objectValue);

        row["plot"] = plot;
        if (!home_archive_meta(plot, meta)) {
            row["state"] = "unreadable";
            res["archives"].append(row);
            continue;
        }

        row["kind"] = meta["kind"].isString() ? meta["kind"] : Json::Value(plotKindHome.name);
        row["owner"] = meta["owner"];
        row["reason"] = meta["reason"];
        row["at"] = meta["at"];
        row["rooms"] = meta["rooms"];
        row["items"] = meta["items"];
        row["state"] = meta["state"];
        row["street"] = meta["street"];
        row["dir"] = meta["dir"];
        res["archives"].append(row);
    }

    return true;
}

/** 'home forget' {plot, dry}: an archive dropped and its vnums let go, for
 *  test cleanup and capacity. The dir moves to homes-archive/forgotten/
 *  <plot>-<time>, the plot's object prototypes are deleted. The immortal
 *  profile only. */
static bool home_forget(OlcOpContext &ctx, const Json::Value &op, Json::Value &res, int &vnum,
                        DLString &error)
{
    int plot;

    if (ctx.policy != OLC_POLICY_IMMORTAL) {
        error = "Only the immortal profile forgets an archived home";
        return false;
    }

    if (!op_number(ctx, op, "plot", plot, error))
        return false;

    vnum = plot;
    res["vnum"] = plot;

    bool dry = ctx.dryRun || op_bool(op, "dry");
    DLString dir = home_archive_dir(plot);

    if (!DLFile(dir + "/meta.json").exist()) {
        error = "none: plot " + DLString(plot) + " has no archive";
        return false;
    }

    // The index first: it is what holds the vnums, meta.json may not parse.
    Json::Value meta;
    HomeReservation r;
    bool parsed = home_archive_meta(plot, meta);
    if (!home_reservation(plot, r) && parsed)
        home_reservation_parse(meta, r);

    archive_answer(res, plot, r.rooms.size(), meta["items"].isInt() ? meta["items"].asInt() : 0, 0,
                   r.street, r.door);

    // The prototypes go with the archive, unless a room of the plot still
    // stands (an archive stopped half way, a restore whose area save failed):
    // that home still uses them. Left stamped, they would join a new plot
    // claimed on the same vnum.
    std::set<int> objs, standing;
    plot_objs(plot, objs);
    plot_rooms(plot, standing);
    for (int v: r.rooms)
        if (get_room_index(v))
            standing.insert(v);

    if (!standing.empty() && !objs.empty()) {
        op_warning(ctx, DLString((int)standing.size()) + " room(s) of plot " + DLString(plot)
                        + " still in the world: its " + DLString((int)objs.size())
                        + " object prototype(s) stay");
        objs.clear();
    }

    int copies = 0;
    for (Object *obj = object_list; obj; obj = obj->next)
        if (obj->pIndexData && objs.count(obj->pIndexData->vnum))
            copies++;

    if (copies > 0)
        op_warning(ctx, DLString(copies) + " item(s) in the world are made from these prototypes:"
                        " they vanish at the next boot");

    res["objs"] = (int)objs.size();

    if (dry)
        return true;

    DLString forgottenDir = home_archive_root() + "/forgotten";
    DLString target = forgottenDir + "/" + DLString(plot) + "-" + file_stamp();

    if (!home_make_dir(forgottenDir) || ::rename(dir.c_str(), target.c_str()) != 0) {
        error = "write: cannot move " + dir + " to " + target;
        return false;
    }

    home_sync_dir(home_archive_root());

    if (!home_unreserve(plot))
        op_warning(ctx, "reserved.json not rewritten: plot " + DLString(plot) + " stays reserved until the next load");

    // Drop files of a room not in the world (a restore that failed its area
    // save, then a crash) would load into a new home on these vnums at boot.
    for (int v: r.rooms)
        if (!get_room_index(v))
            unlink_room_saves(v);

    // A tombstone until the next boot, as oedit delete leaves it, without its
    // stamp: a plot claimed on this vnum before then must not count it. The
    // rooms get no journal line: their removal was the archive's.
    std::set<AreaIndexData *> areas;
    for (int v: objs) {
        OBJ_INDEX_DATA *pObj = get_obj_index(v);
        const PlotKind *kind = plot_kind_of(pObj->props);

        SET_BIT(pObj->extra_flags, ITEM_DELETED);
        if (kind)
            pObj->props.removeMember(kind->key);
        if (pObj->area)
            areas.insert(pObj->area);
        op_journal(ctx, "obj", v, "delete", "home " + DLString(plot) + " forgotten");
    }

    // A journal line no area save follows holds olc-push off that area.
    DLString failed;
    if (!home_save_areas(areas, &failed))
        op_warning(ctx, "area " + failed + " did not save, the autosave retries");

    LogStream::sendNotice() << "homes: plot " << plot << " archive forgotten by " << ctx.ch->getName()
                            << ", moved to " << target << ", " << objs.size() << " object prototype(s) deleted"
                            << endl;
    res["changed"] = true;
    return true;
}

/*--------------------------------------------------------------------------
 * Public builds (OLC P7 item C): a commons plot from draft to public. Fenia
 * holds who may build and when; the gods give the verdict.
 *-------------------------------------------------------------------------*/

/** The first room of a commons plot, or 0 with error. */
static RoomIndexData *commons_plot_room(int plot, DLString &error)
{
    RoomIndexData *pPlot = plot > 0 ? get_room_index(plot) : 0;

    if (!pPlot || plot_stamp(pPlot->props) != plot || !plot_props(pPlot->props, plotKindCommons)) {
        error = "plot " + DLString(plot) + " is not a public build";
        return 0;
    }

    return pPlot;
}

/** 'commons submit' and 'commons return' {plot, dry}: every room and object
 *  of the plot from one of the states from (space separated) to state to.
 *  Submit: draft or returned to pending, the build frozen while the gods
 *  read it; the player profile submits its own. Return: pending back to
 *  returned, the builder may change it again; not for the player profile. */
static bool commons_state_op(OlcOpContext &ctx, const Json::Value &op, Json::Value &res, int &vnum,
                             DLString &error, const DLString &action, const DLString &from, const DLString &to)
{
    int plot;

    if (!op_number(ctx, op, "plot", plot, error))
        return false;

    vnum = plot;
    res["vnum"] = plot;

    if (ctx.policy == OLC_POLICY_PLAYER && (action != "submit" || !actor_owns(ctx, plot))) {
        error = action == "submit" ? "plot " + DLString(plot) + " is not yours to submit"
                                   : DLString("The player profile can't return a public build");
        return false;
    }

    RoomIndexData *pPlot = commons_plot_room(plot, error);
    if (!pPlot)
        return false;

    DLString state = plot_state(pPlot->props);
    bool known = false;
    for (auto &f: from.split(" "))
        if (state == f)
            known = true;

    if (!known) {
        error = "plot " + DLString(plot) + " is " + state + ": " + action + " takes a " + DLString(from).substitute(' ', '|')
                + " build";
        return false;
    }

    std::set<int> rooms, objs;
    plot_rooms(plot, rooms);
    plot_objs(plot, objs, true);

    res["plot"] = plot;
    res["state"] = to;
    res["from"] = state;
    res["rooms"] = (int)rooms.size();

    if (ctx.dryRun || op_bool(op, "dry"))
        return true;

    Json::Value fields(Json::objectValue);
    fields["state"] = to;
    commons_restamp(rooms, objs, fields, ctx.ch->getName(), OlcOps::policyName(ctx.policy), "api",
                    action + ": " + state + " -> " + to);
    res["changed"] = true;
    return true;
}

/** A door made a plain way: no door flags, no key, no door names, on the
 *  prototype and the instance. */
static void commons_plain_way(RoomIndexData *pRoom, int door)
{
    EXIT_DATA *sides[] = { pRoom->exit[door], pRoom->room ? pRoom->room->exit[door] : 0 };

    for (EXIT_DATA *e: sides) {
        if (!e)
            continue;

        e->exit_info_default = 0;
        e->exit_info = 0;
        e->key = 0;
        e->keyword.clearValues();
        e->short_descr.clearValues();
    }
}

/** 'commons approve' {plot, by, dry}, immortal and agent profiles: a pending
 *  public build opens to the street. Every exit that leaves the plot, and the
 *  far room's way back, loses its door flags, key and door names. Every room
 *  derives as a public place (commons_room_public). Every room and object
 *  takes state public, approver (by, else the actor) and approvedAt (the
 *  time, a string). The builder's name goes into the area's authors once.
 *  From here on the player fence answers "not yours" for the plot. Fenia
 *  checks the builder is still ready before it asks. */
static bool commons_approve(OlcOpContext &ctx, const Json::Value &op, Json::Value &res, int &vnum,
                            DLString &error)
{
    int plot;
    DLString by;

    if (ctx.policy == OLC_POLICY_PLAYER) {
        error = "The player profile can't approve a public build";
        return false;
    }

    if (!op_number(ctx, op, "plot", plot, error) || !op_string(op, "by", by, error))
        return false;

    vnum = plot;
    res["vnum"] = plot;

    RoomIndexData *pPlot = commons_plot_room(plot, error);
    if (!pPlot)
        return false;

    DLString state = plot_state(pPlot->props);
    if (state != "pending") {
        error = "plot " + DLString(plot) + " is " + state + ": approve takes a pending build";
        return false;
    }

    if (by.empty())
        by = ctx.ch->getName();

    std::set<int> rooms, objs;
    plot_rooms(plot, rooms);
    plot_objs(plot, objs, true);

    DLString builder = plot_owner_field(pPlot->props);
    AreaIndexData *pArea = pPlot->areaIndex;
    bool credit = !builder.empty() && !home_owner_is(pArea->authors, builder);

    res["plot"] = plot;
    res["state"] = "public";
    res["builder"] = builder;
    res["approver"] = by;
    res["rooms"] = (int)rooms.size();
    res["credited"] = credit;

    if (ctx.dryRun || op_bool(op, "dry"))
        return true;

    std::set<AreaIndexData *> areas;

    for (int r: rooms) {
        RoomIndexData *pRoom = get_room_index(r);

        for (int door = 0; door < DIR_SOMEWHERE; door++) {
            EXIT_DATA *pexit = pRoom->exit[door];
            if (!pexit || rooms.count(pexit->u1.vnum))
                continue;

            commons_plain_way(pRoom, door);
            op_journal(ctx, "room", r, dirs[door].name, "plain way: public build " + DLString(plot) + " approved");

            int rev = dirs[door].rev;
            RoomIndexData *pOut = get_room_index(pexit->u1.vnum);
            if (pOut && pOut->exit[rev] && pOut->exit[rev]->u1.vnum == r) {
                commons_plain_way(pOut, rev);
                OLCStateRoom::resolveInstance(pOut);
                areas.insert(pOut->areaIndex);
                op_journal(ctx, "room", pOut->vnum, dirs[rev].name,
                           "plain way: public build " + DLString(plot) + " approved");
            }
        }

        commons_room_public(pRoom);
        OLCStateRoom::resolveInstance(pRoom);
        areas.insert(pRoom->areaIndex);
        op_journal(ctx, "room", r, "commons", "derive public");
    }

    if (credit) {
        pArea->authors = pArea->authors.empty() ? builder : pArea->authors + ", " + builder;
        pArea->changed = true;
        areas.insert(pArea);
        op_journal(ctx, "area", pArea->vnum, "authors", "+ " + builder + ": public build " + DLString(plot));
    }

    Json::Value fields(Json::objectValue);
    fields["state"] = "public";
    fields["approver"] = by;
    fields["approvedAt"] = DLString((long)dreamland->getCurrentTime());
    commons_restamp(rooms, objs, fields, ctx.ch->getName(), OlcOps::policyName(ctx.policy), "api",
                    "approve: pending -> public by " + by);

    DLString failed;
    if (!home_save_areas(areas, &failed))
        op_warning(ctx, "area " + failed + " did not save, the autosave retries");

    LogStream::sendNotice() << "homes: public build " << plot << " of " << builder << " approved by " << by << endl;
    res["changed"] = true;
    return true;
}

static bool commons_op(OlcOpContext &ctx, const DLString &action, const Json::Value &op,
                       Json::Value &res, int &vnum, DLString &error)
{
    if (action == "claim")
        return plot_claim(ctx, plotKindCommons, op, res, vnum, error);

    if (action == "submit")
        return commons_state_op(ctx, op, res, vnum, error, action, "draft returned", "pending");

    if (action == "return")
        return commons_state_op(ctx, op, res, vnum, error, action, "pending", "returned");

    if (action == "approve")
        return commons_approve(ctx, op, res, vnum, error);

    error = "commons action must be claim, submit, return or approve";
    return false;
}

static bool home_op(OlcOpContext &ctx, const DLString &action, const Json::Value &op,
                    Json::Value &res, int &vnum, DLString &error)
{
    if (action == "claim")
        return plot_claim(ctx, plotKindHome, op, res, vnum, error);

    if (action == "get")
        return home_get(ctx, op, res, vnum, error);

    if (action == "transfer")
        return home_transfer_op(ctx, op, res, vnum, error);

    if (action == "archive")
        return home_archive(ctx, op, res, vnum, error);

    if (action == "restore")
        return home_restore(ctx, op, res, vnum, error);

    if (action == "archives")
        return home_archives(ctx, op, res, vnum, error);

    if (action == "forget")
        return home_forget(ctx, op, res, vnum, error);

    error = "home action must be claim, get, transfer, archive, restore, archives or forget";
    return false;
}

/*--------------------------------------------------------------------------
 * Player profile: a whitelist of subcommands on its own rooms and objects
 *-------------------------------------------------------------------------*/

/** 'rudesc' is desc in RU, 'uaname' name in UA, 'name' name in EN. */
static void split_lang(const DLString &cmd, DLString &base, DLString &lang)
{
    if (cmd.size() > 2 && (cmd.substr(0, 2) == "ru" || cmd.substr(0, 2) == "ua")) {
        lang = cmd.substr(0, 2);
        base = cmd.substr(2);
    }
    else {
        lang = "en";
        base = cmd;
    }
}

/** Player text: colours and {x only. No link of any kind: a help link's
 *  label goes out as typed lines when clicked, | and line breaks included. No
 *  web markup ({I), line break tag, bell or blink, no control bytes. */
static DLString player_text_refusal(const DLString &text)
{
    for (DLString::size_type i = 0; i < text.size(); i++) {
        unsigned char c = text[i];

        if ((c < 0x20 && c != '\n' && c != '\r' && c != '\t') || c == 0x7f)
            return "Control characters are not allowed in home text";

        if (c != '{')
            continue;

        if (i + 1 >= text.size())
            return "Home text may not end with {";

        char t = text[++i];
        if (t != 0 && strchr("bcgmrwyBCGMRWYDxX12{", t))
            continue;

        return DLString("Home text takes colours and {x only, not {") + t;
    }

    return DLString::emptyString;
}

/** The per-text checks the validators run after a batch (charset, mixed
 *  script, colour, length), run on the value before it is applied, so a dry
 *  run refuses what the real run would report. */
static DLString player_value_refusal(const DLString &kind, int vnum, const DLString &field,
                                     const DLString &lang, const DLString &text)
{
    // The cap counts what a reader sees; {{ shows one brace in two bytes.
    int bytes = olc_text_cap(kind, field) * 2 + 100;
    if ((int)text.size() > bytes)
        return field + " " + lang + ": " + DLString((int)text.size()) + " bytes, at most " + DLString(bytes);

    if (field != "desc") {
        DLString one = text;
        one.stripRightWhiteSpace();
        if (one.find_first_of("\r\n") != DLString::npos)
            return field + " " + lang + ": one line only";
    }

    OlcFindings findings;
    olc_validate_text(kind, vnum, field, lang, text, findings);

    for (auto &f: findings)
        if (f.severity != "info")
            return field + " " + lang + ": " + f.message;

    return DLString::emptyString;
}

/** An exit subcommand of the player profile: links, door names and texts,
 *  isdoor and closed, all between rooms of one home. */
static DLString player_exit_refusal(OlcOpContext &ctx, int vnum, int plot, int door,
                                    const OlcOpLine &line)
{
    DLString dname = dirs[door].name;
    DLString args = line.arguments;
    args.stripWhiteSpace();

    int target = exit_target(ctx, vnum, door);
    bool inside = target > 0 && room_plot(ctx, target) == plot;

    // The exit editor reads the whole line as door flags first when any
    // word of it is a flag name, a door name like "hidden door" included.
    bitstring_t toggle = exit_flags.bitstring(args);
    if (toggle != NO_FLAG) {
        DLString rest = args, w;
        while (!(w = rest.getOneArgument()).empty())
            if (w != "isdoor" && w != "closed")
                return dname + " " + args + ": the exit editor reads this line as door flags, only isdoor and closed are allowed";

        if (!inside)
            return dname + ": no exit inside the home";

        bitstring_t result = line.flagDelta ? line.flagWant : exit_flags_of(ctx, vnum, door) ^ toggle;
        if (IS_SET(result, EX_CLOSED) && !IS_SET(result, EX_ISDOOR))
            return dname + ": closed without isdoor is a wall nobody can open";

        if (ctx.dryRun)
            ctx.plannedExitFlags[std::make_pair(vnum, door)] = result;
        return DLString::emptyString;
    }

    DLString rest = args;
    DLString sub = rest.getOneArgument();
    rest.stripWhiteSpace();

    if (sub == "link") {
        if (!rest.isNumber())
            return "link takes a room vnum";

        int to = rest.toInt();
        if (to == vnum || room_plot(ctx, to) != plot)
            return "room " + rest + " is not another room of this home";

        // The editor's link checks the far side only and would overwrite
        // this one, the street door included.
        if (target != 0)
            return dname + " already has an exit: delete it first";

        int rev = dirs[door].rev;
        if (exit_target(ctx, to, rev) != 0)
            return "room " + rest + " already has an exit " + dirs[rev].name;

        if (ctx.dryRun) {
            plan_exit(ctx, vnum, door, to);
            plan_exit(ctx, to, rev, vnum);
        }
        return DLString::emptyString;
    }

    if (!inside)
        return dname + ": no exit inside the home";

    if (sub == "delete") {
        // Only a room the delete itself cuts off counts: one not linked yet
        // in this batch was not reachable before either.
        std::set<int> before, after;
        plot_reach(ctx, plot, 0, -1, before);
        plot_reach(ctx, plot, vnum, door, after);
        if (after.size() < before.size())
            return dname + " delete would cut a room of the home off";

        if (ctx.dryRun) {
            int rev = dirs[door].rev;
            if (exit_target(ctx, target, rev) == vnum)
                plan_exit(ctx, target, rev, 0);
            plan_exit(ctx, vnum, door, 0);
        }
        return DLString::emptyString;
    }

    DLString base, lang;
    split_lang(sub, base, lang);

    if (base == "name" || base == "short") {
        if (rest.empty())
            return sub + " takes the text";
        return player_value_refusal("room", vnum, base == "name" ? "keyword" : "short", lang, rest);
    }

    if (base == "desc") {
        if (rest != "paste")
            return sub + " takes paste and the text";
        return player_value_refusal("room", vnum, "desc", lang, line.text);
    }

    return "The player profile can't use " + dname + " " + sub
           + ": link, delete, door names and descriptions, isdoor and closed only";
}

/** An extra description add of the player profile within the cap; the dry
 *  run counts the keywords it adds. */
static DLString player_ed_refusal(OlcOpContext &ctx, const DLString &kind, int vnum,
                                  const DLString &keyword)
{
    const ExtraDescrList *eds = 0;

    if (kind == "room") {
        RoomIndexData *pRoom = get_room_index(vnum);
        eds = pRoom ? &pRoom->extraDescriptions : 0;
    }
    else {
        OBJ_INDEX_DATA *pObj = get_obj_index(vnum);
        eds = pObj ? &pObj->extraDescriptions : 0;
    }

    if (eds && eds->find(keyword))
        return DLString::emptyString;

    std::set<DLString> &added = ctx.plannedEds[std::make_pair(kind, vnum)];
    if (added.count(keyword))
        return DLString::emptyString;

    int count = (eds ? (int)eds->size() : 0) + (int)added.size();
    if (count >= HOME_EDS_MAX)
        return kind + " " + DLString(vnum) + " already has " + DLString(HOME_EDS_MAX) + " extra descriptions";

    if (ctx.dryRun)
        added.insert(keyword);
    return DLString::emptyString;
}

/** Why the player profile may not run this op on a room or object, or an
 *  empty string. Its rooms and objects are the ones of its own home. */
static DLString player_refusal(OlcOpContext &ctx, const DLString &kind, int vnum,
                               const DLString &action, const OlcOpLine &line)
{
    if (kind == "mob")
        return "The player profile has no mobs";

    int plot = kind == "room" ? room_plot(ctx, vnum) : obj_plot(ctx, vnum);
    if (!actor_owns(ctx, plot))
        return kind + " " + DLString(vnum) + " is not part of your home";

    if (action == "get")
        return DLString::emptyString;

    // A whole object: one no reset places and no door opens with.
    if (action == "delete" && line.cmdName.empty()) {
        if (kind != "obj")
            return "The player profile deletes objects, not rooms";

        OBJ_INDEX_DATA *pObj = get_obj_index(vnum);
        if (pObj && pObj->item_type == ITEM_KEY)
            return "The key of the home stays";

        if (obj_reset_count(ctx, vnum) > 0)
            return "obj " + DLString(vnum) + " is still placed by a reset: delete the reset first";

        if (ctx.dryRun)
            ctx.plannedObjPlot[vnum] = 0;
        return DLString::emptyString;
    }

    if (line.arguments.find_first_of("\r\n") != DLString::npos)
        return "A command line is one line: longer text goes in text with paste";

    DLString textError = player_text_refusal(line.arguments);
    if (textError.empty())
        textError = player_text_refusal(line.text);
    if (!textError.empty())
        return textError;

    const DLString &cmd = line.cmdName;
    DLString args = line.arguments;
    args.stripWhiteSpace();
    DLString rest = args;
    DLString first = rest.getOneArgument();
    rest.stripWhiteSpace();

    DLString base, lang;
    split_lang(cmd, base, lang);

    if (cmd == "show")
        return DLString::emptyString;

    if (base == "ed") {
        // The key leaves the house in a pocket, and an extra description on
        // a carried item answers 'look <word>' before the holder's own items.
        if (kind == "obj" && obj_type(ctx, vnum) == ITEM_KEY)
            return "The key of the home takes no extra descriptions";

        if ((first != "paste" && first != "delete") || rest.empty())
            return cmd + " takes paste or delete and a keyword";

        if (first == "delete")
            return DLString::emptyString;

        DLString e = player_value_refusal(kind, vnum, "keyword", lang, rest);
        if (e.empty())
            e = player_value_refusal(kind, vnum, "desc", lang, line.text);
        if (e.empty())
            e = player_ed_refusal(ctx, kind, vnum, rest);
        return e;
    }

    // Text fields take paste only: the editor reads any prefix of paste (or
    // of its Russian and Ukrainian words) as paste, copy, web or help.
    if (kind == "obj") {
        if (base == "name" || base == "short" || base == "long") {
            if (args != "paste")
                return cmd + " takes paste and the text";
            return player_value_refusal("obj", vnum, base, lang, line.text);
        }
        if (cmd == "gender" || cmd == "cases")
            return DLString::emptyString;
        return "The player profile can't use " + cmd + " on an object: names, short, long, ed, gender and cases only";
    }

    if (base == "name") {
        if (args != "paste")
            return cmd + " takes paste and the text";
        return player_value_refusal("room", vnum, "name", lang, line.text);
    }

    if (base == "desc" || base == "sound" || base == "smell") {
        if (args != "paste")
            return cmd + " takes paste and the text";
        return player_value_refusal("room", vnum, "desc", lang, line.text);
    }

    if (cmd == "sector")
        return home_sector_allowed(args) ? DLString::emptyString
                                         : DLString("sector must be inside, city, field, forest, hills or mountain");

    int door = olc_direction_index(cmd);
    if (door < 0)
        return "The player profile can't use " + cmd + " on a room: names, descriptions, ed, sector and exits inside the home only";

    return player_exit_refusal(ctx, vnum, plot, door, line);
}

/** A room's resets as this batch sees them: the prototype's, or the dry run's
 *  copy after its adds and deletes. */
static std::vector<OlcPlannedReset> real_resets(int room)
{
    std::vector<OlcPlannedReset> v;
    RoomIndexData *pRoom = get_room_index(room);

    if (pRoom)
        for (auto &r: pRoom->resets)
            v.push_back(OlcPlannedReset(r->command, r->arg1, r->arg3));

    return v;
}

static std::vector<OlcPlannedReset> room_resets(OlcOpContext &ctx, int room)
{
    auto p = ctx.plannedResets.find(room);
    if (p != ctx.plannedResets.end())
        return p->second;

    return real_resets(room);
}

/** Resets of a list that load or hold an object, as count_resets_of counts. */
static int resets_naming(const std::vector<OlcPlannedReset> &v, int obj)
{
    int n = 0;

    for (auto &r: v)
        if (r.command != 'M' && r.command != 'R' && (r.arg1 == obj || (r.command == 'P' && r.arg3 == obj)))
            n++;

    return n;
}

/** Resets anywhere that load or hold an object, the dry run's edits counted. */
static int obj_reset_count(OlcOpContext &ctx, int obj)
{
    int n = count_resets_of("obj", obj);

    for (auto &p: ctx.plannedResets)
        n += resets_naming(p.second, obj) - resets_naming(real_resets(p.first), obj);

    return n;
}

/** The player profile's resets: objects of its home other than the key into
 *  its rooms or containers, and deleting those. */
static DLString player_reset_refusal(OlcOpContext &ctx, const DLString &action, int vnum,
                                     const Json::Value &op, int mobVnum, int objVnum,
                                     const DLString &to, int container, int number, int after)
{
    int plot = room_plot(ctx, vnum);
    if (!actor_owns(ctx, plot))
        return "room " + DLString(vnum) + " is not part of your home";

    if (action == "get")
        return DLString::emptyString;

    std::vector<OlcPlannedReset> resets = room_resets(ctx, vnum);

    if (action == "add") {
        if (mobVnum > 0)
            return "The player profile places objects only";
        if (op.isMember("limit") || op.isMember("count"))
            return "limit and count stay at 1";
        if (obj_plot(ctx, objVnum) != plot)
            return "obj " + DLString(objVnum) + " is not part of this home";

        // A key on the floor at every repop is a free copy of the door key.
        OBJ_INDEX_DATA *pObj = get_obj_index(objVnum);
        if (pObj && pObj->item_type == ITEM_KEY)
            return "The key of the home is not placed by a reset";

        if ((int)resets.size() >= HOME_ROOM_RESETS_MAX)
            return "room " + DLString(vnum) + " already places " + DLString(HOME_ROOM_RESETS_MAX) + " things";

        OlcPlannedReset r('O', objVnum, 0);
        if (to == "inside") {
            if (obj_plot(ctx, container) != plot)
                return "container " + DLString(container) + " is not part of this home";
            if (obj_type(ctx, container) != ITEM_CONTAINER)
                return "obj " + DLString(container) + " is not a container";
            r = OlcPlannedReset('P', objVnum, container);
        }
        else if (to != "room")
            return "The player profile places objects in a room or inside a container";

        if (ctx.dryRun) {
            if (after < 0 || after >= (int)resets.size())
                resets.push_back(r);
            else
                resets.insert(resets.begin() + after, r);
            ctx.plannedResets[vnum] = resets;
        }
        return DLString::emptyString;
    }

    if (action == "delete") {
        if (number < 1 || number > (int)resets.size())
            return "room " + DLString(vnum) + " has no reset " + DLString(number);

        const OlcPlannedReset &r = resets[number - 1];
        if ((r.command != 'O' && r.command != 'P') || obj_plot(ctx, r.arg1) != plot)
            return "reset " + DLString(number) + " does not place an object of this home";

        if (ctx.dryRun) {
            resets.erase(resets.begin() + number - 1);
            ctx.plannedResets[vnum] = resets;
        }
        return DLString::emptyString;
    }

    return "The player profile adds and deletes resets only";
}

/** How many resets load this mob or object, for a delete warning. */
static int count_resets_of(const DLString &kind, int vnum)
{
    int cnt = 0;

    for (auto &r: roomIndexMap)
        for (auto &reset: r.second->resets) {
            if (kind == "mob" && reset->command == 'M' && reset->arg1 == vnum)
                cnt++;
            else if (kind == "obj" && reset->command != 'M' && reset->command != 'R'
                     && (reset->arg1 == vnum || (reset->command == 'P' && reset->arg3 == vnum)))
                cnt++;
        }

    return cnt;
}

static int count_quest_steps_on(const DLString &type, int vnum)
{
    DLString v(vnum);
    int cnt = 0;

    for (auto &q: areaQuests)
        for (auto &s: q.second->steps)
            if ((s->beginType == type && s->beginValue == v) || (s->endType == type && s->endValue == v))
                cnt++;

    return cnt;
}

/** delete with 'exit', 'eexit' or 'ed': the editor's own delete subcommand. */
static bool op_delete_part(const DLString &kind, const Json::Value &op, OlcOpLine &line, DLString &error)
{
    DLString exitDir, eexit, ed;

    if (!op_string(op, "exit", exitDir, error) || !op_string(op, "eexit", eexit, error)
        || !op_string(op, "ed", ed, error))
        return false;

    int parts = !exitDir.empty() + !eexit.empty() + !ed.empty();
    if (parts > 1) {
        error = "delete takes one of exit, eexit, ed";
        return false;
    }

    if (!exitDir.empty()) {
        if (kind != "room") {
            error = "exit is for rooms";
            return false;
        }

        if (!olc_is_direction(exitDir)) {
            error = "exit must be north, east, south, west, up or down";
            return false;
        }

        // 'delete' takes the exit away on both sides, 'unlink' on this side only.
        line.cmdName = exitDir;
        line.requiredName = exitDir;
        line.arguments = op_bool(op, "unlink") ? "unlink" : "delete";
        return true;
    }

    if (!eexit.empty()) {
        if (kind != "room") {
            error = "eexit is for rooms";
            return false;
        }
        line.cmdName = line.requiredName = "eexit";
        line.arguments = "delete " + eexit;
        return true;
    }

    if (!ed.empty()) {
        if (kind == "mob") {
            error = "mobiles have no extra descriptions";
            return false;
        }
        line.cmdName = line.requiredName = "ed";
        line.arguments = "delete " + ed;
        return true;
    }

    return true;
}

static bool op_delete(OlcOpContext &ctx, const DLString &kind, int vnum, const Json::Value &op,
                      Json::Value &res, DLString &error)
{
    std::string::size_type mark = capture_mark(ctx);

    if (kind == "room") {
        if (!OLCState::can_edit(ctx.ch, vnum)) {
            error = "You can't build in room " + DLString(vnum);
            return false;
        }

        RoomIndexData *pRoom = get_room_index(vnum);
        error = OLCStateRoom::deleteRefusal(pRoom);
        if (!error.empty())
            return false;

        int steps = count_quest_steps_on("room", vnum);
        if (steps > 0)
            op_warning(ctx, "room " + DLString(vnum) + " is a target of " + DLString(steps) + " area quest step(s)");

        if ((pRoom->room && pRoom->room->wrapper) || !pRoom->behaviors.empty() || pRoom->behavior)
            op_warning(ctx, "room " + DLString(vnum) + " has Fenia triggers or behaviors: scripts that name it lose it");

        if (ctx.dryRun)
            return true;

        OLCStateRoom::unregisterRoom(pRoom);
        op_journal(ctx, kind, vnum, "delete", "");
        res["changed"] = true;
        return true;
    }

    int resets = count_resets_of(kind, vnum);
    if (resets > 0)
        op_warning(ctx, kind + " " + DLString(vnum) + " is still loaded by " + DLString(resets) + " reset(s)");

    int steps = count_quest_steps_on(kind, vnum);
    if (steps > 0)
        op_warning(ctx, kind + " " + DLString(vnum) + " is a target of " + DLString(steps) + " area quest step(s)");

    if (ctx.dryRun)
        return true;

    DLString arg(vnum);
    bool ok;
    if (kind == "mob")
        ok = OLCStateMobile::markDeleted(ctx.ch, arg.c_str()) != 0;
    else
        ok = OLCStateObject::markDeleted(ctx.ch, arg.c_str()) != 0;

    if (ok)
        op_journal(ctx, kind, vnum, "delete", "");

    return direct_result(ctx, ok, mark, res, error);
}

/** Whitespace runs as one space, no space at the ends: the editors may add
 *  a newline or keep the model's spacing, the comparison should not care. */
static DLString ws_norm(const DLString &s)
{
    DLString out;
    bool space = false;

    for (char c: s) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            space = !out.empty();
            continue;
        }
        if (space)
            out += ' ';
        space = false;
        out += c;
    }
    return out;
}

static bool material_unset(const DLString &material)
{
    DLString m = ws_norm(material);
    return m.empty() || m == "none" || m == "unknown";
}

/** The language text field a set line writes ("short", "rudesc", ...), or 0. */
static XMLMultiString *text_field_of(const DLString &kind, int vnum, const DLString &cmdName, lang_t &lang)
{
    DLString base = cmdName;
    lang = EN;
    if (base.size() > 2 && (base.substr(0, 2) == "ru" || base.substr(0, 2) == "ua")
        && is_text_field(base.substr(2)))
    {
        lang = base.substr(0, 2) == "ru" ? RU : UA;
        base = base.substr(2);
    }

    if (kind == "room") {
        RoomIndexData *pRoom = get_room_index(vnum);
        if (base == "name")
            return &pRoom->name;
        if (base == "desc")
            return &pRoom->description;
    }
    else if (kind == "mob") {
        MOB_INDEX_DATA *pMob = get_mob_index(vnum);
        if (base == "name")
            return &pMob->keyword;
        if (base == "short")
            return &pMob->short_descr;
        if (base == "long")
            return &pMob->long_descr;
        if (base == "desc")
            return &pMob->description;
    }
    else if (kind == "obj") {
        OBJ_INDEX_DATA *pObj = get_obj_index(vnum);
        if (base == "name")
            return &pObj->keyword;
        if (base == "short")
            return &pObj->short_descr;
        // oedit 'long' is the ground line, kept in the description field.
        if (base == "long")
            return &pObj->description;
    }
    return 0;
}

static ExtraDescrList *ed_list_of(const DLString &kind, int vnum)
{
    if (kind == "room")
        return &get_room_index(vnum)->extraDescriptions;
    if (kind == "obj")
        return &get_obj_index(vnum)->extraDescriptions;
    return 0;
}

/**
 * 'ifEmpty' and 'ifEquals': the AI worker's guard against writing over a
 * builder, checked on the game thread in the same call as the write.
 *  ifEmpty  set <text field>: refused unless that field is empty in that language.
 *           set material: refused unless the material is unset (none/unknown).
 *           cmd [ru|ua]ed paste <kw>: refused when the prototype has another
 *           extra description, or <kw> already has text in that language. One
 *           AI extra description lands as three pastes of the same keyword.
 *  ifEquals set <text field> or material: refused unless it holds this value
 *           (whitespace aside). delete ed: an {en, ru, ua} object, refused
 *           unless the extra description holds exactly that.
 * The prototype exists here: prototype_op checked the index first.
 */
static bool guard_refusal(const DLString &kind, int vnum, const DLString &action,
                          const Json::Value &op, const OlcOpLine &line, DLString &error)
{
    bool ifEmpty = op_bool(op, "ifEmpty");
    bool ifEquals = op.isMember("ifEquals");

    if (!ifEmpty && !ifEquals)
        return true;

    if (ifEmpty && ifEquals) {
        error = "ifEmpty and ifEquals do not go together";
        return false;
    }

    if (kind != "room" && kind != "mob" && kind != "obj") {
        error = "ifEmpty and ifEquals are for rooms, mobs and objects";
        return false;
    }

    if (action == "set" && line.cmdName == "material" && kind == "obj") {
        const DLString &material = get_obj_index(vnum)->material;
        if (ifEmpty && !material_unset(material)) {
            error = "material is already set";
            return false;
        }
        if (ifEquals) {
            DLString want;
            if (!op_string(op, "ifEquals", want, error))
                return false;
            if (ws_norm(material) != ws_norm(want)) {
                error = "material changed since";
                return false;
            }
        }
        return true;
    }

    if (action == "set") {
        lang_t lang;
        XMLMultiString *field = text_field_of(kind, vnum, line.cmdName, lang);
        if (!field) {
            error = "ifEmpty and ifEquals are not for field " + line.cmdName;
            return false;
        }

        DLString current = ws_norm(field->get(lang));
        if (ifEmpty && !current.empty()) {
            error = line.cmdName + " is not empty";
            return false;
        }
        if (ifEquals) {
            DLString want;
            if (!op_string(op, "ifEquals", want, error))
                return false;
            if (current != ws_norm(want)) {
                error = line.cmdName + " changed since";
                return false;
            }
        }
        return true;
    }

    ExtraDescrList *eds = ed_list_of(kind, vnum);

    if (action == "cmd" && ifEmpty && eds
        && (line.cmdName == "ed" || line.cmdName == "rued" || line.cmdName == "uaed"))
    {
        DLString args = line.arguments;
        DLString sub = args.getOneArgument();
        args.stripWhiteSpace();
        if (sub != "paste" || args.empty()) {
            error = "ifEmpty takes only '" + line.cmdName + " paste <keyword>'";
            return false;
        }

        lang_t lang = line.cmdName == "ed" ? EN : (line.cmdName == "rued" ? RU : UA);
        for (auto &ed: *eds) {
            if (ed->keyword != args) {
                error = "the prototype has an extra description already";
                return false;
            }
            if (!ws_norm(ed->description.get(lang)).empty()) {
                error = "extra description " + args + " is not empty";
                return false;
            }
        }
        return true;
    }

    if (action == "delete" && ifEquals && eds) {
        DLString keyword;
        if (!op_string(op, "ed", keyword, error))
            return false;

        const Json::Value &want = op["ifEquals"];
        ExtraDescription *ed = keyword.empty() ? 0 : eds->find(keyword);
        if (!ed || !want.isObject()) {
            error = "ifEquals on a delete takes an ed and an {en, ru, ua} object";
            return false;
        }

        static const lang_t edLangs[] = { EN, RU, UA };
        static const char *edLangNames[] = { "en", "ru", "ua" };
        for (int i = 0; i < 3; i++) {
            DLString text;
            if (want.isMember(edLangNames[i])) {
                if (!want[edLangNames[i]].isString() || !OlcOps::toKoi(want[edLangNames[i]].asString(), text, error)) {
                    error = DLString("ifEquals.") + edLangNames[i] + ": " + (error.empty() ? DLString("not a string") : error);
                    return false;
                }
            }
            if (ws_norm(ed->description.get(edLangs[i])) != ws_norm(text)) {
                error = "extra description " + keyword + " changed since";
                return false;
            }
        }
        return true;
    }

    error = "ifEmpty and ifEquals are for a set of a text field or material, an ed paste, or an ed delete";
    return false;
}

static bool prototype_op(OlcOpContext &ctx, const DLString &kind, const DLString &action,
                         int vnum, const Json::Value &op, Json::Value &res, DLString &error)
{
    // 'unlessOpen' asks the same of any op: the AI worker writes a mob or
    // object only when no editor holds a copy its 'done' would commit over.
    // A player's edit under an open editor would be undone by its 'done'.
    if ((action == "put" || action == "delete" || op_bool(op, "unlessOpen")
         || (ctx.policy == OLC_POLICY_PLAYER && action != "get"))
        && !editor_refusal(kind, vnum, error))
        return false;

    if (action == "put")
        return op_put(ctx, kind, vnum, op, res, error);

    OlcOpLine line;
    bool part = false;

    if (action == "delete") {
        if (!op_delete_part(kind, op, line, error))
            return false;
        part = !line.cmdName.empty();
    }
    else if (action == "cmd" || action == "set") {
        if (!op_line(ctx, op, action, line, error))
            return false;
        if (kind == "room" && !exit_flag_delta(ctx, vnum, line, error))
            return false;
    }

    if (ctx.policy == OLC_POLICY_PLAYER) {
        error = player_refusal(ctx, kind, vnum, action, line);
        if (!error.empty())
            return false;
    }

    // Ops on a vnum this dry run would create: no prototype to run on yet, but
    // the line refusals the real run applies hold already.
    if (is_planned(ctx, kind, vnum)) {
        if (!line.cmdName.empty())
            error = olc_servlet_refusal(line.cmdName, line.arguments, line.hasText);
        if (error.empty())
            exit_flag_delta_done(ctx, vnum, line, res);
        return error.empty();
    }

    if (!index_exists(kind, vnum)) {
        error = kind + " vnum " + DLString(vnum) + " not found";
        return false;
    }

    if (action != "get" && !guard_refusal(kind, vnum, action, op, line, error))
        return false;

    if (action == "get") {
        Json::Value extra(Json::objectValue);
        extra["vnum"] = vnum;

        if (kind == "room") {
            RoomIndexData *pRoom = get_room_index(vnum);
            extra["area"] = pRoom->areaIndex->vnum;
            // Phase 0 answered a room get with xml, and older dl_redit
            // clients read only that: json is opt-in via fields or format.
            const char *defaultFormat = op.isMember("fields") ? "json" : "xml";
            return get_result(ctx, op, room_node(pRoom), extra, res, error, defaultFormat);
        }

        if (kind == "mob") {
            MOB_INDEX_DATA *pMob = get_mob_index(vnum);
            if (pMob->area)
                extra["area"] = pMob->area->vnum;
            return get_result(ctx, op, mob_node(pMob), extra, res, error);
        }

        OBJ_INDEX_DATA *pObj = get_obj_index(vnum);
        if (pObj->area)
            extra["area"] = pObj->area->vnum;
        return get_result(ctx, op, obj_node(pObj), extra, res, error);
    }

    if (action == "delete" && !part)
        return op_delete(ctx, kind, vnum, op, res, error);

    if (exit_flag_delta_done(ctx, vnum, line, res))
        return true;

    if (kind == "room") {
        RoomIndexData *pRoom = get_room_index(vnum);
        Room *room = get_room_instance(vnum);
        if (!room) {
            error = "Room vnum " + DLString(vnum) + " has no instance";
            return false;
        }

        // Room subcommands edit the prototype of the room the actor stands in.
        ctx.ch->in_room = room;

        OLCStateRoom::Pointer sr(NEW);
        sr->room.setValue(vnum);
        // No original room: a throwing subcommand's detach returns early
        // instead of moving the actor.
        sr->originalRoom.setValue(0);
        if (ctx.policy == OLC_POLICY_PLAYER)
            sr->fenceRoom = vnum;
        if (!run_on_state(sr, ctx, line, pRoom->behaviors, res, error))
            return false;

        // A sector change moves indoors; nothing a player types moves the rest.
        if (ctx.policy == OLC_POLICY_PLAYER && !ctx.dryRun && home_room_derive(pRoom)) {
            op_journal(ctx, "room", vnum, "home", "derive");
            res["changed"] = true;
        }
        return true;
    }

    Room *limbo = get_room_instance(ROOM_VNUM_LIMBO);
    if (!limbo) {
        error = "Limbo room instance not found";
        return false;
    }
    ctx.ch->in_room = limbo;

    if (kind == "mob") {
        MOB_INDEX_DATA *pMob = get_mob_index(vnum);
        if (!pMob->area) {
            error = "Mobile vnum " + DLString(vnum) + " has no area";
            return false;
        }

        cases_snapshot(ctx, kind, vnum);
        OLCStateMobile::Pointer state(NEW, pMob);
        return run_on_state(state, ctx, line, pMob->behaviors, res, error);
    }

    OBJ_INDEX_DATA *pObj = get_obj_index(vnum);
    if (!pObj->area) {
        error = "Object vnum " + DLString(vnum) + " has no area";
        return false;
    }

    cases_snapshot(ctx, kind, vnum);
    OLCStateObject::Pointer state(NEW, pObj);
    return run_on_state(state, ctx, line, pObj->behaviors, res, error);
}

/*--------------------------------------------------------------------------
 * Resets, addressed by room vnum
 *-------------------------------------------------------------------------*/

static bool reset_op(OlcOpContext &ctx, const DLString &action, int vnum, const Json::Value &op,
                     Json::Value &res, DLString &error)
{
    if (action == "get") {
        if (ctx.policy == OLC_POLICY_PLAYER
            && !(error = player_reset_refusal(ctx, action, vnum, op, 0, 0, "", 0, 0, -1)).empty())
            return false;

        if (is_planned(ctx, "room", vnum))
            return true;

        RoomIndexData *pRoom = get_room_index(vnum);
        if (!pRoom) {
            error = "Room vnum " + DLString(vnum) + " not found";
            return false;
        }

        XMLRoom xr;
        xr.init(pRoom);
        Json::Value fields(Json::arrayValue);
        fields.append("resets");
        Json::Value getOp = op;
        if (!getOp.isMember("fields"))
            getOp["fields"] = fields;

        Json::Value extra(Json::objectValue);
        extra["vnum"] = vnum;
        return get_result(ctx, getOp, to_node(xr, "room"), extra, res, error);
    }

    int number = 0, after = -1;
    DLString journalCmd, journalArgs;

    if (action == "delete" || action == "set") {
        if (!op_number(ctx, op, "number", number, error))
            return false;
    }

    if (action == "add" && !op_number_or(ctx, op, "after", after, -1, error, 0))
        return false;

    int mobVnum = 0, objVnum = 0, maxArea = 1, maxRoom = 1, container = 0, limit = 1, count = 1;
    DLString to = "room", field, value;

    if (action == "add") {
        bool hasMob = op.isMember("mob"), hasObj = op.isMember("obj");

        if (hasMob == hasObj) {
            error = "add takes mob or obj";
            return false;
        }

        if (hasMob) {
            if (!op_number(ctx, op, "mob", mobVnum, error)
                || !op_number_or(ctx, op, "max", maxArea, 1, error)
                || !op_number_or(ctx, op, "maxRoom", maxRoom, 1, error))
                return false;

            if (!get_mob_index(mobVnum) && !is_planned(ctx, "mob", mobVnum)) {
                error = "mob " + DLString(mobVnum) + " not found";
                return false;
            }

            journalCmd = "add mob";
            journalArgs = DLString(mobVnum) + " " + DLString(maxArea) + " " + DLString(maxRoom);
        } else {
            if (!op_number(ctx, op, "obj", objVnum, error) || !op_string(op, "to", to, error))
                return false;

            if (!get_obj_index(objVnum) && !is_planned(ctx, "obj", objVnum)) {
                error = "obj " + DLString(objVnum) + " not found";
                return false;
            }

            if (to == "inside") {
                // limit 0 = no limit, as in the reset loop.
                if (!op_number(ctx, op, "container", container, error)
                    || !op_number_or(ctx, op, "limit", limit, 1, error, 0)
                    || !op_number_or(ctx, op, "count", count, 1, error))
                    return false;

                OBJ_INDEX_DATA *pContainer = get_obj_index(container);
                if (!pContainer && !is_planned(ctx, "obj", container)) {
                    error = "container " + DLString(container) + " not found";
                    return false;
                }
                if (pContainer && pContainer->item_type != ITEM_CONTAINER) {
                    error = "obj " + DLString(container) + " is not a container";
                    return false;
                }
            }
            else if (to != "room" && !wearlocationManager->findExisting(to)) {
                error = "unknown wearloc '" + to + "', see olchelp wearloc";
                return false;
            }

            journalCmd = "add obj";
            journalArgs = DLString(objVnum) + " " + to;
        }
    }
    else if (action == "set") {
        if (!op_string(op, "field", field, error) || !op_string(op, "value", value, error))
            return false;

        if (field != "flag" && field != "rand" && field != "tier" && field != "wearloc") {
            error = "field must be flag, rand, tier or wearloc";
            return false;
        }

        if (value.empty()) {
            error = "value is required for action set";
            return false;
        }

        if (field == "tier" && !value.isNumber()) {
            error = "tier must be a number";
            return false;
        }

        if (field == "wearloc" && !wearlocationManager->findExisting(value)) {
            error = "unknown wearloc '" + value + "', see olchelp wearloc";
            return false;
        }

        journalCmd = DLString(number) + " " + field;
        journalArgs = value;
    }
    else if (action == "delete") {
        journalCmd = DLString(number) + " delete";
    }
    else if (action == "randomize") {
        journalCmd = "randomize exits";
    }
    else {
        error = "reset action must be get, add, set, delete or randomize";
        return false;
    }

    if (ctx.policy == OLC_POLICY_PLAYER) {
        error = player_reset_refusal(ctx, action, vnum, op, mobVnum, objVnum, to, container, number, after);
        if (!error.empty())
            return false;
    }

    if (is_planned(ctx, "room", vnum))
        return true;

    RoomIndexData *pRoom = get_room_index(vnum);
    if (!pRoom || !pRoom->room) {
        error = "Room vnum " + DLString(vnum) + " not found";
        return false;
    }

    if (!OLCState::can_edit(ctx.ch, vnum)) {
        error = "You can't build in room " + DLString(vnum);
        return false;
    }

    // A player dry run checked the number on its own copy of the list.
    if (!(ctx.policy == OLC_POLICY_PLAYER && ctx.dryRun) && number > (int)pRoom->resets.size()) {
        error = "Room " + DLString(vnum) + " has " + DLString((int)pRoom->resets.size()) + " reset(s)";
        return false;
    }

    if (ctx.dryRun)
        return true;

    // The reset handlers answer the room the actor stands in.
    ctx.ch->in_room = pRoom->room;

    std::string::size_type mark = capture_mark(ctx);
    bool ok;

    if (action == "add" && mobVnum > 0)
        ok = reset_add_mob(ctx.ch, pRoom, after, mobVnum, maxArea, maxRoom);
    else if (action == "add" && to == "room")
        ok = reset_add_obj_room(ctx.ch, pRoom, after, objVnum);
    else if (action == "add" && to == "inside")
        ok = reset_add_obj_inside(ctx.ch, pRoom, after, objVnum, container, limit, count);
    else if (action == "add")
        ok = reset_add_obj_wear(ctx.ch, pRoom, after, objVnum, to);
    else if (action == "delete")
        ok = reset_delete(ctx.ch, pRoom, number);
    else if (action == "randomize")
        ok = reset_randomize_exits(ctx.ch, pRoom);
    else if (field == "flag")
        ok = reset_toggle_flags(ctx.ch, pRoom, number, value);
    else if (field == "rand")
        ok = reset_set_rand(ctx.ch, pRoom, number, value);
    else if (field == "tier")
        ok = reset_set_tier(ctx.ch, pRoom, number, value.toInt());
    else
        ok = reset_set_wearloc(ctx.ch, pRoom, number, value);

    if (ok)
        op_journal(ctx, "reset", vnum, journalCmd, journalArgs);

    return direct_result(ctx, ok, mark, res, error);
}

/*--------------------------------------------------------------------------
 * Area header
 *-------------------------------------------------------------------------*/

/** The whole <areadata> onto the existing header through the aedit state,
 *  the fields XMLAreaHeader::compat reads at boot. The file name stays. */
static bool area_put(OlcOpContext &ctx, AreaIndexData *pArea, const Json::Value &op,
                     Json::Value &res, DLString &error)
{
    XMLDocument::Pointer doc;
    XMLNode::Pointer node = parse_xml(op, doc, error);
    if (!node)
        return false;

    XMLAreaHeader header;
    header.fromXML(node);

    OLCStateArea::Pointer state(NEW, pArea);
    state->name = header.name;
    if (!header.credits.empty())
        state->name[LANG_EN] = header.credits;
    state->altname = header.altname;
    state->authors.setValue(header.authors.getValue());
    state->translator.setValue(header.translator.getValue());
    state->speedwalk = header.speedwalk;
    state->resetMessage = header.resetMessage;
    state->preposition = header.preposition;
    state->security = header.security.getValue();
    state->min_vnum = header.vnumLow.getValue();
    state->max_vnum = header.vnumHigh.getValue();
    state->low_range = header.levelLow.getValue();
    state->high_range = header.levelHigh.getValue();
    state->area_flag.setValue(header.flags.getValue());
    // Applied below and only when it differs: commit would rebuild the
    // behavior from its string and drop its runtime state on every put.
    state->behavior.setValue(DLString::emptyString);

    int lower = state->min_vnum.getValue(), upper = state->max_vnum.getValue();
    if (!state->checkOverlap(lower, upper)) {
        error = "Vnums " + DLString(lower) + "-" + DLString(upper) + " overlap another area";
        return false;
    }

    DLString refusal = state->commitRefusal();
    if (!refusal.empty()) {
        error = refusal;
        return false;
    }

    if (ctx.dryRun)
        return true;

    XMLAreaHeader current;
    current.init(pArea);
    XMLNode::Pointer behavior = header.behavior.getNode();
    bool behaviorChanged = !olc_same_xml(current.behavior.getNode(), behavior);

    state->commit();

    if (behaviorChanged) {
        if (pArea->behavior)
            pArea->behavior->unsetArea();
        pArea->behavior.clear();

        if (behavior) {
            pArea->behavior.fromXML(behavior);
            if (pArea->behavior)
                pArea->behavior->setArea(pArea);
        }
    }

    op_journal(ctx, "area", pArea->vnum, "put", "replace");
    res["changed"] = true;
    return true;
}

bool save_xmlarea(struct area_file *af, Character *ch);
void save_xmlarea_list();

/** A name of a new area: required ones non-empty, one line, first letter up. */
static bool area_create_name(const Json::Value &names, const char *lang, bool required,
                             DLString &out, DLString &error)
{
    if (names.isMember(lang) && !names[lang].isString()) {
        error = DLString("name.") + lang + " must be a string";
        return false;
    }

    if (!op_string(names, lang, out, error)) {
        error = "name." + error;
        return false;
    }

    out.stripWhiteSpace();

    if (out.empty() && required) {
        error = DLString("name.") + lang + " is required";
        return false;
    }

    for (unsigned char c: out)
        if (c < 0x20 || c == 0x7f) {
            error = DLString("name.") + lang + " is one line with no control characters";
            return false;
        }

    if (!out.empty())
        out.upperFirstCharacter();

    return true;
}

/** 'area create': a new area file with a vnum range no area or prototype
 *  uses, its names, flags and levels. What aedit create + file + vnums +
 *  done does in game; the area help is made at commit, named after the RU
 *  name. A real create writes the area list and the new file at once: the
 *  autosave writes changed areas but never the list. */
static bool area_create(OlcOpContext &ctx, const Json::Value &op, Json::Value &res, int &vnum,
                        DLString &error)
{
    DLString file, ref, flagNames, en, ru, ua;
    int lower, upper, low = 0, high = 0;

    if (!op_string(op, "file", file, error) || !op_string(op, "ref", ref, error)
        || !op_string(op, "flags", flagNames, error)
        || !op_number(ctx, op, "min", lower, error) || !op_number(ctx, op, "max", upper, error))
        return false;

    if (file.empty() || file.size() > 60) {
        error = "file is required: 1-60 lowercase letters, digits or _, no extension";
        return false;
    }

    for (auto c: file)
        if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '_') {
            error = "file takes lowercase letters, digits and _ only";
            return false;
        }

    if (upper < lower || upper - lower + 1 > 9999 || upper > 1000000) {
        error = "min-max takes 1 to 9999 vnums, max at most 1000000";
        return false;
    }

    const Json::Value &names = op["name"];
    if (!names.isObject()) {
        error = "name {en, ru, ua} is required, en and ru at least";
        return false;
    }

    if (!area_create_name(names, "en", true, en, error) || !area_create_name(names, "ru", true, ru, error)
        || !area_create_name(names, "ua", false, ua, error))
        return false;

    bitstring_t flags = 0;
    flagNames.stripWhiteSpace();
    if (!flagNames.empty()) {
        if (flagNames.find_first_of("'\"") != DLString::npos) {
            error = "flags takes area flag names separated by spaces, no quotes";
            return false;
        }

        DLString rest = flagNames, w;
        while (!(w = rest.getOneArgument()).empty())
            if (area_flags.bitstring(w) == NO_FLAG) {
                error = "flags: no area flag " + w;
                return false;
            }

        flags = area_flags.bitstring(flagNames);
        if (flags == NO_FLAG) {
            error = "flags: no area flag in '" + flagNames + "'";
            return false;
        }
    }

    if (op.isMember("levels")) {
        const Json::Value &lv = op["levels"];
        if (!lv.isArray() || lv.size() != 2 || !lv[0].isInt() || !lv[1].isInt()
            || lv[0].asInt() < 0 || lv[0].asInt() > lv[1].asInt() || lv[1].asInt() > MAX_LEVEL)
        {
            error = "levels is [low, high], 0 <= low <= high <= " + DLString(MAX_LEVEL);
            return false;
        }
        low = lv[0].asInt();
        high = lv[1].asInt();
    }

    if (!ref.empty() && ctx.refs.count(ref)) {
        error = "ref '" + ref + "' is already used in this batch";
        return false;
    }

    DLString fileName = file + ".are";

    for (area_file *f = area_file_list; f; f = f->next)
        if (f->file_name == fileName) {
            error = "An area already saves into " + fileName;
            return false;
        }

    // A file no area loads (left from an old area) would be overwritten.
    if (DLFile(dreamland->getAreaDir(), fileName, ".xml").exist()) {
        error = fileName + ".xml is on disk though no area loads it (an orphan, maybe an earlier "
                "create whose list line was lost): add it back to the area list or remove it first";
        return false;
    }

    for (auto &pArea: areaIndexes)
        if (lower <= pArea->max_vnum && pArea->min_vnum <= upper) {
            error = "vnums " + DLString(lower) + "-" + DLString(upper) + " overlap area "
                    + DLString(pArea->vnum) + " (" + DLString(pArea->min_vnum) + "-"
                    + DLString(pArea->max_vnum) + ")";
            return false;
        }

    for (int v = lower; v <= upper; v++)
        if (get_room_index(v) || get_mob_index(v) || get_obj_index(v)) {
            error = "vnum " + DLString(v) + " already has a prototype";
            return false;
        }

    for (auto &p: ctx.plannedAreas)
        if (p.first == fileName || (lower <= p.second.second && p.second.first <= upper)) {
            error = "An earlier create in this batch takes " + p.first + " or these vnums";
            return false;
        }

    if (ctx.dryRun) {
        vnum = top_area + ctx.plannedAreas.size();
        ctx.plannedAreas[fileName] = std::make_pair(lower, upper);
        ctx.planned["area"].insert(vnum);
        res["vnum"] = vnum;
        if (!ref.empty())
            ctx.refs[ref] = vnum;
        return true;
    }

    // A null original takes the next area vnum.
    OLCStateArea::Pointer state(NEW, (AreaIndexData *)NULL);
    state->file_name = fileName;
    state->min_vnum = lower;
    state->max_vnum = upper;
    state->low_range = low;
    state->high_range = high;
    state->area_flag.setValue(flags);
    state->name[EN] = en;
    state->name[RU] = ru;
    state->name[UA] = ua;
    state->commit();
    vnum = state->vnum;

    res["vnum"] = vnum;
    res["file"] = fileName;
    res["changed"] = true;
    if (!ref.empty())
        ctx.refs[ref] = vnum;

    op_journal(ctx, "area", vnum, "create", fileName + " " + DLString(lower) + "-" + DLString(upper));

    AreaIndexData *pArea = AreaUtils::getByVnum(vnum);
    if (!pArea) {
        error = "area " + DLString(vnum) + " was not registered";
        return false;
    }

    if (!pArea->helps.empty())
        res["help"] = pArea->helps.front()->getID();

    // The file before the list: a list line naming a missing file stops the boot.
    if (!save_xmlarea(pArea->area_file, 0)) {
        error = "area " + DLString(vnum) + " is made, but " + fileName
                + ".xml did not save and the area list was left alone: fix the disk, then asave";
        return false;
    }
    save_xmlarea_list();

    return true;
}

static bool area_op(OlcOpContext &ctx, const DLString &action, int vnum, const Json::Value &op,
                    Json::Value &res, DLString &error)
{
    if (action != "get" && action != "cmd" && action != "set" && action != "put") {
        error = "area action must be get, create, cmd, set or put";
        return false;
    }

    OlcOpLine line;
    if (action != "get" && action != "put" && !op_line(ctx, op, action, line, error))
        return false;

    // An area this dry run would create has no header to edit yet: create
    // takes names, flags and levels, the rest goes in a batch of its own.
    if (is_planned(ctx, "area", vnum)) {
        error = "area " + DLString(vnum) + " is made by this batch: a dry run can't edit it, "
                "create the area in a batch of its own first";
        return false;
    }

    AreaIndexData *pArea = AreaUtils::getByVnum(vnum);
    if (!pArea) {
        error = "Area vnum " + DLString(vnum) + " not found";
        return false;
    }

    if (!OLCState::can_edit(ctx.ch, pArea)) {
        error = "You can't build in area " + DLString(vnum);
        return false;
    }

    if (action == "get") {
        XMLAreaHeader header;
        header.init(pArea);

        Json::Value extra(Json::objectValue);
        extra["vnum"] = vnum;
        extra["file"] = pArea->area_file->file_name;
        extra["changed"] = pArea->changed;
        Json::Value quests(Json::arrayValue);
        for (auto &q: pArea->quests)
            quests.append(q->vnum.getValue());
        extra["quests"] = quests;
        return get_result(ctx, op, to_node(header, "areadata"), extra, res, error);
    }

    if (action == "put")
        return editor_refusal("area", vnum, error) && area_put(ctx, pArea, op, res, error);

    Room *limbo = get_room_instance(ROOM_VNUM_LIMBO);
    if (!limbo) {
        error = "Limbo room instance not found";
        return false;
    }
    ctx.ch->in_room = limbo;

    OLCStateArea::Pointer state(NEW, pArea);
    CommandBase::Pointer cmd = state->findCommand(ctx.ch, line.cmdName);
    bool repop = cmd && cmd->getName() == "reset";

    if (!run_on_state(state, ctx, line, GlobalBitvector(), res, error, false,
                      [state]() { return state->commitRefusal(); }))
        return false;

    // A repop edits nothing, so the state never journals it.
    if (repop && !ctx.dryRun)
        op_journal(ctx, "area", vnum, "reset", "");

    return true;
}

/*--------------------------------------------------------------------------
 * Area quests
 *-------------------------------------------------------------------------*/

static bool quest_create(OlcOpContext &ctx, const Json::Value &op, Json::Value &res,
                         int &vnum, DLString &error)
{
    DLString arg, ref;
    AreaIndexData *pArea;

    if (!op_create_arg(ctx, op, arg, pArea, error) || !op_string(op, "ref", ref, error))
        return false;

    if (!ref.empty() && ctx.refs.count(ref)) {
        error = "ref '" + ref + "' is already used in this batch";
        return false;
    }

    if (!pArea) {
        if (ctx.dryRun)
            for (auto &p: ctx.plannedAreas)
                if (arg.toInt() >= p.second.first && arg.toInt() <= p.second.second) {
                    error = "Quest vnum " + arg + " is in area " + p.first + ", made by this batch: a dry run "
                            "can't place anything in it, create the area in a batch of its own first";
                    return false;
                }

        pArea = OLCState::get_vnum_area(arg.toInt());
        if (!pArea) {
            error = "Quest vnum " + arg + " is in no area";
            return false;
        }
        if (!OLCState::can_edit(ctx.ch, pArea)) {
            error = "You can't build in area " + DLString(pArea->vnum);
            return false;
        }
    }

    std::set<int> &planned = ctx.planned["quest"];

    if (ctx.dryRun) {
        if (arg == "next") {
            vnum = OLCStateArea::nextQuestVnum(pArea, &planned);
            if (vnum < 0) {
                error = "No free quest vnum left in area " + DLString(pArea->vnum);
                return false;
            }
        } else {
            vnum = arg.toInt();
            if (areaQuests.find(vnum) != areaQuests.end() || planned.count(vnum)) {
                error = "Quest " + DLString(vnum) + " already exists";
                return false;
            }
        }

        planned.insert(vnum);
    } else {
        std::string::size_type mark = capture_mark(ctx);
        AreaQuest *q = OLCStateArea::questCreate(ctx.ch, pArea, arg == "next" ? DLString::emptyString : arg);

        if (!direct_result(ctx, q != 0, mark, res, error))
            return false;

        vnum = q->vnum.getValue();
        op_journal(ctx, "quest", vnum, "create", arg);
        ctx.quests.insert(vnum);
    }

    res["vnum"] = vnum;
    if (!ref.empty())
        ctx.refs[ref] = vnum;
    return true;
}

static bool step_end_lines(OlcOpContext &ctx, const Json::Value &op, const char *which,
                           const DLString &stepArg, std::vector<OlcOpLine> &lines, DLString &error)
{
    if (!op.isMember(which))
        return true;

    const Json::Value &part = op[which];
    if (!part.isObject()) {
        error = DLString(which) + " must be an object {type, vnum, trigger}";
        return false;
    }

    DLString type, trigger;
    int target = 0;

    if (!op_string(part, "type", type, error) || !op_string(part, "trigger", trigger, error))
        return false;

    if (part.isMember("vnum") && !op_number(ctx, part, "vnum", target, error))
        return false;

    DLString prefix = "step " + stepArg + " " + which + " ";
    OlcOpLine line;
    line.cmdName = line.requiredName = "step";

    // Type first: changing it drops the old trigger, which the editor then
    // checks the new trigger name against.
    if (!type.empty()) {
        line.arguments = stepArg + " " + which + " type " + type;
        lines.push_back(line);
    }
    if (target > 0) {
        line.arguments = stepArg + " " + which + " vnum " + DLString(target);
        lines.push_back(line);
    }
    if (!trigger.empty()) {
        line.arguments = stepArg + " " + which + " trig " + trigger;
        lines.push_back(line);
    }

    return true;
}

/** One step's edits as qedit 'step' lines. "step": "add" appends a step first. */
static bool step_lines(OlcOpContext &ctx, const Json::Value &op, const DLString &stepArg,
                       std::vector<OlcOpLine> &lines, DLString &error)
{
    OlcOpLine line;
    line.cmdName = line.requiredName = "step";

    if (op_bool(op, "delete")) {
        line.arguments = stepArg + " del";
        lines.push_back(line);
        return true;
    }

    if (!step_end_lines(ctx, op, "begin", stepArg, lines, error)
        || !step_end_lines(ctx, op, "end", stepArg, lines, error))
        return false;

    if (op.isMember("info")) {
        const Json::Value &info = op["info"];
        if (!info.isObject()) {
            error = "info must be an object {en, ru, ua}";
            return false;
        }

        static const char *langs[] = { "en", "ru", "ua", 0 };
        for (int i = 0; langs[i]; i++) {
            if (!info.isMember(langs[i]))
                continue;

            OlcOpLine paste = line;
            if (!op_string(info, langs[i], paste.text, error))
                return false;
            paste.arguments = stepArg + " " + langs[i] + " paste";
            paste.hasText = true;
            lines.push_back(paste);
        }
    }

    static const char *rewards[] = { "qp", "gold", "exp", "item", 0 };
    for (int i = 0; rewards[i]; i++) {
        if (!op.isMember(rewards[i]))
            continue;

        int amount;
        if (!op_number(ctx, op, rewards[i], amount, error, 0))
            return false;
        line.arguments = stepArg + " " + rewards[i] + " " + DLString(amount);
        lines.push_back(line);
    }

    return true;
}

static bool quest_step(OlcOpContext &ctx, AreaQuest *q, int vnum, const Json::Value &op,
                       Json::Value &res, DLString &error)
{
    DLString stepArg;
    bool add = op["step"].isString() && op["step"].asString() == "add";

    if (!add) {
        int step;
        if (!op_number(ctx, op, "step", step, error, 0))
            return false;
        if (q && step >= (int)q->steps.size()) {
            error = "Quest " + DLString(vnum) + " has " + DLString((int)q->steps.size()) + " step(s), counted from 0";
            return false;
        }
        stepArg = DLString(step);
    }

    // Lines are built against the final step number; for an added step that
    // is only known after 'step add' runs.
    std::vector<OlcOpLine> lines;
    if (!step_lines(ctx, op, add ? DLString("0") : stepArg, lines, error))
        return false;

    if (!q)
        return true;

    OLCStateAreaQuest::Pointer state(NEW, q);

    if (add) {
        OlcOpLine addLine;
        addLine.cmdName = addLine.requiredName = "step";
        addLine.arguments = "add";
        if (!run_on_state(state, ctx, addLine, GlobalBitvector(), res, error, false))
            return false;

        if (ctx.dryRun)
            return true;

        // From here on the quest has changed, even if a later line fails.
        ctx.quests.insert(vnum);
        stepArg = DLString((int)q->steps.size() - 1);
        lines.clear();
        if (!step_lines(ctx, op, stepArg, lines, error))
            return false;
    }

    res["step"] = stepArg.toInt();

    for (auto &line: lines) {
        OLCStateAreaQuest::Pointer s(NEW, q);
        bool ok = run_on_state(s, ctx, line, GlobalBitvector(), res, error, false);
        // Earlier lines of this op stay applied: check the pairing either way.
        if (!ctx.dryRun && s->lastChanged)
            ctx.quests.insert(vnum);
        if (!ok)
            return false;
    }

    return true;
}

/** The whole <quest> node onto quest vnum, created when it doesn't exist.
 *  An existing AreaQuest object stays: its Fenia wrapper hangs on it. */
static bool quest_put(OlcOpContext &ctx, int vnum, const Json::Value &op,
                      Json::Value &res, DLString &error)
{
    XMLDocument::Pointer doc;
    XMLNode::Pointer node = parse_xml(op, doc, error);
    if (!node)
        return false;

    AreaQuest::Pointer fresh(NEW);
    fresh->fromXML(node);

    AreaQuest *q = 0;
    auto qi = areaQuests.find(vnum);
    if (qi != areaQuests.end())
        q = qi->second;

    AreaIndexData *pArea = 0;
    if (q)
        pArea = q->pAreaIndex;
    else {
        if (!op_area(ctx, op, pArea, error))
            return false;
        if (!pArea)
            pArea = OLCState::get_vnum_area(vnum);
    }

    if (!pArea) {
        error = "Quest vnum " + DLString(vnum) + " is in no area";
        return false;
    }

    if (!OLCState::can_edit(ctx.ch, pArea)) {
        error = "You can't build in area " + DLString(pArea->vnum);
        return false;
    }

    if (!q && (vnum < pArea->min_vnum || vnum > pArea->max_vnum)) {
        error = "Quest vnum " + DLString(vnum) + " is outside the vnums of area " + DLString(pArea->vnum);
        return false;
    }

    if (ctx.dryRun) {
        if (!q)
            ctx.planned["quest"].insert(vnum);
        return true;
    }

    bool exists = q != 0;
    if (!q) {
        std::string::size_type mark = capture_mark(ctx);
        q = OLCStateArea::questCreate(ctx.ch, pArea, DLString(vnum));
        if (!q) {
            error = captured(ctx, mark);
            if (error.empty())
                error = "Refused";
            return false;
        }
    }

    q->title = fresh->title;
    q->description = fresh->description;
    q->minLevel = fresh->minLevel;
    q->maxLevel = fresh->maxLevel;
    q->limitPerLife = fresh->limitPerLife;
    q->oncePerDay = fresh->oncePerDay;
    q->steps = fresh->steps;
    q->flags = fresh->flags;
    q->prereq = fresh->prereq;
    q->align = fresh->align;
    q->hometowns = fresh->hometowns;
    q->classes = fresh->classes;
    q->lootVnums = fresh->lootVnums;

    pArea->changed = true;
    ctx.quests.insert(vnum);
    op_journal(ctx, "quest", vnum, "put", exists ? "replace" : "new");
    res["changed"] = true;
    return true;
}

static bool quest_op(OlcOpContext &ctx, const DLString &action, const Json::Value &op,
                     Json::Value &res, int &vnum, DLString &error)
{
    if (action == "create")
        return quest_create(ctx, op, res, vnum, error);

    if (!op_number(ctx, op, "vnum", vnum, error))
        return false;
    res["vnum"] = vnum;

    if ((action == "put" || action == "delete") && !editor_refusal("quest", vnum, error))
        return false;

    if (action == "put")
        return quest_put(ctx, vnum, op, res, error);

    if (action != "get" && action != "cmd" && action != "set" && action != "step" && action != "delete") {
        error = "quest action must be get, create, cmd, set, step, put or delete";
        return false;
    }

    OlcOpLine line;
    if ((action == "cmd" || action == "set") && !op_line(ctx, op, action, line, error))
        return false;

    AreaQuest *q = 0;
    auto qi = areaQuests.find(vnum);
    if (qi != areaQuests.end())
        q = qi->second;

    if (!q && !is_planned(ctx, "quest", vnum)) {
        error = "Quest vnum " + DLString(vnum) + " not found";
        return false;
    }

    if (q && !OLCState::can_edit(ctx.ch, q->pAreaIndex)) {
        error = "You can't build in area " + DLString(q->pAreaIndex->vnum);
        return false;
    }

    if (action == "step")
        return quest_step(ctx, q, vnum, op, res, error);

    if (!q)
        return true;

    if (action == "get") {
        Json::Value extra(Json::objectValue);
        extra["vnum"] = vnum;
        extra["area"] = q->pAreaIndex->vnum;
        return get_result(ctx, op, to_node(*q, "quest"), extra, res, error);
    }

    if (action == "delete") {
        op_warning(ctx, "the Fenia handlers of quest " + DLString(vnum)
                        + " stay: annul them first, 'cs search " + DLString(vnum) + "'");
        if (ctx.dryRun)
            return true;

        std::string::size_type mark = capture_mark(ctx);
        bool ok = OLCStateArea::questDelete(ctx.ch, q->pAreaIndex, DLString(vnum));
        if (ok)
            op_journal(ctx, "quest", vnum, "delete", "");
        return direct_result(ctx, ok, mark, res, error);
    }

    Room *limbo = get_room_instance(ROOM_VNUM_LIMBO);
    if (!limbo) {
        error = "Limbo room instance not found";
        return false;
    }
    ctx.ch->in_room = limbo;

    OLCStateAreaQuest::Pointer state(NEW, q);
    if (!run_on_state(state, ctx, line, GlobalBitvector(), res, error, false))
        return false;

    ctx.quests.insert(vnum);
    return true;
}

/** Steps of a quest this batch touched that break the pairing rule. */
static void quest_pairing_warnings(OlcOpContext &ctx)
{
    for (int vnum: ctx.quests) {
        auto qi = areaQuests.find(vnum);
        if (qi == areaQuests.end())
            continue;

        AreaQuest *q = qi->second;

        for (int s = 0; s + 1 < (int)q->steps.size(); s++) {
            int pairing = qedit_step_pairing(q, s);
            auto &step = q->steps[s];
            auto &next = q->steps[s + 1];
            DLString where = "quest " + DLString(vnum) + " step " + DLString(s) + " -> " + DLString(s + 1);

            if (pairing & STEP_PAIR_TARGET)
                ctx.warnings->append(where + ": ends on " + step->endType + " " + step->endValue
                                     + ", the next step begins on " + next->beginType + " " + next->beginValue);

            if (pairing & STEP_PAIR_TRIGGER)
                ctx.warnings->append(where + ": ends with " + step->endTrigger
                                     + ", the next step begins with " + next->beginTrigger
                                     + " (an onX end pairs with a postX begin)");
        }
    }
}

/*--------------------------------------------------------------------------
 * Validators (olcvalidate.h)
 *-------------------------------------------------------------------------*/

/** 'validate': names a prototype, or an area for all of its prototypes, for the
 *  validator chain at the end of the batch. Reads only: no journal line. */
static bool validate_op(OlcOpContext &ctx, const DLString &kind, const Json::Value &op,
                        Json::Value &res, int &vnum, DLString &error)
{
    if (kind != "room" && kind != "mob" && kind != "obj" && kind != "area") {
        error = "validate is for room, mob, obj and area";
        return false;
    }

    if (!op_number(ctx, op, "vnum", vnum, error, kind == "area" ? 0 : 1))
        return false;

    res["vnum"] = vnum;

    bool exists = kind == "area" ? AreaUtils::getByVnum(vnum) != 0 : index_exists(kind, vnum);
    if (!exists) {
        error = kind + " " + DLString(vnum) + " not found";
        return false;
    }

    ctx.validate.insert(std::make_pair(kind, vnum));
    res["changed"] = false;
    return true;
}

static int severity_rank(const DLString &severity)
{
    if (severity == "error")
        return 0;
    if (severity == "warning")
        return 1;
    return 2;
}

/** Runs the chain on every prototype the batch changed and every one a
 *  'validate' op named, applies the profile and fills findingsSummary, and
 *  findings[]: what 'validate' named always, the rest of an edit batch only
 *  with verbose or strict (legacy prototypes carry a backlog of warnings that
 *  would ride along with every typo fix). Returns the number of errors. */
static int run_validators(OlcOpContext &ctx, const std::set<std::pair<DLString, int> > &changed,
                          bool strict, Json::Value &result)
{
    std::set<std::pair<DLString, int> > targets = ctx.validate;
    targets.insert(changed.begin(), changed.end());

    OlcFindings findings;
    std::set<int> areasDone;

    for (auto &t: targets) {
        const DLString &kind = t.first;
        int vnum = t.second;
        size_t from = findings.size();

        // A deleted prototype is gone or a tombstone: nothing to check.
        if (kind == "room" && vnum > 0)
            olc_validate_room(get_room_index(vnum), findings);
        else if (kind == "mob" && vnum > 0)
            olc_validate_mob(get_mob_index(vnum), findings);
        else if (kind == "obj" && vnum > 0)
            olc_validate_obj(get_obj_index(vnum), findings);
        else if (kind == "area" && vnum >= 0 && areasDone.insert(vnum).second) {
            AreaIndexData *pArea = AreaUtils::getByVnum(vnum);
            if (ctx.validate.count(t))
                olc_validate_area_all(pArea, findings);
            else
                olc_validate_area(pArea, findings);
        }

        if (ctx.validate.count(t))
            for (size_t k = from; k < findings.size(); k++)
                findings[k].audit = true;
    }

    // The profile decides what a finding means: a strict agent batch refuses on
    // any warning, everyone else is told. The player profile takes no strict:
    // validators run after the edits and roll nothing back, so it checks each
    // text value before applying it (player_value_refusal).
    bool hard = strict && ctx.policy == OLC_POLICY_AGENT;
    int errors = 0;

    for (auto &f: findings) {
        if (hard && f.severity == "warning")
            f.severity = "error";
        if (f.severity == "error")
            errors++;
    }

    std::stable_sort(findings.begin(), findings.end(),
                     [](const OlcFinding &a, const OlcFinding &b) {
                         return severity_rank(a.severity) < severity_rank(b.severity);
                     });

    // Terse by default: info only with verbose, and a cap on the list. The
    // summary always counts everything.
    const size_t cap = ctx.verbose ? 2000 : 200;
    Json::Value &list = result["findings"];
    Json::Value &summary = result["findingsSummary"];
    list = Json::Value(Json::arrayValue);
    summary = Json::Value(Json::objectValue);
    int hidden = 0;

    for (auto &f: findings) {
        DLString key = f.severity + " " + f.check;
        summary[key] = summary.isMember(key) ? summary[key].asInt() + 1 : 1;

        if ((f.severity == "info" && !ctx.verbose) || list.size() >= cap
            || (!f.audit && !ctx.verbose && !strict))
        {
            hidden++;
            continue;
        }

        Json::Value j;
        j["severity"] = f.severity;
        j["check"] = f.check;
        j["kind"] = f.kind;
        j["vnum"] = f.vnum;
        if (!f.field.empty())
            j["field"] = f.field;
        if (!f.lang.empty())
            j["lang"] = f.lang;
        j["message"] = f.message;
        list.append(j);
    }

    if (hidden > 0)
        result["findingsHidden"] = hidden;

    return errors;
}

/*--------------------------------------------------------------------------
 * Area helps, by help id
 *-------------------------------------------------------------------------*/

/** The article under id when it is an area help, else 0 with the reason. */
static AreaHelp * area_help(int id, DLString &error)
{
    HelpArticle::Pointer article = helpManager->getArticle(id);
    if (article.isEmpty())
        return 0;

    AreaHelp *help = dynamic_cast<AreaHelp *>(article.getPointer());
    if (!help || !help->areafile || !help->areafile->area)
        error = "Help " + DLString(id) + " is not an area help";
    return help;
}

static bool help_op(OlcOpContext &ctx, const DLString &action, int id, const Json::Value &op,
                    Json::Value &res, DLString &error)
{
    if (action != "get" && action != "put" && action != "delete") {
        error = "help action must be get, put or delete";
        return false;
    }

    if ((action == "put" || action == "delete") && !editor_refusal("help", id, error))
        return false;

    AreaHelp *help = area_help(id, error);
    if (!error.empty())
        return false;

    AreaIndexData *pArea = help ? help->areafile->area : 0;
    AreaIndexData *opArea;
    if (!op_area(ctx, op, opArea, error))
        return false;

    if (pArea && opArea && pArea != opArea) {
        error = "Help " + DLString(id) + " belongs to area " + DLString(pArea->vnum);
        return false;
    }

    if (!pArea && action == "put" && is_planned(ctx, "help", id))
        return true;

    if (!pArea && action != "put") {
        error = "Help " + DLString(id) + " not found";
        return false;
    }

    if (!pArea && !opArea) {
        error = "A new help needs 'area': the area vnum whose file keeps it";
        return false;
    }

    if (!pArea)
        pArea = opArea;

    if (!OLCState::can_edit(ctx.ch, pArea)) {
        error = "You can't build in area " + DLString(pArea->vnum);
        return false;
    }

    if (action == "get") {
        XMLAreaHelp xh;
        xh.init(help);
        Json::Value extra(Json::objectValue);
        extra["id"] = id;
        extra["area"] = pArea->vnum;
        return get_result(ctx, op, to_node(xh, "help"), extra, res, error);
    }

    if (action == "delete") {
        if (ctx.dryRun)
            return true;

        HelpArticle::Pointer article = helpManager->getArticle(id);
        helpManager->unregistrate(article);
        for (auto h = pArea->helps.begin(); h != pArea->helps.end(); h++)
            if (h->getPointer() == help) {
                pArea->helps.erase(h);
                break;
            }

        pArea->changed = true;
        help_save_ids();
        op_journal(ctx, "help", id, "delete", "");
        res["changed"] = true;
        return true;
    }

    XMLDocument::Pointer doc;
    XMLNode::Pointer node = parse_xml(op, doc, error);
    if (!node)
        return false;

    XMLAreaHelp xh;
    xh.fromXML(node);
    // The op's id wins over whatever the XML says.
    xh.id = id;

    if (ctx.dryRun) {
        if (!help)
            ctx.planned["help"].insert(id);
        return true;
    }

    if (help) {
        // In place: re-registering the id would throw "Duplicate help ID".
        OLCStateHelp::Pointer state(NEW, help);
        state->keyword = xh.keyword;
        state->title = xh.title;
        state->extra = xh.extra;
        state->text = xh.text;
        state->level = xh.level;
        state->labels.setValue(xh.labels);
        state->seeAlso.setValue(HelpArticle::seeAlsoToString(xh.seeAlso));
        state->seeAlsoEdited = true;
        state->commit();
        // Self-help detection reads the keywords.
        help->setAreaIndex(pArea);
    } else {
        AreaHelp::Pointer fresh = xh.compat();
        fresh->setAreaIndex(pArea);
        helpManager->registrate(fresh);
        pArea->helps.push_back(XMLPersistent<HelpArticle>(fresh.getPointer()));
        help_save_ids();
    }

    pArea->changed = true;
    op_journal(ctx, "help", id, "put", help ? "replace" : "new");
    res["changed"] = true;
    return true;
}

/*--------------------------------------------------------------------------
 * Dispatch
 *-------------------------------------------------------------------------*/

static bool apply_one(OlcOpContext &ctx, const Json::Value &op, Json::Value &res,
                      DLString &kind, int &vnum, DLString &error)
{
    if (!op.isObject()) {
        error = "op must be an object";
        return false;
    }

    DLString action;
    if (!op_string(op, "kind", kind, error) || !op_string(op, "action", action, error))
        return false;

    if (action.empty())
        action = "cmd";

    res["kind"] = kind;

    bool prototype = kind == "room" || kind == "mob" || kind == "obj";

    // The player profile: its own plot's rooms, objects and resets, a claim
    // of a home or a public build, and its build's submit. The checks per op
    // live with each kind.
    if (ctx.policy == OLC_POLICY_PLAYER) {
        if (kind != "room" && kind != "obj" && kind != "reset" && kind != "home" && kind != "commons") {
            error = "The player profile works on the rooms, objects and resets of its own home";
            return false;
        }
        if (action == "validate" || action == "put") {
            error = "The player profile can't " + action + " prototypes";
            return false;
        }
        if (kind == "room" && action == "delete" && !op.isMember("exit") && !op.isMember("ed")) {
            error = "The player profile deletes exits and extra descriptions of rooms, not rooms";
            return false;
        }
    }

    if (action == "validate")
        return validate_op(ctx, kind, op, res, vnum, error);

    if (kind == "home")
        return home_op(ctx, action, op, res, vnum, error);

    if (kind == "commons")
        return commons_op(ctx, action, op, res, vnum, error);

    if (kind == "quest")
        return quest_op(ctx, action, op, res, vnum, error);

    if (kind == "help") {
        if (!op_number(ctx, op, "vnum", vnum, error))
            return false;
        res["vnum"] = vnum;
        return help_op(ctx, action, vnum, op, res, error);
    }

    if (!prototype && kind != "area" && kind != "reset") {
        error = "kind must be room, mob, obj, reset, area, quest, help, home or commons";
        return false;
    }

    if (prototype && action == "create") {
        if (!op_create(ctx, kind, op, res, vnum, error))
            return false;
        return true;
    }

    if (prototype && action != "get" && action != "cmd" && action != "set"
        && action != "delete" && action != "put")
    {
        error = kind + " action must be get, create, cmd, set, delete, put or validate";
        return false;
    }

    if (kind == "area" && action == "create")
        return area_create(ctx, op, res, vnum, error);

    if (!op_number(ctx, op, "vnum", vnum, error, kind == "area" ? 0 : 1))
        return false;

    res["vnum"] = vnum;

    if (kind == "area")
        return area_op(ctx, action, vnum, op, res, error);

    if (kind == "reset")
        return reset_op(ctx, action, vnum, op, res, error);

    return prototype_op(ctx, kind, action, vnum, op, res, error);
}

Json::Value OlcOps::apply(PCharacter *actor, const Json::Value &ops,
                          OlcPolicy policy, bool dryRun, bool verbose, bool save, bool strict)
{
    Json::Value result;
    result["ok"] = true;
    result["dryRun"] = dryRun;
    result["profile"] = policyName(policy);
    result["strict"] = strict;
    result["changed"] = Json::Value(Json::arrayValue);
    result["errors"] = Json::Value(Json::arrayValue);
    // Op-level notes (quest step pairing...); the validators answer in findings.
    result["warnings"] = Json::Value(Json::arrayValue);
    result["results"] = Json::Value(Json::arrayValue);
    result["skipped"] = 0;

    if (!ops.isArray() || ops.empty()) {
        Json::Value err;
        err["op"] = -1;
        err["error"] = "ops must be a non-empty array";
        result["errors"].append(err);
        result["ok"] = false;
        return result;
    }

    if (policy == OLC_POLICY_PLAYER && strict) {
        Json::Value err;
        err["op"] = -1;
        err["error"] = "The player profile takes no strict: each text value is checked before it is applied";
        result["errors"].append(err);
        result["ok"] = false;
        return result;
    }

    OlcOpContext ctx;
    ctx.ch = actor;
    ctx.capture = actor->desc
        ? dynamic_cast<CaptureBufferHandler *>(actor->desc->buffer_handler.getPointer()) : 0;
    ctx.policy = policy;
    ctx.dryRun = dryRun;
    ctx.verbose = verbose;
    ctx.opIndex = 0;
    ctx.warnings = &result["warnings"];

    for (auto &op: ops)
        if (op.isObject() && op["kind"] == "room" && op["action"] == "put" && op["vnum"].isInt())
            ctx.batchRooms.insert(op["vnum"].asInt());

    // Before any op runs: a real run's deletes and creates change the counts
    // the growth caps compare against. A plot named by ref is claimed here.
    for (auto &op: ops) {
        DLString ignored;
        int plot;
        if (op.isObject() && op["action"] == "create" && op.isMember("plot")
            && op_number(ctx, op, "plot", plot, ignored))
            plot_start(ctx, plot);
    }

    std::set<std::pair<DLString, int> > changed;
    // The last op on each prototype: the case proposal goes into its output.
    std::map<std::pair<DLString, int>, Json::Value::ArrayIndex> lastResult;
    Json::Value::ArrayIndex i;

    for (i = 0; i < ops.size(); i++) {
        const Json::Value &op = ops[i];
        Json::Value res;
        DLString kind, error;
        int vnum = 0;

        res["op"] = (int)i;
        ctx.opIndex = (int)i;

        bool ok;
        // One bad op (an out of range number, a throwing handler) must not
        // lose the report of the ops already committed before it.
        try {
            ok = apply_one(ctx, op, res, kind, vnum, error);
        } catch (const std::exception &e) {
            ok = false;
            error = DLString("Internal error: ") + e.what();
        }
        res["ok"] = ok;
        result["results"].append(res);
        if (kind == "mob" || kind == "obj")
            lastResult[std::make_pair(kind, vnum)] = result["results"].size() - 1;

        // A reset edit changes its room; a quest step, its quest; a home
        // or commons op, its plot room.
        DLString changedKind = kind == "reset" || kind == "home" || kind == "commons" ? DLString("room") : kind;

        if (res.isMember("changed") && res["changed"].asBool()
            && changed.insert(std::make_pair(changedKind, vnum)).second)
        {
            Json::Value c;
            c["kind"] = changedKind;
            c["vnum"] = vnum;
            result["changed"].append(c);
        }

        if (ok)
            continue;

        Json::Value err;
        err["op"] = (int)i;
        err["error"] = error;
        result["errors"].append(err);
        result["ok"] = false;

        if (!op_bool(op, "continueOnError")) {
            i++;
            break;
        }
    }

    result["skipped"] = (int)(ops.size() - i);

    // Exits to rooms the batch created after the room that leads to them get
    // resolved now. An exit to a batch room whose put failed or never ran
    // would save as target -1: it is removed and reported instead.
    if (!dryRun)
        for (int vnum: ctx.putRooms) {
            RoomIndexData *pRoom = get_room_index(vnum);
            if (!pRoom)
                continue;

            StringList dropped = OLCStateRoom::dropDanglingExits(pRoom);
            if (!dropped.empty()) {
                DLString what = dropped.join(", ");
                Json::Value err;
                err["op"] = -1;
                err["error"] = "Room " + DLString(vnum) + ": removed " + what
                               + ": the batch did not create the target room";
                result["errors"].append(err);
                result["ok"] = false;
                olc_journal(actor->getName(), policyName(policy), "api", "room", vnum, "delete", "exits " + what);
            }

            OLCStateRoom::resolveInstance(pRoom);
        }

    if (!dryRun)
        quest_pairing_warnings(ctx);

    // A proposal for the shorts the batch's subcommands typed as a bare
    // nominative, once, with the sex, number and gender the batch ended with.
    // Nothing is written: a 'cases ok' op applies it.
    if (!dryRun)
        for (auto &b: ctx.casesBefore) {
            const std::pair<DLString, int> &key = b.first;
            DLString report;

            if (key.first == "mob") {
                MOB_INDEX_DATA *pMob = get_mob_index(key.second);
                if (!pMob)
                    continue;
                olc_cases_propose(pMob->short_descr, &b.second,
                                  olc_cases_gender_mob(pMob->sex, pMob->gram_number == Grammar::Number::PLURAL),
                                  true, report);
            }
            else {
                OBJ_INDEX_DATA *pObj = get_obj_index(key.second);
                if (!pObj)
                    continue;
                olc_cases_propose(pObj->short_descr, &b.second,
                                  olc_cases_gender_obj(pObj->gram_gender), false, report);
            }

            auto last = lastResult.find(key);
            if (!report.empty() && last != lastResult.end()) {
                Json::Value &r = result["results"][last->second];
                DLString shown = r.isMember("output") ? DLString(r["output"].asString()) : DLString();
                if (!shown.empty() && shown.at(shown.size() - 1) != '\n')
                    shown += "\n";
                r["output"] = shown + report.colourStrip();
            }
        }

    // A dry run changed nothing: only what 'validate' ops named is checked.
    int validationErrors = run_validators(ctx, dryRun ? std::set<std::pair<DLString, int> >() : changed,
                                          strict, result);

    if (validationErrors > 0) {
        Json::Value err;
        err["op"] = -1;
        err["error"] = DLString(validationErrors) + " validator error(s), see findings"
                       + (save && !dryRun ? ": save skipped; no rollback, the edits stay applied and the autosave still writes them" : "");
        result["errors"].append(err);
        result["ok"] = false;
    }

    // Say so explicitly when a requested save did not run.
    if (save && !dryRun && validationErrors > 0)
        result["saved"] = Json::Value(Json::arrayValue);

    if (save && !dryRun && validationErrors == 0 && !result["changed"].empty()) {
        std::list<AreaIndexData *> saved;
        int failed = save_changed_areas(actor, saved);

        result["saved"] = Json::Value(Json::arrayValue);
        for (auto &pArea: saved)
            result["saved"].append(pArea->area_file->file_name);

        if (failed > 0) {
            Json::Value err;
            err["op"] = -1;
            err["error"] = "asave changed: " + DLString(failed) + " area(s) failed to save";
            result["errors"].append(err);
            result["ok"] = false;
        }
    }

    return result;
}
