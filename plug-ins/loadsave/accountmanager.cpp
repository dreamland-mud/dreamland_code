/* Dream Land, passwordless account layer, 2026.
 *
 * See ACCOUNTS_NANNY_ROADMAP.md / Trello 2zFpQBoW.
 */
#include <climits>
#include <cstdio>
#include <fstream>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <jsoncpp/json/json.h>

#include "accountmanager.h"
#include "commonattributes.h"
#include "pcharactermanager.h"
#include "pcmemoryinterface.h"
#include "pcharacter.h"
#include "character.h"
#include "merc.h"
#include "def.h"
#include "math_utils.h"
#include "json_utils.h"

#include "dreamland.h"
#include "dldirectory.h"
#include "dlfilestream.h"
#include "exceptiondbio.h"
#include "exceptiondbioeof.h"
#include "logstream.h"
#include "accountaudit.h"
#include "kofiledger.h"
#include "save_bank.h"
#include "fenia_utils.h"

using namespace std;

const DLString AccountManager::ACCOUNT_TABLE = "account";
const DLString AccountManager::ACCOUNT_EXT = ".json";

map<DLString, Json::Value> AccountManager::accounts;
map<DLString, DLString> AccountManager::identityIndex;
map<DLString, AccountManager::PendingAttach> AccountManager::pendingAttach;

DLString AccountManager::identityKey(const DLString &type, const DLString &value)
{
    return type + "\t" + value;
}

void AccountManager::indexIdentities(const DLString &id, const Json::Value &account)
{
    const Json::Value &identities = account["identities"];
    for (Json::Value::const_iterator i = identities.begin(); i != identities.end(); ++i) {
        if (!(*i).isObject())
            continue;

        const Json::Value &type = (*i)["type"];
        const Json::Value &value = (*i)["value"];
        if (!type.isString() || !value.isString())
            continue;

        DLString key = identityKey(type.asString(), value.asString());
        map<DLString, DLString>::iterator existing = identityIndex.find(key);
        if (existing != identityIndex.end() && existing->second != id)
            LogStream::sendWarning() << "Accounts: identity " << type.asString() << ":" << value.asString()
                << " maps to both " << existing->second << " and " << id << " (last wins)." << endl;

        identityIndex[key] = id;
    }
}

void AccountManager::load()
{
    accounts.clear();
    identityIndex.clear();

    DLDirectory dir(dreamland->getDbDir(), ACCOUNT_TABLE);

    try {
        dir.open();
    } catch (const ExceptionDBIO &e) {
        LogStream::sendNotice() << "Accounts: no db/account directory yet, ships dark." << endl;
        return;
    }

    int count = 0;
    try {
        for (;;) {
            // nextTypedEntry throws ExceptionDBIOEOF at the end -> outer catch breaks.
            DLFile entry = dir.nextTypedEntry(ACCOUNT_EXT);

            // One malformed or unreadable file must never take down the boot: a non-object
            // JSON root or a numeric id throws Json::LogicError, an unreadable file throws
            // ExceptionDBIO -- both are std::exception and would otherwise escape to
            // std::terminate. Skip the offending file instead.
            try {
                ostringstream buf;
                DLFileStream(dir, entry).toStream(buf);

                Json::Value account;
                JsonUtils::fromString(buf.str(), account);
                if (!account.isObject() || !account["id"].isString()) {
                    LogStream::sendError() << "Accounts: file " << entry.getFileName()
                        << " is not a valid account object, skipping." << endl;
                    continue;
                }

                // Scrub identity elements whose type/value are not strings. A
                // hand-edited file with an array/object-typed field would otherwise
                // throw Json::LogicError on the first asString() in a display path
                // (account status, the account_chars RPC, the whois case file) --
                // none of those catch it, so it would reach std::terminate. indexIdentities
                // already skips non-string identities; this keeps the readers safe too.
                if (account.isMember("identities") && account["identities"].isArray()) {
                    Json::Value clean(Json::arrayValue);
                    const Json::Value &raw = account["identities"];
                    for (Json::Value::const_iterator i = raw.begin(); i != raw.end(); ++i) {
                        if ((*i).isObject() && (*i)["type"].isString() && (*i)["value"].isString())
                            clean.append(*i);
                        else
                            LogStream::sendWarning() << "Accounts: file " << entry.getFileName()
                                << " has a malformed identity, dropping it." << endl;
                    }
                    account["identities"] = clean;
                }

                DLString id = account["id"].asString();
                accounts[id] = account;
                indexIdentities(id, account);
                count++;
            } catch (const std::exception &e) {
                LogStream::sendError() << "Accounts: skipping " << entry.getFileName()
                    << ": " << e.what() << endl;
            }
        }
    } catch (const ExceptionDBIOEOF &) {
        // normal end of directory
    }

    dir.close();
    LogStream::sendNotice() << "Accounts: loaded " << count << "." << endl;

    // Accounts credited before the "paid" flag existed get it from the ledger.
    // Idempotent: only a missing flag is written.
    int backfilled = 0;
    for (const DLString &id: KofiLedger::paidAccounts())
        if (exists(id) && !supporterPaid(id) && setSupporterPaid(id))
            backfilled++;
    if (backfilled > 0)
        LogStream::sendNotice() << "Accounts: marked " << backfilled << " paid from the Ko-fi ledger." << endl;

    // Reconcile only when there is something to reconcile -- ships dark == no scan.
    // Probe with findAttr, NOT get_json_attribute: the latter goes through getAttr, which
    // CREATES an empty "account" attribute on every scanned player and churns it into
    // their pfile on next save.
    if (!accounts.empty()) {
        for (auto &p : PCharacterManager::getPCM()) {
            XMLStringAttribute::Pointer attr = p.second->getAttributes().findAttr<XMLStringAttribute>("account");
            if (!attr)
                continue;

            Json::Value acc;
            JsonUtils::fromString(attr->getValue(), acc);
            if (!acc.isObject() || !acc["id"].isString())
                continue;

            DLString id = acc["id"].asString();
            if (accounts.find(id) == accounts.end())
                LogStream::sendWarning() << "Accounts: character " << p.first
                    << " links to missing account " << id << "." << endl;
        }
    }
}

