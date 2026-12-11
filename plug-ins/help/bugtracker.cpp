/* $Id$
 *
 * ruffina, 2004
 */
#include "bugtracker.h"
#include "logstream.h"
#include "date.h"
#include "dlfileop.h"
#include "dlfilestream.h"
#include "dldirectory.h"
#include "pcharacter.h"
#include "pcmemoryinterface.h"
#include "pcharactermanager.h"
#include "commonattributes.h"
#include "room.h"
#include "dreamland.h"

#include <cctype>
#include <cstdlib>
#include <sstream>
#include <vector>

BugTracker *bugTracker = NULL;

BugTracker::BugTracker( )
{
    checkDuplicate( bugTracker );
    bugTracker = this;
}

BugTracker::~BugTracker( )
{
    bugTracker = NULL;
}

void BugTracker::reportMessage(const DLString &msgType, PCharacter *ch, const DLString &message) const
{
    reportMessage(msgType, ch->getName(), message, ch->in_room->vnum);

}

void BugTracker::reportNohelp( PCharacter *ch, const DLString &txt ) const
{
    writeMessage("nohelp", ch->getName(), txt, ch->in_room->vnum, nohelpWorthTrello(ch, txt));
}

void BugTracker::reportNohelpAnswered( PCharacter *ch, const DLString &txt, const DLString &tag ) const
{
    writeMessage("nohelp", ch->getName(), "[" + tag + "] " + txt, ch->in_room->vnum, false);
}

// nohelp.txt keeps every miss for analysis, the Trello feed only gets what a human should read:
// no immortals or API bots, no bare numbers or 1-2 char stubs, one copy of a query per 24 hours.
bool BugTracker::nohelpWorthTrello(PCharacter *ch, const DLString &txt) const
{
    static const time_t window = 24 * 60 * 60;

    if (ch->is_immortal() || ch->getName() == "ExecBot" || ch->getName() == "TestBot")
        return false;

    DLString query = txt;
    query.stripWhiteSpace();
    if (query.size() < 3)
        return false;

    bool digitsOnly = true;
    for (DLString::size_type i = 0; i < query.size(); i++)
        if (!isdigit((unsigned char)query[i]) && query[i] != '.' && query[i] != ' ') {
            digitsOnly = false;
            break;
        }
    if (digitsOnly)
        return false;

    time_t now = dreamland->getCurrentTime();
    for (auto it = nohelpSeen.begin(); it != nohelpSeen.end(); )
        if (now - it->second >= window)
            it = nohelpSeen.erase(it);
        else
            ++it;

    DLString key = query.toLower();
    if (nohelpSeen.count(key))
        return false;

    nohelpSeen[key] = now;
    return true;
}

const DLString &BugTracker::getDirName(const DLString &msgType) const
{
    // TODO: a bit less yuck.
    if (msgType == "idea") return ideaDir;
    if (msgType == "typo") return typoDir;
    if (msgType == "nohelp") return nohelpDir;
    if (msgType == "bug") return bugDir;
    return DLString::emptyString;
}

const DLString &BugTracker::getFileName(const DLString &msgType) const
{
    if (msgType == "idea") return ideaFile;
    if (msgType == "typo") return typoFile;
    if (msgType == "nohelp") return nohelpFile;
    if (msgType == "bug") return bugFile;
    return DLString::emptyString;
}

void BugTracker::reportMessage(const DLString &msgType, const DLString &authorName, const DLString &message, const DLString &location) const
{
    writeMessage(msgType, authorName, message, location, true);
}

void BugTracker::writeMessage(const DLString &msgType, const DLString &authorName, const DLString &message, const DLString &location, bool toTrello) const
{
    DLString filename = getFileName(msgType);
    DLString dirname = getDirName(msgType);
    if (filename.empty() || dirname.empty())
        return;

    // Compose message for trello checklist.
    DLString mbuf = trelloPrefix(msgType, authorName);
    if (!location.empty())
        mbuf << "[" << location << "]";

    mbuf << "[" << Date::getCurrentTimeAsString("%Y/%m/%d %H:%M") << "] ";
    mbuf << authorName << ": " << message;

    // Create temporary file in a subfolder, for trello sync job to pick up.
    if (toTrello) {
        DLDirectory dir( dreamland->getMiscDir( ), dirname );
        DLFileStream( dir.tempEntry( ) ).fromString( mbuf );
    }
    
    // Log typos normally.
    DLFileAppend( dreamland->getMiscDir( ), filename ).printf(
        "[%s][%s] %s: %s\n", 
        location.c_str(), 
        Date::getCurrentTimeAsString( "%d/%m/%y" ).c_str( ),
        authorName.c_str(), 
        message.c_str());
}

