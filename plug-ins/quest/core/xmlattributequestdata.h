/* $Id: xmlattributequestdata.h,v 1.1.4.5.6.2 2007/09/12 02:48:39 rufina Exp $
 *
 * ruffina, 2003
 */
#ifndef XMLATTRIBUTEQUESTDATA_H
#define XMLATTRIBUTEQUESTDATA_H

#include "xmlinteger.h"
#include "xmlstring.h"
#include "xmllonglong.h"

#include "xmlattributeticker.h"
#include "playerattributes.h"
#include "xmlattributestatistic.h"
#include "scheduledxmlattribute.h"
#include "xmlattributeplugin.h"

class PCharacter;
class PCMemoryInterface;

class XMLAttributeQuestData : 
    public XMLAttributeTimer, 
    public ScheduledXMLAttribute, 
    public ScheduledPCMemoryXMLAttribute,
    public AttributeEventHandler<DeathArguments>,
    public AttributeEventHandler<PromptArguments>,
    public XMLAttributeStatistic
{
XML_OBJECT
public:
    typedef ::Pointer<XMLAttributeQuestData> Pointer;
    
    virtual bool handle( const DeathArguments & ); 
    virtual bool handle( const RemortArguments & ); 
    virtual bool handle( const PromptArguments & ); 

    virtual bool pull( PCharacter * );
    virtual bool pull( PCMemoryInterface * );

    virtual int getTime( ) const;
    virtual void setTime( int );
    void rememberLastQuest(const DLString &);
    int getLastQuestCount(const DLString &) const;
    void setStartTime();
    inline long long getStartTime() const { return startTime.getValue(); }
    bool takesTooLong() const;

protected:
    XML_VARIABLE XMLInteger countdown;
    XML_VARIABLE XMLString lastQuestType;
    XML_VARIABLE XMLInteger lastQuestCount;    
    XML_VARIABLE XMLLongLongNoEmpty startTime;
};

/* The questor's confirmation rule, one copy for every quest giver (the
 * questor, scripted givers through AutoQuest.confirmGate): may client take
 * a quest at all? */
enum {
    QGATE_OK = 0,          // yes
    QGATE_UNCONFIRMED = 1, // not confirmed and past 20 quest victories
    QGATE_NO_DESCR = 2,    // confirmed, but no description
};
int quest_confirm_gate( PCharacter *client );

#endif