bool AccountManager::exists(const DLString &id)
{
    return accounts.find(id) != accounts.end();
}

Json::Value AccountManager::get(const DLString &id)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i == accounts.end())
        return Json::Value();
    return i->second;
}

DLString AccountManager::findByIdentity(const DLString &type, const DLString &value)
{
    map<DLString, DLString>::iterator i = identityIndex.find(identityKey(type, value));
    if (i == identityIndex.end())
        return DLString::emptyString;
    return i->second;
}

std::list<DLString> AccountManager::findByText(const DLString &text, size_t limit)
{
    std::list<DLString> out;
    DLString needle = text;
    needle.toLower();
    if (needle.empty())
        return out;

    for (map<DLString, Json::Value>::const_iterator a = accounts.begin(); a != accounts.end() && out.size() < limit; ++a) {
        std::list<DLString> hay;
        hay.push_back(a->first);
        Json::Value t = a->second.get("title", Json::Value());
        if (t.isString())
            hay.push_back(t.asString());
        const Json::Value &ids = a->second["identities"];
        if (ids.isArray())
            for (Json::Value::const_iterator i = ids.begin(); i != ids.end(); ++i)
                if ((*i).isObject()) {
                    // value is scrubbed to a string at load, display is not.
                    hay.push_back((*i)["value"].asString());
                    if ((*i)["display"].isString())
                        hay.push_back((*i)["display"].asString());
                }

        for (DLString h: hay) {
            h.toLower();
            if (h.find(needle) != DLString::npos) {
                out.push_back(a->first);
                break;
            }
        }
    }
    return out;
}

DLString AccountManager::mintId()
{
    DLString id;
    for (;;) {
        id = create_secure_nonce(6);
        // The id doubles as the player's Ko-fi code, matched anywhere in a Ko-fi
        // message: an all-letter id could be an ordinary word (THANKS), so every
        // new id carries a digit.
        if (id.find_first_of("23456789") == string::npos)
            continue;
        if (accounts.find(id) == accounts.end())
            break;
    }
    return id;
}

// Player-facing account titles. The id stays the internal key (filename, pfile
// attr, `whois NAME account` reference); players know the account by this fantasy
// title, and see the id only as the Ko-fi code in `account` status.
// Titles do NOT need to be unique -- the id is the key -- so a collision is
// harmless and we never track used combinations. In-world Thera register.
// ~84 x ~84 x ~56 = ~395k combinations from three static lists, composed at
// create() with the merc RNG. No LLM, no data file, no per-creation cost.
static const char *ACCOUNT_ADJ[] = {
    "Ashen", "Silent", "Grey", "Pale", "Hollow", "Sundered", "Gilded", "Shattered",
    "Weeping", "Fallen", "Crimson", "Obsidian", "Ivory", "Molten", "Frostbound",
    "Thornbound", "Withered", "Ancient", "Nameless", "Wandering", "Ember", "Cinder",
    "Verdant", "Dusken", "Stormborn", "Riven", "Umbral", "Argent", "Sable", "Feral",
    "Hallowed", "Cursed", "Dread", "Iron", "Bronze", "Leaden", "Glass", "Starlit",
    "Moonlit", "Sunless", "Bleak", "Mournful", "Restless", "Forsaken", "Hidden",
    "Veiled", "Grim", "Vagrant", "Solemn", "Tarnished", "Kindled", "Quiet", "Scarred",
    "Wan", "Bitter", "Hoary", "Dim", "Radiant", "Ruined", "Drowned", "Blighted",
    "Wintering", "Wayworn", "Sombre", "Ragged", "Gaunt", "Hushed", "Shrouded",
    "Errant", "Twilit", "Nightbound", "Stonewrought", "Rimebound", "Wolfish",
    "Ravenous", "Emberclad", "Palewrought", "Stormworn", "Ghostlit", "Direful",
    "Lorn", "Wroth", "Waning", "Everdark",
};
static const char *ACCOUNT_NOUN[] = {
    "Warden", "Sidhe", "Herald", "Seeker", "Wyrm", "Raven", "Oracle", "Fox",
    "Pilgrim", "Sentinel", "Shade", "Revenant", "Wanderer", "Lantern", "Serpent",
    "Griffin", "Wolf", "Stag", "Sparrow", "Owl", "Mantis", "Reaper", "Scribe",
    "Keeper", "Hermit", "Vagabond", "Marauder", "Witness", "Mourner", "Harbinger",
    "Exile", "Nomad", "Ferryman", "Gravedigger", "Bellringer", "Watcher", "Dreamer",
    "Sleepwalker", "Cartographer", "Wisp", "Basilisk", "Chimera", "Manticore",
    "Direwolf", "Nightjar", "Heron", "Crane", "Adder", "Viper", "Lynx", "Boar",
    "Hound", "Kestrel", "Falcon", "Vulture", "Magpie", "Jackdaw", "Wight", "Lich",
    "Ghoul", "Banshee", "Drake", "Cockatrice", "Salamander", "Golem", "Effigy",
    "Idol", "Pallbearer", "Almoner", "Beadle", "Verger", "Warlock", "Templar",
    "Corsair", "Outrider", "Sellsword", "Gravewalker", "Lampwright", "Bonesetter",
    "Nightwarden", "Stormcaller", "Ashwalker", "Moonhound", "Fenwyrm",
};
static const char *ACCOUNT_PLACE[] = {
    "Old Thalos", "the Elder Days", "the Sundered Marches", "Midgaard's Gate",
    "the Hollow Vale", "the Frost Marches", "Ninefold Dusk", "the Weeping Vale",
    "the Ashen Wastes", "the Drowned Coast", "the Silent Fen", "the Broken Spire",
    "the Last Bastion", "the Grey Expanse", "the Withered Wood", "the Umbral Deep",
    "the Starless Reach", "the Forgotten Ford", "the Bleeding Hills", "the Kindled Waste",
    "the Riven Peaks", "the Mournful Shore", "the Endless Steppe", "the Shrouded Isles",
    "the Dying Light", "the Iron Marches", "the Glass Desert", "the Sleeping Deep",
    "the Twilit Span", "the Gallows Road", "the Salt Wastes", "the Cinder Reach",
    "the Thornwood", "the Pale Meridian", "the Long Dark", "the Shattered Crown",
    "the Wandering Stars", "the Amber Vault", "the Hushed Hollow", "the Nine Gates",
    "the Sunless Sea", "the Ember Marches", "the Rimebound North", "the Verdant Ruin",
    "the Widow's Watch", "the Crooked Mile", "the Fallow Reach", "the Sable Fen",
    "the Quiet Lands", "the Waning Moon", "the Broken Oath", "the First Dark",
    "the Hanged Wood", "the Weeping Gate", "the Grey Reach", "the Sombre Steppe",
};