/** "[wN] " for a bug from a player at or over the WAI threshold, else empty.
 *  Short and neutral on purpose: the Trello board is public. */
DLString BugTracker::trelloPrefix(const DLString &msgType, const DLString &authorName) const
{
    if (msgType != "bug")
        return DLString::emptyString;

    PCMemoryInterface *player = PCharacterManager::find(authorName);
    if (!player)
        return DLString::emptyString;

    int count = bug_wai_count(player);
    if (count < BUG_WAI_NUDGE_THRESHOLD)
        return DLString::emptyString;

    DLString prefix;
    prefix << "[w" << count << "] ";
    return prefix;
}

// Unix times of WAI answers and of paid fixes, space-separated. String
// attributes, because int attributes do not survive a remort.
static const DLString WAI_ATTR = "wai_stamps";
static const DLString FIX_ATTR = "bugfix_stamps";
// Unix time of the last bug filed while the gate applied.
static const DLString GATE_ATTR = "bug_gate_last";

static long wai_window_seconds()
{
    return (long)BUG_WAI_WINDOW_DAYS * 24 * 60 * 60;
}

/** Store the stamps, or drop the attribute when none are left. */
static void stamps_write(PCMemoryInterface *player, const DLString &attr, const std::vector<long> &stamps)
{
    if (stamps.empty()) {
        player->getAttributes().eraseAttribute(attr);
        return;
    }

    DLString value;
    for (auto s: stamps) {
        if (!value.empty())
            value << " ";
        value << s;
    }
    player->getAttributes().getAttr<XMLStringAttribute>(attr)->setValue(value);
}

/** Stamps still inside the window. Rewrites the attribute when some expired. */
static std::vector<long> stamps_recent(PCMemoryInterface *player, const DLString &attr)
{
    std::vector<long> recent;
    DLString raw = get_string_attribute(player, attr);
    if (raw.empty())
        return recent;

    long now = dreamland->getCurrentTime();
    std::istringstream in(raw.c_str());
    long stamp;
    bool expired = false;

    while (in >> stamp) {
        if (now - stamp < wai_window_seconds())
            recent.push_back(stamp);
        else
            expired = true;
    }

    if (expired)
        stamps_write(player, attr, recent);

    return recent;
}

static void stamps_record(PCMemoryInterface *player, const DLString &attr)
{
    std::vector<long> stamps = stamps_recent(player, attr);
    stamps.push_back((long)dreamland->getCurrentTime());
    stamps_write(player, attr, stamps);
}

static bool stamps_backfill(PCMemoryInterface *player, const DLString &attr, long when)
{
    long now = dreamland->getCurrentTime();
    if (when > now || now - when >= wai_window_seconds())
        return false;

    std::vector<long> stamps = stamps_recent(player, attr);
    for (auto s: stamps)
        if (s == when)
            return false;

    stamps.push_back(when);
    stamps_write(player, attr, stamps);
    return true;
}

void bug_wai_record(PCMemoryInterface *player)
{
    stamps_record(player, WAI_ATTR);
}

bool bug_wai_backfill(PCMemoryInterface *player, long when)
{
    return stamps_backfill(player, WAI_ATTR, when);
}

int bug_wai_count(PCMemoryInterface *player)
{
    return (int)stamps_recent(player, WAI_ATTR).size();
}

void bug_fix_record(PCMemoryInterface *player)
{
    stamps_record(player, FIX_ATTR);
}

bool bug_fix_backfill(PCMemoryInterface *player, long when)
{
    return stamps_backfill(player, FIX_ATTR, when);
}

int bug_fix_count(PCMemoryInterface *player)
{
    return (int)stamps_recent(player, FIX_ATTR).size();
}

static bool bug_gate_applies(PCMemoryInterface *player)
{
    int wai = bug_wai_count(player);
    return wai >= BUG_GATE_MIN_WAI && wai > BUG_GATE_WAI_PER_FIX * bug_fix_count(player);
}

long bug_gate_wait(PCMemoryInterface *player)
{
    if (player->getAttributes().isAvailable("nobug"))
        return -1;

    if (!bug_gate_applies(player)) {
        // Back under the bar: forget the last gated bug.
        player->getAttributes().eraseAttribute(GATE_ATTR);
        return 0;
    }

    long last = atol(get_string_attribute(player, GATE_ATTR).c_str());
    long left = last + (long)BUG_GATE_HOURS * 60 * 60 - (long)dreamland->getCurrentTime();
    return left > 0 ? left : 0;
}

void bug_gate_filed(PCMemoryInterface *player)
{
    if (!bug_gate_applies(player))
        return;

    DLString now;
    now << (long)dreamland->getCurrentTime();
    player->getAttributes().getAttr<XMLStringAttribute>(GATE_ATTR)->setValue(now);
}
