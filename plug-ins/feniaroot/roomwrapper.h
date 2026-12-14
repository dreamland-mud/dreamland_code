/* $Id: roomwrapper.h,v 1.1.4.8.6.2 2009/11/04 03:24:33 rufina Exp $
 *
 * ruffina, 2004
 */

#ifndef _ROOMWRAPPER_H_
#define _ROOMWRAPPER_H_

// MOC_SKIP_BEGIN
#include "lex.h"
#include "scope.h"
#include "xmlregister.h"
#include "exceptions.h"
// MOC_SKIP_END
#include "pluginwrapperimpl.h"

class Room;

class RoomWrapper : public PluginWrapperImpl<RoomWrapper>
{
XML_OBJECT
NMI_OBJECT
public:
    typedef ::Pointer<RoomWrapper> Pointer;

    RoomWrapper( );
    virtual ~RoomWrapper( );

    virtual void setSelf( Scripting::Object * );
    virtual void extract( bool );
    virtual WrapperBase *templateBase( ) const;
    void setTarget( Room *r );
    void checkTarget( ) const ;
    Room * getTarget( ) const;
    /** True when no room holds this wrapper: offline or dead. */
    bool isOrphan( ) const;

private:
    /** A private copy's wrapper holds a reference to itself while the copy
     *  lives: nothing else does until a script stores a field on it, and the
     *  Fenia GC would free it, losing trigger dispatch for the room. Not saved:
     *  re-made when a room links the wrapper, dropped on extract. */
    void pin( );

    Room *target;
    Scripting::Register anchor;
};

#endif 