DLString AccountManager::mintTitle()
{
    int na = sizeof(ACCOUNT_ADJ) / sizeof(ACCOUNT_ADJ[0]);
    int nn = sizeof(ACCOUNT_NOUN) / sizeof(ACCOUNT_NOUN[0]);
    int np = sizeof(ACCOUNT_PLACE) / sizeof(ACCOUNT_PLACE[0]);
    DLString adj = ACCOUNT_ADJ[number_range(0, na - 1)];
    DLString noun = ACCOUNT_NOUN[number_range(0, nn - 1)];
    DLString place = ACCOUNT_PLACE[number_range(0, np - 1)];
    return adj + " " + noun + " of " + place;
}

DLString AccountManager::titleOf(const DLString &id)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i != accounts.end()) {
        // .get (not operator[]) so a title-less legacy record is not MUTATED with a
        // null "title" that a later saveAccount would then persist.
        Json::Value t = i->second.get("title", Json::Value());
        if (t.isString() && !t.asString().empty())
            return t.asString();
    }
    // Legacy account minted before titles, or an unknown id: the id itself is the
    // only stable thing to show. (No such accounts exist on the live registry.)
    return id;
}

// Make an externally-supplied string safe to echo THROUGH the mudtag renderer:
// send_to re-parses the composed message (args included) for mudtags, so
// colourStrip is the WRONG tool -- it un-escapes {{ -> { and re-arms every tag.
// Instead clamp the raw first (so the clamp can't split a doubled brace), then
// double every '{' to '{{' (mudtags renders '{{' as a literal '{', so no lone
// '{'+letter tag can survive), and drop control bytes so no newline/ANSI reaches
// the player's terminal. KOI8 high bytes (>= 0x80, Cyrillic) are kept.
DLString AccountManager::echoSafe(const DLString &raw)
{
    DLString clamped = raw;
    if (clamped.size() > 40)
        clamped = clamped.substr(0, 40) + "...";

    DLString out;
    for (int i = 0; i < (int)clamped.size(); i++) {
        char c = clamped[i];
        if (c == '{')
            out += "{{";
        else if ((unsigned char)c >= 0x20)
            out += c;
    }
    return out;
}

