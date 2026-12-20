/* $Id: xmlattributequestdata.cpp,v 1.1.4.6.6.5 2009/03/16 20:35:53 rufina Exp $
 *
 * ruffina, 2003
 */
#include "xmlattributequestdata.h"
#include "quest.h"

#include "date.h"
#include "pcharacter.h"
#include "room.h"
#include "pcharactermanager.h"
#include "dreamland.h"
#include "wiznet.h"
#include "msgformatter.h"
#include "act.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"
#include "lang.h"

int quest_confirm_gate( PCharacter *client )
{
    XMLAttributeQuestData::Pointer attr
        = client->getAttributes( ).getAttr<XMLAttributeQuestData>( "questdata" );

    if (!IS_SET( client->act, PLR_CONFIRMED ))
        return attr->getAllVictoriesCount( ) > 20 ? QGATE_UNCONFIRMED : QGATE_OK;

    DLString descr = client->getDescription( LANG_DEFAULT );
    descr.stripWhiteSpace( );
    return descr.empty( ) ? QGATE_NO_DESCR : QGATE_OK;
}

bool XMLAttributeQuestData::handle( const DeathArguments &args ) 
{
    XMLAttributes *attributes = &(args.pch->getAttributes( ));
    Quest::Pointer quest = attributes->findAttr<Quest>( "quest" );
    
    if (quest) {
        quest->scheduleDestroy( );
        setTime( quest->getDeathTime( args.pch ) );
    }

    return false;
}

bool XMLAttributeQuestData::pull( PCMemoryInterface *pcm ) 
{
    if (pcm->isOnline())
        return false;

    if (!takesTooLong())
        return false;

    XMLAttributes *attributes = &pcm->getAttributes( );
    Quest::Pointer quest = attributes->findAttr<Quest>( "quest" );
    if (!quest)
        return false;

    quest->wiznet( "expired", "started at %d", startTime.getValue());

    attributes->eraseAttribute( "quest" );
    setTime(1);
    PCharacterManager::saveMemory(pcm);
    return false;
}

bool XMLAttributeQuestData::pull( PCharacter *pch ) 
{
    std::basic_ostringstream<char> buf;
    XMLAttributes *attributes = &pch->getAttributes( );
    Quest::Pointer quest = attributes->findAttr<Quest>( "quest" );
    int time = getTime( );
    
    if (time == 0)
        return false;
    if (!quest && attributes->isAvailable( "quest" ))
        return false;

    setTime( --time );

    if (quest) {

        if (time == 0) {
            pch->pecho(_("Время, отведенное на задание, вышло!"));

            // A small consolation for a genuine attempt: if the hero at least
            // tried to find the target (spent a hint via `quest find`), grant one
            // quest point so the effort isn't a total loss. Gated on hint, so
            // taking a quest and idling it out to expiry still pays nothing --
            // no AFK farm, and completing pays many times more anyway.
            if (quest->hint.getValue( ) > 0) {
                pch->addQuestPoints( 1 );
                pch->pecho(_("Но за старание квестор все же начисляет тебе {Y1{x квестовое очко."));
            }

            attributes->eraseAttribute( "quest" );

            time = quest->getFailTime( pch );
            setTime( time );

            // The count suffix moves into the frame as %1$I, so each language
            // brings its own plural rule instead of a Russian ending glued
            // onto a translated word. Delivery stays send_to(buf) rather than
            // pecho: pecho would append its own CRLF where endl appends LF.
            buf << fmt( pch, _("Через %1$d минут%1$Iу|ы| ты можешь снова получить задание."),
                        time ) << endl;
            pch->send_to( buf );

        } else if (time < 6) {
            pch->pecho(_("Поторопись! Время, отведенное на выполнение задания, заканчивается!"));
        }
        
    } else if (time == 0) {
        pch->pecho(_("Теперь ты снова можешь взять задание."));
    }
        
    PCharacterManager::save(pch);
    return false;
}

bool XMLAttributeQuestData::handle( const RemortArguments &args ) 
{
    setTime( 0 );
    lastQuestCount = 0;
    lastQuestType.clear();
    return XMLAttributeStatistic::handle( args );
}

bool XMLAttributeQuestData::handle( const PromptArguments &args ) 
{
    if (args.letter == 't') {
        args.buffer << getTime( );
        return true;
    }
    else
        return false;
}

int XMLAttributeQuestData::getTime( ) const
{
    return countdown.getValue( );
}

void XMLAttributeQuestData::setTime( int value )
{
    countdown.setValue( value );
}

void XMLAttributeQuestData::rememberLastQuest(const DLString &questType)
{
    if (lastQuestType != questType) {
        lastQuestCount = 1;
        lastQuestType = questType;
        return;
    }

    lastQuestCount++;
}

int XMLAttributeQuestData::getLastQuestCount(const DLString &questType) const
{
    if (lastQuestType != questType)
        return 0;

    return lastQuestCount;
}

void XMLAttributeQuestData::setStartTime()
{
    startTime = dreamland->getCurrentTime();
}

bool XMLAttributeQuestData::takesTooLong() const
{
    if (startTime.getValue() <= 0)
        return false;

    long long interval = dreamland->getCurrentTime() - startTime.getValue();
    return interval >= Date::SECOND_IN_WEEK;
}

