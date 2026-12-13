/* $Id: xmlattributereward.cpp,v 1.1.2.2.6.2 2010-09-01 21:20:44 rufina Exp $
 *  
 * ruffina, 2003
 */

#include <sstream>
#include <string.h>

#include "xmlattributereward.h"
#include "xmlattributeglobalquest.h"
#include "player_exp.h"
#include "class.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "pcmemoryinterface.h"
#include "descriptor.h"
#include "dreamland.h"
#include "msgformatter.h"
#include "act.h"
#include "l10n.h"

static const char * const BOLD = "{Y";
static const char * const NORMAL = "{y";

XMLReward::XMLReward( )
{
}

XMLReward::~XMLReward( )
{
}

bool XMLReward::isEmpty( ) const
{
    return !(gold.getValue( ) > 0 
            || qpoints.getValue( ) > 0
            || practice.getValue( ) > 0
            || restring.getValue( ) > 0
            || experience.getValue( ) > 0
            );
}

void XMLAttributeReward::addReward( const XMLReward &r ) 
{
    rewards.push_back( r );    
}

void XMLAttributeReward::reward( PCharacter *ch ) 
{
    XMLVectorBase<XMLReward>::iterator r;
    const char *offset = "            ";
    int c;

    for (r = rewards.begin( ); r!= rewards.end( ); ) {
        if (r->isEmpty( )) {
            r = rewards.erase( r );
            continue;
        }

        // One buffer per reward, so a second pending reward does not reprint the first.
        ostringstream buf;
        buf << r->reason.getForLang(viewerLang(ch)) << endl;

        // The line break stays outside the format string: %I scans its slot list
        // until a terminator (msgformatter.cpp:341-352), and \r is not one, so a
        // trailing \r\n lands INSIDE the last slot and only prints for counts of
        // 0, 5+ and 11-15. The experience line below is safe because the space
        // after its slots ends the scan.
        c = r->gold;
        if (c > 0) {
            ch->gold += c;
            buf << fmt(ch, _("%1$s%2$s%3$4d %4$sзолот%3$Iую|ые|ых монет%3$Iу|ы|"),
                     offset, BOLD, c, NORMAL ) << "\r\n";
        }

        c = r->qpoints;
        if (c > 0) {
            ch->addQuestPoints(c);
            buf << fmt(ch, _("%1$s%2$s%3$4d %4$sквестов%3$Iую|ые|ых едини%3$Iцу|цы|ц"),
                     offset, BOLD, c, NORMAL ) << "\r\n";
        }

        c = r->practice;
        if (c > 0) {
            ch->practice += c;
            buf << fmt(ch, _("%1$s%2$s%3$4d %4$sпрактик%3$Iу|и|"),
                      offset, BOLD, c, NORMAL ) << "\r\n";
        }

        c = r->experience;
        if (c > 0) {
            Player::gainExp(ch, c);
            buf << fmt(ch, _("%1$s%2$s%3$4d %4$sочк%3$Iо|а|ов опыта\r\n"),
                     offset, BOLD, c, NORMAL );
        }
        
        if (!dreamland->isShutdown( ))
            ch->pecho( "%s%s{x", NORMAL, buf.str( ).c_str( ) );
        r = rewards.erase( r );
    }
}


void XMLAttributeRewardListenerPlugin::run( int oldState, int newState, Descriptor *d ) 
{
    XMLAttributeReward::Pointer attr;
    Character *ch = d->character;

    if (!ch)
        return;
    
    if (newState != CON_PLAYING) 
        return;
    
    attr = ch->getPC( )->getAttributes( ).findAttr<XMLAttributeReward>( "reward" );
    
    if (!attr)
        return;

    attr->reward( ch->getPC( ) );
}

void gquest_reward_char( PCMemoryInterface *pcm, XMLReward &r ) 
{
    XMLAttributeGlobalQuest::Pointer attribute;
    XMLAttributeReward::Pointer attr;
    
    attribute = pcm->getAttributes( ).getAttr<XMLAttributeGlobalQuest>( "gquest" ); 

    if (attribute && attribute->getNoExp( ) == true) 
        r.experience = 0;

    attr = pcm->getAttributes( ).getAttr<XMLAttributeReward>( "reward" );
    attr->addReward( r );
    
    if (pcm->isOnline( )) 
        attr->reward( pcm->getPlayer( ) );

    PCharacterManager::saveMemory( pcm );
}