bool AccountManager::writeAtomic(const DLString &path, const DLString &text)
{
    // Write a sibling temp file, check the stream after flush and close (a full
    // disk only shows up there), then rename() over the target: a reader sees the
    // old file or the new one, never a truncated one. The ".tmp" extension keeps
    // a leftover out of nextTypedEntry(".json") scans.
    DLString tmp = path + ".tmp";
    std::ofstream out(tmp.c_str(), std::ios::out | std::ios::trunc | std::ios::binary);
    if (!out) {
        LogStream::sendError() << "Atomic write: cannot open " << tmp << endl;
        return false;
    }
    out << text;
    out.flush();
    bool ok = out.good();
    out.close();
    ok = ok && !out.fail();
    if (!ok || ::rename(tmp.c_str(), path.c_str()) != 0) {
        LogStream::sendError() << "Atomic write: writing " << path << " failed" << endl;
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

bool AccountManager::saveAccount(const DLString &id)
{
    map<DLString, Json::Value>::iterator a = accounts.find(id);
    if (a == accounts.end())
        return false;

    try {
        DLDirectory dir(dreamland->getDbDir(), ACCOUNT_TABLE);
        // db/account may not exist on a fresh environment: DLFileStream opens the
        // output path directly (no mkdir), so the write would throw and the account
        // would evaporate on the next reboot. Create the table dir first.
        if (!dir.exist())
            ::mkdir(dir.getCPath(), 0775);
        return writeAtomic(DLFile(dir, id, ACCOUNT_EXT).getPath(), JsonUtils::toString(a->second));
    } catch (const std::exception &e) {
        LogStream::sendError() << "Accounts: saving " << id << " failed: " << e.what() << endl;
        return false;
    }
}

DLString AccountManager::create(const DLString &type, const DLString &value, const DLString &display)
{
    // Belt-and-braces: an identity belongs to at most one account. The redeem
    // surface find-before-creates, so this only fires on a caller bug -- return
    // the existing owner rather than mint a duplicate that would corrupt the
    // last-wins identity index (indexIdentities warns and overwrites).
    DLString owner = findByIdentity(type, value);
    if (!owner.empty()) {
        LogStream::sendWarning() << "Accounts: create() for already-owned identity "
            << type << ":" << value << " -> returning existing " << owner << "." << endl;
        return owner;
    }

    DLString id = mintId();

    Json::Value identity;
    identity["type"] = type;
    identity["value"] = value;
    identity["display"] = display;
    identity["verified"] = true;

    Json::Value account;
    account["id"] = id;
    account["title"] = mintTitle();
    account["created"] = (Json::Int64)dreamland->getCurrentTime();
    account["identities"].append(identity);

    accounts[id] = account;
    indexIdentities(id, account);

    // A create that never reached disk must not hand out a "linked" account that
    // evaporates on the next reboot -- roll back the RAM state and report failure.
    // (db/account must exist; see the deploy note in the header.)
    if (!saveAccount(id)) {
        accounts.erase(id);
        for (map<DLString, DLString>::iterator i = identityIndex.begin(); i != identityIndex.end(); ) {
            if (i->second == id)
                identityIndex.erase(i++);
            else
                ++i;
        }
        return DLString::emptyString;
    }

    return id;
}

bool AccountManager::addIdentity(const DLString &id, const DLString &type, const DLString &value, const DLString &display)
{
    map<DLString, Json::Value>::iterator a = accounts.find(id);
    if (a == accounts.end())
        return false;

    // An identity belongs to at most one account.
    DLString owner = findByIdentity(type, value);
    if (!owner.empty())
        return owner == id;

    Json::Value identity;
    identity["type"] = type;
    identity["value"] = value;
    identity["display"] = display;
    identity["verified"] = true;

    a->second["identities"].append(identity);
    identityIndex[identityKey(type, value)] = id;

    // Roll back the RAM/index append if the write never reached disk, so the
    // registry does not claim a "verified" identity that vanishes on reboot.
    if (!saveAccount(id)) {
        Json::Value &ids = a->second["identities"];
        if (ids.isArray() && ids.size() > 0)
            ids.resize(ids.size() - 1);
        identityIndex.erase(identityKey(type, value));
        return false;
    }

    return true;
}

bool AccountManager::attachChar(const DLString &id, const DLString &charName)
{
    if (!exists(id))
        return false;

    // PCharacterManager::find is an exact lookup keyed by capitalize()d Latin names.
    DLString name = charName;
    PCMemoryInterface *pc = PCharacterManager::find(name.capitalize());
    if (pc == 0)
        return false;

    Json::Value acc;
    acc["id"] = id;
    set_json_attribute(pc, "account", acc);
    PCharacterManager::saveMemory(pc);
    return true;
}

bool AccountManager::detachChar(const DLString &charName)
{
    DLString name = charName;
    PCMemoryInterface *pc = PCharacterManager::find(name.capitalize());
    if (pc == 0)
        return false;

    DLString from = accountOf(pc->getName());
    if (!from.empty())
        stripMessengersFromChar(pc, get(from));
    pc->getAttributes().eraseAttribute("account");
    PCharacterManager::saveMemory(pc);

    // Fenia keeps per-person records under the account (the case file under
    // whois): tell it the char left. Attach needs no hook, the case file
    // folds a newcomer's own record on read.
    if (!from.empty())
        gprog("onAccountDetach", "ss", pc->getName().c_str(), from.c_str());
    return true;
}

DLString AccountManager::adminAttach(const DLString &charName, const DLString &id, const DLString &actor)
{
    if (!exists(id))
        return "No such account: " + id;
    DLString current = accountOf(charName);
    if (!current.empty() && current != id)
        return charName + " is already on account " + current + " -- detach first.";
    if (!attachChar(id, charName))
        return "Character not found: " + charName;

    Json::Value f;
    f["actor"] = actor;
    f["char"] = charName;
    f["account"] = id;
    AccountAudit::record("admin_attach", f);
    return DLString::emptyString;
}

DLString AccountManager::adminDetach(const DLString &charName, const DLString &actor)
{
    DLString current = accountOf(charName);
    if (current.empty())
        return charName + " is not linked to any account.";
    if (!detachChar(charName))
        return "Character not found: " + charName;

    Json::Value f;
    f["actor"] = actor;
    f["char"] = charName;
    f["account"] = current;
    AccountAudit::record("admin_detach", f);
    return DLString::emptyString;
}

// --- attach-at-creation -----------------------------------------------------
// The redeem surface proves an identity for a character that is still in the
// nanny (not on disk), so attachChar cannot run yet. Park the verified identity
// against the creating name; the nanny commits it after the character saves.

void AccountManager::recordPendingAttach(const DLString &charName, const DLString &type,
                                         const DLString &value, const DLString &display)
{
    DLString name = charName;
    name.capitalize();

    PendingAttach p;
    p.type = type;
    p.value = value;
    p.display = display;
    pendingAttach[name] = p;   // one pending identity per creating character
}

bool AccountManager::commitPendingAttach(const DLString &charName)
{
    DLString name = charName;
    name.capitalize();

    map<DLString, PendingAttach>::iterator it = pendingAttach.find(name);
    if (it == pendingAttach.end())
        return false;

    PendingAttach p = it->second;
    pendingAttach.erase(it);   // one-shot: clear regardless of the outcome below

    // find-before-create: the identity belongs to at most one account. A freshly
    // created character has no account of its own, so this is always create-or-join,
    // never the cross-account move the servlet refuses for a saved character.
    DLString id = findByIdentity(p.type, p.value);
    if (id.empty()) {
        id = create(p.type, p.value, p.display);
        if (id.empty()) {
            // A verified redeem was parked but the account never came to be, so
            // the identity is dropped on the floor. Was silent (F1); the player
            // sees creation succeed with no link and no way to know why. Warn +
            // audit so this is diagnosable before the minting flip.
            LogStream::sendWarning() << "Accounts: commitPendingAttach create() failed for "
                << name << " (" << p.type << ":" << p.value << ")" << endl;
            Json::Value fields;
            fields["char"] = name;
            fields["type"] = p.type;
            fields["stage"] = "create";
            AccountAudit::record("pending_attach_failed", fields);
            return false;
        }
    }

    if (!attachChar(id, name)) {
        LogStream::sendWarning() << "Accounts: commitPendingAttach attachChar failed for "
            << name << " -> account " << id << endl;
        Json::Value fields;
        fields["char"] = name;
        fields["account"] = id;
        fields["stage"] = "attach";
        AccountAudit::record("pending_attach_failed", fields);
        return false;
    }

    // Fold a messenger identity down onto the character (the shape the who-list /
    // bot bridge read); email has no char-side mirror. Mirrors account_redeem.
    if (p.type == "telegram" || p.type == "discord")
        setMessengerIdentity(id, p.type, p.value, p.display);
    else
        KofiLedger::creditLinked(id, p.type, p.value);

    return true;
}

void AccountManager::clearPendingAttach(const DLString &charName)
{
    DLString name = charName;
    name.capitalize();
    pendingAttach.erase(name);
}

DLString AccountManager::accountOf(const DLString &charName)
{
    DLString name = charName;
    PCMemoryInterface *pc = PCharacterManager::find(name.capitalize());
    if (pc == 0)
        return DLString::emptyString;

    // Probe with findAttr, not get_json_attribute, to avoid creating an empty attribute.
    XMLStringAttribute::Pointer attr = pc->getAttributes().findAttr<XMLStringAttribute>("account");
    if (!attr)
        return DLString::emptyString;

    Json::Value acc;
    JsonUtils::fromString(attr->getValue(), acc);
    if (acc.isObject() && acc["id"].isString())
        return acc["id"].asString();

    return DLString::emptyString;
}

list<DLString> AccountManager::charsOf(const DLString &id)
{
    list<DLString> names;
    for (PCMemoryInterface *pc : find_players_by_json_attribute("account", "id", id))
        names.push_back(pc->getName());
    return names;
}

int AccountManager::totalHours(PCMemoryInterface *pc)
{
    DLString id = accountOf(pc->getName());
    if (id.empty())
        return pc_total_hours(pc);

    int hours = 0;
    for (const DLString &name : charsOf(id)) {
        PCMemoryInterface *pci = PCharacterManager::find(name);
        if (pci != 0)
            hours += pc_total_hours(pci);
    }
    return hours;
}

DLString AccountManager::conflictingOnlineChar(const DLString &charName)
{
    DLString name = charName;
    name.capitalize();

    DLString myAccount = accountOf(name);
    if (myAccount.empty())
        return DLString::emptyString;   // an unattached char never conflicts

    // char_list is the in-world set: a descriptor still in the nanny (typing name
    // or password) is not in it yet, so a half-logged-in connection is naturally
    // exempt. The char itself (a reconnect/reanimate) and immortals are skipped.
    for (Character *wch = char_list; wch != 0; wch = wch->next) {
        if (wch->is_npc())
            continue;

        PCharacter *pch = wch->getPC();
        if (pch == 0 || pch->getName() == name)
            continue;
        if (pch->get_trust() >= LEVEL_IMMORTAL)
            continue;

        if (accountOf(pch->getName()) == myAccount) {
            // A god's account (any immortal on it) plays its service chars
            // side by side. Checked only on a real clash: charsOf walks every pfile.
            for (const DLString &n : charsOf(myAccount)) {
                PCMemoryInterface *pci = PCharacterManager::find(n);
                if (pci != 0 && pci->get_trust() >= LEVEL_IMMORTAL)
                    return DLString::emptyString;
            }
            return pch->getName();
        }
    }

    return DLString::emptyString;
}

Json::Value AccountManager::getConfig(const DLString &id)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i == accounts.end())
        return Json::Value();
    // .get (not operator[]) so a config-less record is never mutated with a null
    // "config" that a later saveAccount would then persist.
    return i->second.get("config", Json::Value());
}

