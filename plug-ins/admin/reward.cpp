#include <sstream>

#include "reward.h"
#include "admincommand.h"

#include "class.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "descriptor.h"
#include "act.h"
#include "arg_utils.h"
#include "replay.h"
#include "l10n.h"
#include "bugtracker.h"

static const DLString ATTRNAME = "godreward";

XMLGodReward::XMLGodReward( )
{
}

XMLGodReward::~XMLGodReward( )
{
}

void XMLAttributeGodReward::addReward( int qp, const DLString &reason ) 
{
    XMLGodReward r;
    r.qp = qp;
    r.reason = reason;
    rewards.push_back( r );    
}

void XMLAttributeGodReward::listRewards(ostringstream &buf, Character *viewer) const
{
    XMLVectorBase<XMLGodReward>::const_iterator r;

    for (r = rewards.begin( ); r!= rewards.end( ); r++) {
        buf << "      " << fmt(viewer, _("{Y%1$d{x квестов%1$Iую|ые|ых единиц%1$Iу|ы|"), r->qp)
            << "  " << r->reason << endl;
    }
}

void XMLAttributeGodReward::reward( PCharacter *ch ) 
{
    XMLVectorBase<XMLGodReward>::const_iterator r;
    ostringstream buf;

    buf << fmt(ch, _("{CВ благодарность от богов ты получаешь:{x")) << endl;
    listRewards(buf, ch);
    ch->send_to(buf);
    remember_history_private(ch, buf.str());
    
    for (r = rewards.begin( ); r!= rewards.end( ); r++) {
        ch->addQuestPoints(r->qp);
    }

    rewards.clear();
}

bool XMLAttributeGodReward::isEmpty() const
{
    return rewards.empty();
}

void XMLAttributeGodRewardListenerPlugin::run( int oldState, int newState, Descriptor *d ) 
{
    XMLAttributeGodReward::Pointer attr;
    Character *ch = d->character;

    if (!ch)
        return;
    
    if (newState != CON_PLAYING) 
        return;
   
    PCharacter *pch = ch->getPC(); 
    attr = pch->getAttributes( ).findAttr<XMLAttributeGodReward>( ATTRNAME );
    
    if (!attr)
        return;

    // An empty one (left by an old 'show' or a refused command) would print the
    // thank-you header with nothing under it.
    if (attr->isEmpty()) {
        pch->getAttributes().eraseAttribute(ATTRNAME);
        return;
    }

    attr->reward( pch );
    pch->getAttributes().eraseAttribute(ATTRNAME);
    pch->save();
}


void reward_action(const DLString &constArguments, ostringstream &buf)
{
    PCMemoryInterface *pci;
    DLString arguments = constArguments;
    DLString name = arguments.getOneArgument( );
    DLString qpStr = arguments.getOneArgument( );

    if (name.empty( ) || qpStr.empty( )) {
        buf << "Usage: reward <player> <qp> <reason>" << endl;
        buf << "Usage: reward <player> show" << endl;
        buf << "Usage: reward <player> del" << endl;
        buf << "Usage: reward <player> waistamp [<unixtime>]" << endl;
        buf << "Usage: reward <player> fixstamp [<unixtime>]" << endl;
        return;
    }

    if (!( pci = PCharacterManager::find( name ) )) {
        buf << "Player " << name << " not found." << endl;
        return;
    }

    if (arg_is(qpStr, "del")) {
        pci->getAttributes().eraseAttribute(ATTRNAME);
        PCharacterManager::saveMemory(pci);
        buf << "All pending rewards for " << pci->getName() << " removed." << endl;
        return;
    }

    // WAI and fix stamps, the only writers of the two counters. The Trello
    // tooling sends a bare 'waistamp' after a 0 qp close on the Bugs or Typos
    // card (not idea replies, info requests or any other 0 qp reward) and a bare
    // 'fixstamp' after a paid close there. With a unix time it is the one-off
    // backfill: idempotent, a stamp already there, in the future or outside the
    // window is skipped.
    if (qpStr == "waistamp" || qpStr == "fixstamp") {
        bool wai = qpStr == "waistamp";
        const char *label = wai ? "WAI" : "Fix";
        DLString whenStr = arguments.getOneArgument();

        if (whenStr.empty()) {
            if (wai)
                bug_wai_record(pci);
            else
                bug_fix_record(pci);
        } else {
            long when;
            try {
                when = whenStr.toLong();
            } catch (const ExceptionBadType& e) {
                buf << "Usage: reward <player> " << qpStr << " [<unixtime>]" << endl;
                return;
            }

            bool added = wai ? bug_wai_backfill(pci, when) : bug_fix_backfill(pci, when);
            if (!added) {
                buf << label << " stamp " << whenStr << " skipped for " << pci->getName()
                    << " (present, future or outside the window), "
                    << (wai ? bug_wai_count(pci) : bug_fix_count(pci)) << " in window." << endl;
                return;
            }
        }

        buf << label << " stamp added for " << pci->getName() << ", "
            << (wai ? bug_wai_count(pci) : bug_fix_count(pci)) << " in window";

        // saveMemory reports nothing back: an unloadable profile is only logged
        // ("saveMemory: cannot load profile"). The stamp still rides the memory
        // record into the next login, which saves it.
        if (pci->isOnline()) {
            pci->getPlayer()->save();
            buf << ", saved." << endl;
        } else {
            PCharacterManager::saveMemory(pci);
            buf << ", offline profile saved unless the log says it could not load." << endl;
        }
        return;
    }

    // Read-only paths use findAttr: getAttr would plant an empty reward that the
    // login listener then hands over.
    if (arg_is_show(qpStr)) {
        XMLAttributeGodReward::Pointer pending = pci->getAttributes().findAttr<XMLAttributeGodReward>(ATTRNAME);
        if (!pending || pending->isEmpty()) {
            buf << "No pending rewards for " << pci->getName() << "." << endl;
            return;
        }

        buf << "Награды для персонажа " << pci->getName() << ":" << endl;
        pending->listRewards(buf);
        return;
    }

    int qp;
    try {
        qp = qpStr.toInt( );
    } catch (const ExceptionBadType& e) {
        buf << "Quest point amount expected, got '" << qpStr << "'." << endl;
        return;
    }

    XMLAttributeGodReward::Pointer attr = pci->getAttributes().getAttr<XMLAttributeGodReward>(ATTRNAME);
    attr->addReward(qp, arguments);
    buf << "Reward of " << qp << " qp set for " << pci->getName()
        << ", reason: " << arguments << "." << endl;

    // Online players get it straight away; everyone else on their next login.
    if (pci->isOnline()) {
        PCharacter *vict = pci->getPlayer();
        attr->reward(vict);
        vict->getAttributes().eraseAttribute(ATTRNAME);
        vict->save();
    } else {
        PCharacterManager::saveMemory(pci);
        buf << "Player is offline, the reward waits for their next login." << endl;
    }
}

CMDADM( ireward )
{
    ostringstream buf;

    reward_action( constArguments, buf );
    ch->send_to( buf );
}
    
