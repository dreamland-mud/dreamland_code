/* $Id$
 *
 * ruffina, 2004
 */
#ifndef BUGTRACKER_H
#define BUGTRACKER_H

#include "oneallocate.h"
#include "xmlconfigurableplugin.h"
#include "xmlvariablecontainer.h"
#include "xmlstring.h"

#include <map>

class PCharacter;
class PCMemoryInterface;

class BugTracker : public OneAllocate, 
                   public XMLConfigurablePlugin, 
                   public virtual XMLVariableContainer 
{
XML_OBJECT    
public:
    BugTracker( );
    virtual ~BugTracker( );
    
    void reportNohelp( PCharacter *ch, const DLString &txt ) const;
    /** A miss some fallback answered: logged to the nohelp file with a tag
     *  naming the fallback ([fz] a guess or a numbered list, [wa]/[wr]/[wm]/[wo]
     *  a zone, room, mob or object name, [aq] an area quest number, [cmd] a
     *  command name) for analysis, never queued for Trello. */
    void reportNohelpAnswered( PCharacter *ch, const DLString &txt, const DLString &tag = "fz" ) const;
    void reportMessage(const DLString &msgType, PCharacter *ch, const DLString &message) const;
    void reportMessage(const DLString &msgType, const DLString &authorName, const DLString &message, const DLString &location = DLString::emptyString) const;

protected:
    DLString trelloPrefix(const DLString &msgType, const DLString &authorName) const;
    const DLString &getDirName(const DLString &msgType) const;
    const DLString &getFileName(const DLString &msgType) const;
    bool nohelpWorthTrello(PCharacter *ch, const DLString &txt) const;
    void writeMessage(const DLString &msgType, const DLString &authorName, const DLString &message, const DLString &location, bool toTrello) const;

    XML_VARIABLE XMLString bugFile;
    XML_VARIABLE XMLString ideaFile;
    XML_VARIABLE XMLString typoFile;
    XML_VARIABLE XMLString nohelpFile;
    XML_VARIABLE XMLString typoDir;
    XML_VARIABLE XMLString nohelpDir;
    XML_VARIABLE XMLString ideaDir;
    XML_VARIABLE XMLString bugDir;

    // Lowercased nohelp query -> last time it was queued for Trello.
    mutable std::map<DLString, time_t> nohelpSeen;
};

extern BugTracker *bugTracker;

/**
 * Working-as-intended answers: a 0 qp close on the Bugs or Typos Trello card
 * (bug or typo WAI, not-a-typo, design-declined). trello-item.sh stamps each one
 * through 'ireward <player> waistamp'; no other 0 qp reward counts. From the
 * threshold on, inside the window, 'bug' points the player at help and the latest
 * change before filing, and the Trello item gets a "[wN] " prefix. Nobody is
 * blocked from reporting.
 */
static const int BUG_WAI_NUDGE_THRESHOLD = 3;
static const int BUG_WAI_WINDOW_DAYS = 30;

/** Stamp one WAI answer on the player, now. */
void bug_wai_record(PCMemoryInterface *player);
/** One-off backfill of an answer given at unix time 'when'. False (nothing
 *  written) when it is outside the window, in the future or already stamped. */
bool bug_wai_backfill(PCMemoryInterface *player, long when);
/** WAI answers within the window. Drops expired stamps from the attribute. */
int bug_wai_count(PCMemoryInterface *player);

/**
 * Paid fixes: a close with a qp reward on the Bugs or Typos Trello card.
 * trello-item.sh stamps each through 'ireward <player> fixstamp', same window
 * as the WAI stamps. They only weigh against WAI answers in the bug gate.
 */
void bug_fix_record(PCMemoryInterface *player);
bool bug_fix_backfill(PCMemoryInterface *player, long when);
int bug_fix_count(PCMemoryInterface *player);

/**
 * Bug gate. A player with BUG_GATE_MIN_WAI or more WAI answers in the window,
 * and more than BUG_GATE_WAI_PER_FIX of them per paid fix, files one bug per
 * BUG_GATE_HOURS. Count alone never gates: heavy reporters also send real bugs.
 * A 'nobug' penalty (admin plugin) bars bug reports outright.
 */
static const int BUG_GATE_MIN_WAI = 10;
static const int BUG_GATE_WAI_PER_FIX = 3;
static const int BUG_GATE_HOURS = 24;

/** 0: may file now. -1: barred by nobug. Else seconds until the next bug. */
long bug_gate_wait(PCMemoryInterface *player);
/** Note a bug just filed, for the gate. Writes only while the gate applies. */
void bug_gate_filed(PCMemoryInterface *player);

#endif