bool AccountManager::setConfigKey(const DLString &id, const DLString &key, const Json::Value &value)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i == accounts.end())
        return false;
    // operator[] creates the "config" object on first write -- intended.
    i->second["config"][key] = value;
    return saveAccount(id);
}

bool AccountManager::vaultUnlocked(const DLString &id)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i == accounts.end())
        return false;
    // .get (not operator[]) so a lookup never writes a null "vault" key.
    Json::Value v = i->second.get("vault", Json::Value());
    return v.isBool() && v.asBool();
}

bool AccountManager::setVaultUnlocked(const DLString &id)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i == accounts.end())
        return false;
    i->second["vault"] = true;
    // Roll back on a failed write: callers erase the pfile copy of the unlock
    // once the account reports it, so RAM must never claim what disk lacks.
    if (!saveAccount(id)) {
        i->second.removeMember("vault");
        return false;
    }
    return true;
}

time_t AccountManager::supporterUntil(const DLString &id)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i == accounts.end())
        return 0;
    // .get (not operator[]) so a lookup never writes a null "supporter" key.
    Json::Value sup = i->second.get("supporter", Json::Value());
    if (!sup.isObject())
        return 0;
    Json::Value until = sup.get("until", Json::Value());
    return until.isIntegral() ? (time_t)until.asInt64() : 0;
}

bool AccountManager::extendSupporter(const DLString &id, long long seconds)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i == accounts.end())
        return false;

    long long now = (long long)dreamland->getCurrentTime();
    long long until = (long long)supporterUntil(id);
    long long target;

    if (seconds >= 0) {
        target = (until > now ? until : now) + seconds;
    } else {
        // A clawback past the end just ends support: never below now, and an
        // already lapsed date stays as it is.
        if (until <= now)
            return true;
        target = until + seconds;
        if (target < now)
            target = now;
    }

    if (target == until || seconds == 0)
        return true;

    Json::Value old = i->second.get("supporter", Json::Value());
    // Keep "paid" and any other supporter key: only the date moves.
    Json::Value sup = old.isObject() ? old : Json::Value(Json::objectValue);
    sup["until"] = (Json::Int64)target;
    i->second["supporter"] = sup;

    if (!saveAccount(id)) {
        if (old.isNull())
            i->second.removeMember("supporter");
        else
            i->second["supporter"] = old;
        return false;
    }

    Json::Value fields;
    fields["id"] = id.c_str();
    fields["seconds"] = (Json::Int64)seconds;
    fields["until"] = (Json::Int64)target;
    AccountAudit::record("supporter", fields);
    return true;
}

bool AccountManager::supporterPaid(const DLString &id)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i == accounts.end())
        return false;
    Json::Value sup = i->second.get("supporter", Json::Value());
    if (!sup.isObject())
        return false;
    Json::Value paid = sup.get("paid", Json::Value());
    return paid.isBool() && paid.asBool();
}

bool AccountManager::setSupporterPaid(const DLString &id)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i == accounts.end())
        return false;
    if (supporterPaid(id))
        return true;

    Json::Value old = i->second.get("supporter", Json::Value());
    Json::Value sup = old.isObject() ? old : Json::Value(Json::objectValue);
    sup["paid"] = true;
    i->second["supporter"] = sup;

    if (!saveAccount(id)) {
        if (old.isNull())
            i->second.removeMember("supporter");
        else
            i->second["supporter"] = old;
        return false;
    }

    Json::Value fields;
    fields["id"] = id.c_str();
    AccountAudit::record("supporter_paid", fields);
    return true;
}

int AccountManager::bankBalance(const DLString &id, const DLString &currency)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i == accounts.end())
        return 0;
    // .get (not operator[]) so a lookup never writes a null "bank" key.
    Json::Value bank = i->second.get("bank", Json::Value());
    if (!bank.isObject())
        return 0;
    Json::Value v = bank.get(currency, Json::Value());
    return v.isInt() ? v.asInt() : 0;
}

