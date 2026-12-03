#ifndef __OLCOPS_H__
#define __OLCOPS_H__

#include "jsoncpp/json/json.h"
#include "dlstring.h"

class PCharacter;

/** Who an op batch runs for; it decides what a validator finding means
 *  (olcvalidate.h): immortal = warning, agent = warning or error with strict.
 *  player is refused until phase 5 brings its field whitelist. */
enum OlcPolicy {
    OLC_POLICY_IMMORTAL,
    OLC_POLICY_AGENT,
    OLC_POLICY_PLAYER
};

/**
 * Typed, non-interactive OLC operations over the existing editors.
 *
 * An op is a JSON object (strings UTF-8). Kinds and actions:
 *   room | mob | obj, by "vnum":
 *     get     compact JSON in "data" (the area save serializer's fields),
 *             "fields": [...] picks top-level keys; "format": "xml" gives "xml".
 *             A room answers "xml" unless "fields" or "format": "json" is given
 *     create  "vnum": <n> or "next" with "area": <area vnum>; "ref": "name"
 *             lets later ops say "$name" for the new vnum
 *     set     "field" + "value" [+ "lang" en|ru|ua]: a text field (name,
 *             short, long, desc, sound, smell, message, speedwalk, preposition,
 *             title, also as rudesc, uaname...) goes through paste, "clear": true
 *             empties it; any other field runs as "<field> <value>"
 *     cmd     one editor subcommand line in "cmd" (+ "text" for a paste form)
 *     delete  the prototype (mob/obj: tombstone until the next save; room:
 *             refused while anybody or anything is in it, it has resets, an
 *             exit or reset elsewhere leads to it, or a room editor is open on
 *             it or came from it), or one part of it:
 *             "exit": <dir> [+ "unlink": true], "eexit": <keyword>, "ed": <keyword>
 *     put     "xml": a whole prototype as the area file writes it; mob and obj
 *             are replaced or created; a room is created, or replaced in place (the
 *             prototype and its instance stay, the instance's exits are rebuilt)
 *   reset, by room "vnum":
 *     get, add ("mob" + "max", "maxRoom" | "obj" + "to": room | inside (+
 *     "container", "limit" (0 = no limit), "count") | <wearloc>; "after": <n> places it),
 *     delete ("number"), set ("number", "field": flag|rand|tier|wearloc,
 *     "value"), randomize (shuffle exits)
 *   area, by area "vnum": get, set, cmd (names, levels, vnums, flags, authors,
 *     speedwalk, 'reset'...); a new vnum range that leaves out a live
 *     prototype, or a file another area saves into, is refused;
 *     put ("xml": the whole <areadata>, as aedit commits it; the file name stays);
 *     create ("file": lowercase letters, digits, _; "min", "max": a free range of
 *     1-9999 vnums; "name": {en, ru, ua}, en and ru required; "flags", "levels":
 *     [low, high], "ref" optional): writes the area list and the file at once,
 *     answers the area vnum, the file it wrote and the help id it took (the
 *     batch's saved[] lists only what its own save wrote). A dry run reserves
 *     the area vnum but can't edit or place anything in it: create an area in
 *     a batch of its own. With strict, give ua too: the validators flag an area
 *     with no UA name after it is made
 *   quest, by quest "vnum": get, create ("vnum" | "next" + "area"), set, cmd,
 *     delete, step ("step": <n> | "add", "begin"/"end": {type, vnum, trigger},
 *     "info": {en, ru, ua}, "qp", "gold", "exp", "item", "delete": true),
 *     put ("xml": the whole quest node; a missing quest is created in the
 *     area of its vnum, or "area")
 *   help, an area help by help id in "vnum": get, delete, put ("xml": the
 *     one node of <helps>; replaced in place, a new id needs "area")
 *   home, player homes (olchome.h): claim, get, transfer, and the archive of
 *     a home nobody owns. An archive error starts with a code word: gone,
 *     archived, wired, busy, write, partial, none, taken, street, owner.
 *     get, archive, restore, archives and forget take a plot of any kind
 *     (plotKinds: home, commons).
 *     get      "plot", or "owner" (a built home only): kind, owner, blueprint,
 *              state, legacy, area, rooms, objs, door {dir, doorstep, key},
 *              out[] (exits that leave the plot: room, dir or "named" with
 *              name, to), named[] (named exits inside it), fixtures[] (room,
 *              kind mob | obj, vnum: what its resets place that is not the
 *              plot's). None of those the player profile may change.
 *              entrances[]: the rooms a room outside leads into, where the
 *              reach check starts besides the plot room
 *     archive  "plot", "reason": orphan | idle (a home), reject | stale |
 *              orphan (a public build), "owners": [{name, born, acct}],
 *              "dry": true answers without touching anything. Everybody inside
 *              goes out to the street (a vampire in a grave there is dug out
 *              first), what the plot's reset NPCs were handed goes to the
 *              floor, rooms and floor items go to homes-archive/<plot> (the
 *              item files read back), then the NPCs and the rooms leave the
 *              world; object prototypes stay. Its room and object vnums and
 *              street door stay reserved. Answers plot, rooms, items, people
 *              (moved out), street, dir
 *     restore  "plot", "owner" (a character name, optional), "dry": the rooms
 *              on the same vnums, the street door, the floor items. A built
 *              home is stamped: owner given -> that owner (state owned, an
 *              open one stays open, held fields cleared, key right granted);
 *              no owner -> the owner in meta.json while that character still
 *              exists (name and creation time), else held with heldFrom,
 *              heldBorn, heldAcct from meta.json. A legacy home and a public
 *              build keep their stamp and ignore owner. Same answer, people 0, plus owner (as
 *              stamped, "" when held), itemsArchived, lost (true when items
 *              did not all come back: lostDetail says which, and Kit gets a
 *              scream and a mail). A failed area save answers "partial: area
 *              save" and keeps the archive and its reservation
 *     archives every archive: archives[{plot, kind, owner, reason, at,
 *              rooms, items, state, street, dir}]
 *     forget   "plot", "dry", immortal profile only: the archive is moved
 *              aside, its vnums let go, drop files of its rooms not in the
 *              world removed, its object prototypes deleted (kept while a
 *              room of the plot stands). Answers objs
 *     An archive keeps rooms.xml and the mansion (or commons) props as they
 *     were, and meta.json says the kind: a room or plot-prop schema
 *     migration must walk homes-archive/<plot>/ rooms.xml and meta.json too.
 *   commons, public builds by players (olchome.h, OLC P7 item C): a plot
 *     stamped props.commons, at most 3 rooms and 10 objects from catalog
 *     templates whose props.catalog.use names commons (no container, no
 *     key), no mob. The player profile changes it like a home while it is
 *     draft or returned.
 *     claim    "doorstep", "dir", "owner", "blueprint", "ref": the first room
 *              behind a locked, pick-proof door with no key, state draft.
 *              Agent profile; the player profile previews its own in a dry
 *              run. One open build per account
 *     submit   "plot", "dry": draft or returned -> pending, frozen. The
 *              player profile submits its own
 *     return   "plot", "dry": pending -> returned. Not the player profile
 *     approve  "plot", "by" (the god, default the actor), "dry": pending ->
 *              public. Immortal and agent profiles. The ways out lose door
 *              flags, key and door names on both sides; rooms derive as a
 *              public place (no mansion, noquit, nosummon; no_mob; never
 *              safe; heal and mana 100); approver and approvedAt stamped;
 *              the builder's name joins the area authors once. Answers
 *              plot, state, builder, approver, rooms, credited
 *   Every put and delete is refused while a connected builder has that kind
 *   and vnum open in an editor ("<kind> <vnum> is open in <name>'s editor").
 *   Room puts may lead exits to any room another put of the same batch names.
 *   validate  room | mob | obj by "vnum", area by area "vnum" (every prototype
 *     in it): runs the validator chain at the end of the batch, applies nothing,
 *     writes no journal line
 *   continueOnError  optional, keep going when this op fails
 *
 * Editing ops attach a fresh editor state, run one subcommand, commit and
 * detach, exactly as the /redit, /medit, /oedit servlets do. Every applied op
 * goes to the journal.
 *
 * Returns {ok, dryRun, profile, strict, changed[{kind,vnum}], errors[{op,error}],
 * warnings[], findings[{severity, check, kind, vnum, field?, lang?, message}],
 * findingsSummary{"<severity> <check>": n}, findingsHidden?, results[{op, ok,
 * kind, vnum, changed, data? | xml?, output?}], skipped, saved[]?}. Strings in
 * the result are KOI8, as everywhere inside the engine. Warnings are op-level
 * notes such as quest steps that break the pairing rule.
 *
 * Validators: after the ops, every prototype the batch changed (a reset counts
 * as its room, an area op as the area header) and every one a 'validate' op
 * named goes through the chain in olcvalidate.h. findingsSummary counts every
 * finding; findings[] lists those of 'validate' targets, and those of edited
 * prototypes only with verbose or strict. Info findings need verbose, the list
 * is capped. Any finding the profile makes an error turns ok false and skips
 * save (saved: [] when save was asked for). There is no rollback:
 * the editors apply in place, so the edits stay in memory and the autosave
 * writes them like any other change.
 *
 * dryRun applies nothing: room subcommands edit the prototype in place, so
 * there is no copy to try them on. A dry run parses every op, resolves the
 * vnums (a create reserves its vnum for the rest of the batch) and runs the
 * refusals, then stops. save writes every changed area after a real batch.
 */
