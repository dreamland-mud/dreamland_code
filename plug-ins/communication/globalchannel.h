/* $Id$
 *
 * ruffina, 2004
 */
#ifndef __GLOBALCHANNEL_H__
#define __GLOBALCHANNEL_H__

#include <list>
#include "communicationchannel.h"

class GlobalChannel : public virtual CommunicationChannel {
XML_OBJECT    
public:
    typedef ::Pointer<GlobalChannel> Pointer;
    typedef list<Character *> Listeners;
    
    GlobalChannel( );

    virtual void run( Character *, const DLString & );

protected:
    void writeOffThrough( Character * ) const;
    virtual bool canTalkGlobally( Character * ) const;
    virtual void findListeners( Character *, Listeners & ) const = 0;
    virtual bool isGlobalListener( Character *, Character * ) const;
    /** Does a listener's ignore list mute this channel? Room channels say
     *  no: one can simply walk away from a speaker in the same room. */
    virtual bool honorsIgnore( ) const;
    virtual void triggers( Character *, const DLString & ) const;

    virtual bool checkNoChannel( Character * ) const;
    virtual bool checkConfirmed( Character * ) const;
    virtual bool checkSoap( Character * ) const;

    virtual bool needOutputSelf( Character * ) const;
    virtual bool needOutputOther( Character * ) const;

    /** Old-man noise for this line: an index into the config/aging.json word
     *  lists, or -1. Rolled once per line, on channels with grumble set. */
    virtual int grumbleRoll( Character * ) const;
    /** The interjection appended to the reader's copy, in the reader's language,
     *  slurred at the given percent (the speaker's slurLevel, 0 = sober). */
    DLString grumbleText( int, Character *, int ) const;

    /** Hand the line to the global trigger onChannelTranslate when this
     *  channel offers machine translation and someone who heard it asked
     *  for one (config translate). */
    void translationTrigger( Character *, const DLString &arg, const DLString &line,
                             const Listeners & ) const;

    XML_VARIABLE XMLBooleanNoFalse soap, nochannel, deafenOther;
    XML_VARIABLE XMLBooleanNoFalse quiet, nomob, confirmed, dig, grumble;
    XML_VARIABLE XMLBooleanNoFalse aitranslate;

    XML_VARIABLE XMLStringNoEmpty msgSelf, msgOther, msgSelfNoarg, msgOtherNoarg;
    XML_VARIABLE XMLStringNoEmpty msgSelfMild, msgOtherMild;
    XML_VARIABLE XMLStringNoEmpty msgNochan, msgListEmpty;
    XML_VARIABLE XMLStringNoEmpty msgOn, msgOff;
    XML_VARIABLE XMLStringNoEmpty msgDisable;

    XML_VARIABLE XMLIntegerNoEmpty manaPercent;
};

#endif
