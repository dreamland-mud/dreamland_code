/* $Id$
 *
 * ruffina, 2004
 */
#ifndef __COMMUNICATIONCHANNEL_H__
#define __COMMUNICATIONCHANNEL_H__

#include "xmlinteger.h"
#include "xmlenumeration.h"
#include "command.h"

/** Percent of letters a drunk tongue trips over: the modifier of the
 *  'slurred speech' affect (Fenia utils/drugs), capped at 40. 0 when sober. */
int slur_percent( Character *ch );

/** Slur plain text (no color tags): each letter, with pct percent chance,
 *  swaps with the next letter or is said twice. */
DLString slur_text( const DLString &src, int pct );

class CommunicationChannel : public virtual Command {
XML_OBJECT
public:
    typedef ::Pointer<CommunicationChannel> Pointer;
    
    CommunicationChannel( );
    virtual ~CommunicationChannel( );

    virtual bool saveCommand() const;

    inline long long getOff( ) const;
    bool canHear( Character * ) const;

protected:
    virtual bool checkIsolator( Character *, Character * ) const;

    /** True when the listener ignores the speaker: the listener's 'ignore'
     *  attribute (Fenia command 'ignore') names the speaker or another
     *  character of the speaker's account. Mobs and immortal speakers are
     *  never ignored. */
    bool checkIgnore( Character *speaker, Character *listener ) const;

    /** True when applyGarble turns this speaker's line into gibberish:
     *  the channel garbles and the speaker has the garble affect. */
    bool garblesMagic( Character * ) const;
    /** Slur percent applyGarble uses for this speaker's line: 0 when the
     *  channel does not garble, the speaker is sober or garble wins. */
    int slurLevel( Character * ) const;
    virtual void applyGarble( Character *, DLString & ) const;

    // Neutralize player-injected web/command tags ({hc, {hh, ...) in channel text
    // so they can't reach other players' screens as clickable commands: the tag is
    // dropped, the label and colours are kept. Mirrors what title.cpp does for
    // player titles. Applied to the message only, never the server format.
    void stripWeb( Character *, DLString & ) const;

    /** Resolve a channels.xml message in the reader's own language. Every message
     *  taken straight from the XML has to go through here, not to pecho raw. */
    DLString localized( const DLString &format, Character *reader ) const;

    /** The same message in English, for the Discord stream. */
    DLString localizedEn( const DLString &format ) const;

    virtual DLString outputVict( Character *, Character *, const DLString &, const DLString & ) const;
    virtual DLString outputChar( Character *, Character *, const DLString &, const DLString & ) const;
    virtual DLString outputSelf( Character *, const DLString &, const DLString & ) const;
    virtual void postOutput( Character *outputTo, const DLString &message, Character *speaker ) const;

    /** The coarse bucket a chat frame from this channel carries: room,
     *  personal, area, world, race, group. A panel files a channel it has
     *  never heard of by this, so it is answered by the class and not listed
     *  anywhere per channel. World is the default because most channels are. */
    virtual DLString webKind( ) const;

    /** Where the speaker is, in the recipient's language -- only the area
     *  channel has anything to say here, and a frame from anywhere else
     *  carries no area at all. */
    virtual DLString webArea( Character *to, Character *from ) const;

    XML_VARIABLE XMLFlagsNoEmpty off;
    XML_VARIABLE XMLBooleanNoFalse garble, isolate, deafen, hook, ooc;
    XML_VARIABLE XMLIntegerNoEmpty trustSpeak, trustHear;
    XML_VARIABLE XMLEnumeration positionOther;
};

inline long long CommunicationChannel::getOff( ) const
{
    return off.getValue( );
}

#endif