class OlcOps {
public:
    static Json::Value apply(PCharacter *actor, const Json::Value &ops,
                             OlcPolicy policy, bool dryRun, bool verbose, bool save,
                             bool strict = false);

    static const char * policyName(OlcPolicy policy);
    static bool policyLookup(const DLString &name, OlcPolicy &policy);

    /** Maps punctuation KOI8-U lacks to ASCII and converts to KOI8. False with
     *  an error when a character has no KOI8-U form: the engine's converter
     *  would silently cut the text there. */
    static bool toKoi(const std::string &utf, DLString &koi, DLString &error);
};

struct mob_index_data;
struct obj_index_data;
struct RoomIndexData;

/** The JSON a 'get' op answers in "data" (no vnum, no area), built from any
 *  copy of a prototype: the index entry or an editor's copy (olcaigen.cpp
 *  sends the copy to the AI worker at 'gen'). Strings KOI8. */
Json::Value olc_room_json(RoomIndexData *pRoom);
Json::Value olc_mob_json(const mob_index_data *pMob);
Json::Value olc_obj_json(const obj_index_data *pObj);

/** Appends one line to the op journal and echoes it to wiznet. All strings KOI8. */
void olc_journal(const DLString &actor, const DLString &profile, const DLString &source,
                 const DLString &kind, int vnum, const DLString &cmd, const DLString &args);

#endif