bool AccountManager::bankAdd(const DLString &id, int gold, int silver, int qp,
                             const DLString &charName, const DLString &actorName, const DLString &why)
{
    map<DLString, Json::Value>::iterator i = accounts.find(id);
    if (i == accounts.end())
        return false;

    static const char *keys[] = { "gold", "silver", "qp" };
    int deltas[] = { gold, silver, qp };
    long long result[3];

    for (int k = 0; k < 3; k++) {
        result[k] = (long long)bankBalance(id, keys[k]) + deltas[k];
        if (result[k] < 0 || result[k] > INT_MAX)
            return false;
    }

    Json::Value old = i->second.get("bank", Json::Value());
    Json::Value bank(Json::objectValue);
    for (int k = 0; k < 3; k++)
        bank[keys[k]] = (int)result[k];
    i->second["bank"] = bank;

    if (!saveAccount(id)) {
        if (old.isNull())
            i->second.removeMember("bank");
        else
            i->second["bank"] = old;
        return false;
    }

    // Money and quest points move between characters here, so keep a trail an
    // abuse investigation can grep after the per-boot logs roll away.
    Json::Value fields;
    if (!charName.empty())
        fields["char"] = charName.c_str();
    if (!actorName.empty() && actorName != charName)
        fields["actor"] = actorName.c_str();
    if (!why.empty())
        fields["why"] = why.c_str();
    fields["id"] = id.c_str();
    fields["gold"] = gold;
    fields["silver"] = silver;
    fields["qp"] = qp;
    AccountAudit::record("bank", fields);
    return true;
}

int AccountManager::bankCapGold(const DLString &id)
{
    static const int BASE = 100000, PER_CHAR = 10000;
    return BASE + PER_CHAR * (int)charsOf(id).size();
}

bool AccountManager::removeIdentity(const DLString &type, const DLString &value)
{
    DLString owner = findByIdentity(type, value);
    if (owner.empty())
        return false;

    map<DLString, Json::Value>::iterator a = accounts.find(owner);
    if (a == accounts.end())
        return false;

    Json::Value &ids = a->second["identities"];
    if (ids.isArray()) {
        Json::Value kept(Json::arrayValue);
        for (Json::Value::const_iterator i = ids.begin(); i != ids.end(); ++i) {
            if ((*i).isObject()
                && (*i)["type"].asString() == type
                && (*i)["value"].asString() == value)
                continue;
            kept.append(*i);
        }
        ids = kept;
    }
    identityIndex.erase(identityKey(type, value));
    return saveAccount(owner);
}

// Write the account's telegram/discord identities onto one character's own attributes,
// the shape the bridge / who-list already read. Discord stays a json blob {id, username,
// status} (a live status the /update bridge set is preserved); telegram becomes the raw
// numeric id string (servlet_find_player looks telegram up by that id). No save here.
void AccountManager::applyMessengersToChar(PCMemoryInterface *pc, const Json::Value &account)
{
    if (pc == 0)
        return;

    DLString discordId, discordName, telegramId;
    const Json::Value &identities = account["identities"];
    for (Json::Value::const_iterator i = identities.begin(); i != identities.end(); ++i) {
        if (!(*i).isObject())
            continue;
        DLString t = (*i)["type"].asString();
        if (t == "discord") {
            discordId = (*i)["value"].asString();
            discordName = (*i)["display"].asString();
        } else if (t == "telegram") {
            telegramId = (*i)["value"].asString();
        }
    }

    if (!discordId.empty()) {
        Json::Value d;
        get_json_attribute(pc, "discord", d);   // keep an existing live status if any
        if (!d.isObject())                      // a corrupt/absent attr must not throw
            d = Json::Value(Json::objectValue); // on operator[] off the set-time path
        d["id"] = discordId;
        d["username"] = discordName;
        if (!d.isMember("status"))
            d["status"] = "offline";
        set_json_attribute(pc, "discord", d);
    }

    if (!telegramId.empty())
        pc->getAttributes().getAttr<XMLStringAttribute>("telegram")->setValue(telegramId);
}

// The reverse, for a character leaving the account: the account's own discord/telegram
// ids go, an id that is not the account's stays. Without this the character keeps
// showing in 'who' as a Discord listener with no account. No save here.
void AccountManager::stripMessengersFromChar(PCMemoryInterface *pc, const Json::Value &account)
{
    if (pc == 0 || !account.isObject())
        return;

    XMLAttributes &attrs = pc->getAttributes();
    const Json::Value &identities = account["identities"];
    for (Json::Value::const_iterator i = identities.begin(); i != identities.end(); ++i) {
        if (!(*i).isObject())
            continue;
        DLString type = (*i)["type"].asString();
        DLString value = (*i)["value"].asString();
        if (value.empty())
            continue;

        if (type == "discord") {
            Json::Value d;
            if (get_json_attribute(pc, "discord", d) && d.isObject() && d["id"].asString() == value)
                attrs.eraseAttribute("discord");
        } else if (type == "telegram") {
            XMLStringAttribute::Pointer t = attrs.findAttr<XMLStringAttribute>("telegram");
            if (t && t->getValue() == value)
                attrs.eraseAttribute("telegram");
        }
    }
}

void AccountManager::mirrorMessengersToAccountChars(const DLString &id)
{
    Json::Value account = get(id);
    if (!account.isObject())
        return;

    for (const DLString &name : charsOf(id)) {
        DLString n = name;
        PCMemoryInterface *pc = PCharacterManager::find(n.capitalize());
        if (pc == 0)
            continue;
        applyMessengersToChar(pc, account);
        PCharacterManager::saveMemory(pc);
    }
}

