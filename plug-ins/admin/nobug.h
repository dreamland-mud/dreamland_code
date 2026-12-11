#ifndef NOBUG_H
#define NOBUG_H

#include "xmlattributeticker.h"
#include "xmlattributeplugin.h"
#include "playerattributes.h"

/**
 * 'nobug' penalty: the player may not file bug reports, in game or through the
 * Telegram bridge (help/bugtracker.cpp bug_gate_wait checks the attribute by
 * name). A memory ticker like deny, so it runs out on time for a player who
 * reports only from Telegram and never logs in.
 */
class XMLAttributeNoBug : public XMLAttributeMemoryTicker, public RemortAttribute {
XML_OBJECT;
public:
        typedef ::Pointer<XMLAttributeNoBug> Pointer;

        XMLAttributeNoBug( );

        virtual void start( PCMemoryInterface * ) const;
        virtual void end( PCMemoryInterface * ) const;
};

#endif