void AccountManager::setMessengerIdentity(const DLString &id, const DLString &type,
                                          const DLString &value, const DLString &display)
{
    map<DLString, Json::Value>::iterator a = accounts.find(id);
    if (a == accounts.end())
        return;

    DLString prevOwner = findByIdentity(type, value);
    if (prevOwner == id) {
        // Already ours: refresh the display (a username / @handle changes over time).
        Json::Value &ids = a->second["identities"];
        for (Json::Value::iterator i = ids.begin(); i != ids.end(); ++i) {
            if ((*i).isObject()
                && (*i)["type"].asString() == type
                && (*i)["value"].asString() == value) {
                (*i)["display"] = display;
                break;
            }
        }
        saveAccount(id);
    } else {
        // On another account (or none): move it here -- one id per account.
        if (!prevOwner.empty())
            removeIdentity(type, value);
        if (!addIdentity(id, type, value, display))
            return;
    }

    // Mirror onto this account's characters (applyMessengersToChar is set-only).
    mirrorMessengersToAccountChars(id);

    // One id, one account: strip this messenger id off every character that is NOT a
    // member of this account -- a char on another account (a move), and, for discord,
    // a legacy char carrying the id from the old per-char /link with no account (this
    // is what account_bind_char_config used to do). Telegram numeric ids only ever
    // arrive through this fold, so the previous owner's chars are the whole foreign set.
    if (type == "discord") {
        for (PCMemoryInterface *alt : find_players_by_json_attribute("discord", "id", value)) {
            if (accountOf(alt->getName()) != id) {
                alt->getAttributes().eraseAttribute("discord");
                PCharacterManager::saveMemory(alt);
            }
        }
    } else if (!prevOwner.empty() && prevOwner != id) {
        for (const DLString &name : charsOf(prevOwner)) {
            DLString n = name;
            PCMemoryInterface *pc = PCharacterManager::find(n.capitalize());
            if (pc == 0)
                continue;
            pc->getAttributes().eraseAttribute(type);
            PCharacterManager::saveMemory(pc);
        }
    }

    // A Ko-fi payment that arrived before this Discord id was linked.
    KofiLedger::creditLinked(id, type, value);
}

DLString AccountManager::merge(const DLString &from, const DLString &into, const DLString &actor)
{
    if (from == into)
        return "the two accounts are the same";
    if (!exists(from))
        return "no such account: " + from;
    if (!exists(into))
        return "no such account: " + into;

    // Copies: removeIdentity below rewrites the live identities array.
    Json::Value fromIds = get(from)["identities"];
    Json::Value intoIds = get(into)["identities"];

    for (Json::Value::const_iterator i = fromIds.begin(); i != fromIds.end(); ++i) {
        if (!(*i).isObject())
            continue;
        DLString type = (*i)["type"].asString();
        if (type != "telegram" && type != "discord")
            continue;
        for (Json::Value::const_iterator j = intoIds.begin(); j != intoIds.end(); ++j)
            if ((*j).isObject() && (*j)["type"].asString() == type)
                return "both accounts hold a " + type + " identity, detach one first";
    }

    // Money first, while nothing else has moved: a refusal here leaves both intact.
    int gold = bankBalance(from, "gold"), silver = bankBalance(from, "silver"), qp = bankBalance(from, "qp");
    if (gold || silver || qp) {
        if (!bankAdd(into, gold, silver, qp, "", actor, "merge from " + from))
            return "the bank of " + into + " refused the balances";
        if (!bankAdd(from, -gold, -silver, -qp, "", actor, "merge into " + into)) {
            bankAdd(into, -gold, -silver, -qp, "", actor, "merge rollback");
            return "the bank of " + from + " could not be emptied";
        }
    }

    int moved = 0;
    for (Json::Value::const_iterator i = fromIds.begin(); i != fromIds.end(); ++i) {
        if (!(*i).isObject())
            continue;
        DLString type = (*i)["type"].asString();
        DLString value = (*i)["value"].asString();
        DLString display = (*i)["display"].asString();
        removeIdentity(type, value);
        if (addIdentity(into, type, value, display))
            moved++;
        else {
            addIdentity(from, type, value, display);
            LogStream::sendError() << "Accounts: merge could not move " << type << " off " << from << endl;
        }
    }

    std::list<DLString> chars = charsOf(from);
    for (const DLString &name : chars)
        attachChar(into, name);

    bank_merge_owner("account", from, "account", into);

    if (vaultUnlocked(from) && !vaultUnlocked(into))
        setVaultUnlocked(into);

    long long now = (long long)dreamland->getCurrentTime();
    long long fromUntil = (long long)supporterUntil(from);
    long long intoUntil = (long long)supporterUntil(into);
    long long base = intoUntil > now ? intoUntil : now;
    if (fromUntil > base)
        extendSupporter(into, fromUntil - base);
    if (supporterPaid(from))
        setSupporterPaid(into);

    // attachChar sets the link only: the new members need the account's messengers.
    mirrorMessengersToAccountChars(into);

    // The chars are on into now, whether from is erased below or kept:
    // Fenia moves what it keys by account (the case file under whois).
    gprog("onAccountMerge", "ss", from.c_str(), into.c_str());

    Json::Value f;
    f["actor"] = actor.c_str();
    f["from"] = from.c_str();
    f["into"] = into.c_str();
    f["identities"] = moved;
    f["gold"] = gold;
    f["silver"] = silver;
    f["qp"] = qp;
    Json::Value names(Json::arrayValue);
    for (const DLString &name : chars)
        names.append(name.c_str());
    f["chars"] = names;

    DLString left;
    if (bank_has_entries("account", from))
        left = "vault entries would not move, " + from + " kept with them";
    else if (!get(from)["identities"].empty())
        left = "an identity would not move, " + from + " kept with it";
    if (!left.empty()) {
        f["kept"] = true;
        AccountAudit::record("merge", f);
        return left;
    }

    accounts.erase(from);
    for (map<DLString, DLString>::iterator i = identityIndex.begin(); i != identityIndex.end(); ) {
        if (i->second == from)
            identityIndex.erase(i++);
        else
            ++i;
    }
    try {
        DLDirectory dir(dreamland->getDbDir(), ACCOUNT_TABLE);
        ::unlink(DLFile(dir, from, ACCOUNT_EXT).getPath().c_str());
    } catch (const std::exception &e) {
        LogStream::sendError() << "Accounts: deleting " << from << " failed: " << e.what() << endl;
    }

    AccountAudit::record("merge", f);
    return DLString::emptyString;
}

// Map ONE account-wide config key onto a character. Keys mirror the config option
// EN names (screenreader / fightspam / skillspam / noweaponspam / nomusic), plus the special
// tri-state "color" and the "lang" attribute. An unknown key is ignored, so a newer
// build can add keys without an older one choking on them.
void AccountManager::applyConfigKeyToChar(PCharacter *ch, const DLString &key, const Json::Value &value)
{
    if (ch == 0)
        return;

    if (key == "screenreader") {
        if (value.asBool()) SET_BIT(ch->config, CONFIG_SCREENREADER);
        else REMOVE_BIT(ch->config, CONFIG_SCREENREADER);
    }
    else if (key == "fightspam") {
        if (value.asBool()) SET_BIT(ch->config, CONFIG_FIGHTSPAM);
        else REMOVE_BIT(ch->config, CONFIG_FIGHTSPAM);
    }
    else if (key == "skillspam") {
        if (value.asBool()) SET_BIT(ch->config, CONFIG_SKILLSPAM);
        else REMOVE_BIT(ch->config, CONFIG_SKILLSPAM);
    }
    else if (key == "noweaponspam") {
        // Key is the option name (see config.xml): the CONFIG_WEAPONSPAM bit is
        // inverted -- set = HIDE weapon-flag effects. We store/apply the raw bit
        // under the option's own name, so the semantics stay self-consistent.
        if (value.asBool()) SET_BIT(ch->config, CONFIG_WEAPONSPAM);
        else REMOVE_BIT(ch->config, CONFIG_WEAPONSPAM);
    }
    else if (key == "nomusic") {
        // Mutes the music channel, bards and gramophones (comm_flags nomusic).
        if (value.asBool()) SET_BIT(ch->comm, COMM_NOMUSIC);
        else REMOVE_BIT(ch->comm, COMM_NOMUSIC);
    }
    else if (key == "nochronicle") {
        // One person opts out once: an alt left named would undo the opt-out.
        if (value.asBool()) SET_BIT(ch->config, CONFIG_NOCHRONICLE);
        else REMOVE_BIT(ch->config, CONFIG_NOCHRONICLE);
    }
    else if (key == "translate") {
        if (value.asBool()) SET_BIT(ch->config, CONFIG_TRANSLATE);
        else REMOVE_BIT(ch->config, CONFIG_TRANSLATE);
    }
    else if (key == "color") {
        // Tri-state across two bits, mirroring config_color: off / on / mild.
        DLString c = value.asString();
        if (c == "off") {
            REMOVE_BIT(ch->act, PLR_COLOR);
            REMOVE_BIT(ch->comm, COMM_MILDCOLOR);
        } else if (c == "mild") {
            SET_BIT(ch->act, PLR_COLOR);
            SET_BIT(ch->comm, COMM_MILDCOLOR);
        } else if (c == "on") {
            SET_BIT(ch->act, PLR_COLOR);
            REMOVE_BIT(ch->comm, COMM_MILDCOLOR);
        }
    }
    else if (key == "lang") {
        DLString l = value.asString();
        if (l == "en" || l == "ru" || l == "ua")
            ch->getAttributes().getAttr<XMLStringAttribute>("lang")->setValue(l);
    }
}

void AccountManager::applyConfigToChar(PCharacter *ch)
{
    if (ch == 0)
        return;

    DLString id = accountOf(ch->getName());
    if (id.empty())
        return;

    Json::Value account = get(id);
    if (!account.isObject())
        return;

    // A hand-edited account file could hold a wrong-typed value (asBool/asString on
    // the wrong JSON type throws Json::LogicError); the login path has no upstream
    // std::exception catch, so guard here -- a corrupt file costs a log line, not the
    // boot. Same defensive stance as load() (see the malformed-file note there).
    try {
        const Json::Value &cfg = account["config"];
        if (cfg.isObject())
            for (Json::Value::const_iterator i = cfg.begin(); i != cfg.end(); ++i)
                applyConfigKeyToChar(ch, i.key().asString(), *i);

        // Fold-in: mirror the account's messenger identities onto the entering char,
        // so a char attached after the last identity change still carries it. Set-only.
        applyMessengersToChar(ch, account);
    } catch (const std::exception &e) {
        LogStream::sendError() << "Accounts: bad config value applying to "
            << ch->getName() << ": " << e.what() << endl;
    }
}

AccountConfigChangedEvent::AccountConfigChangedEvent(const DLString &id, const DLString &key,
                                                     const Json::Value &value, PCharacter *except)
    : id(id), key(key), value(value), except(except)
{
}

AccountConfigChangedEvent::~AccountConfigChangedEvent()
{
}

bool AccountManager::isAccountWideConfig(const DLString &key)
{
    // These are the config OPTION names (ConfigElement::getName), not the bit names:
    // the CONFIG_WEAPONSPAM bit's option is "noweaponspam" (inverted -- set = hide
    // weapon-flag effects), so the honest account key is "noweaponspam" too.
    return key == "screenreader"
        || key == "fightspam"
        || key == "skillspam"
        || key == "noweaponspam"
        || key == "nomusic"
        || key == "nochronicle"
        || key == "translate";
}

void AccountManager::writeConfigThrough(PCharacter *ch, const DLString &key,
                                        const Json::Value &value, bool notifySelf)
{
    DLString id = accountOf(ch->getName());
    if (id.empty())
        return;

    setConfigKey(id, key, value);
    propagateConfigKey(id, key, value, ch);

    if (eventBus)
        eventBus->publish(AccountConfigChangedEvent(id, key, value, notifySelf ? 0 : ch));
}

void AccountManager::propagateConfigKey(const DLString &id, const DLString &key,
                                        const Json::Value &value, PCharacter *except)
{
    // Push a just-changed account-wide key to the account's OTHER online characters,
    // live. char_list is the in-world set; the char that made the change already has
    // it (set by the config command), so it is excepted.
    for (Character *wch = char_list; wch != 0; wch = wch->next) {
        if (wch->is_npc())
            continue;
        PCharacter *pch = wch->getPC();
        if (pch == 0 || pch == except)
            continue;
        if (accountOf(pch->getName()) == id)
            applyConfigKeyToChar(pch, key, value);
    }
}
