#ifndef SANDBOXSERVLET_H
#define SANDBOXSERVLET_H

#include "schedulertaskroundplugin.h"
#include "eventbus.h"
#include "plugin.h"

/* Ends an idle /api/sandbox session, and any live one when the comm plugin
 * unloads: the session's capture buffer lives in this .so. */
class SandboxReaper : public SchedulerTaskRoundPlugin {
public:
    typedef ::Pointer<SandboxReaper> Pointer;

    virtual void run( );
    virtual int getPriority( ) const;

protected:
    virtual void destruction( );
};

/* Ends a live session before any plugin unloads. By the time comm itself goes,
 * feniaroot is gone and extracting the actor segfaults (live, 2026-12-21). */
class SandboxReloadListener : public Plugin, public EventHandler {
public:
    typedef ::Pointer<SandboxReloadListener> Pointer;

    virtual void initialization( );
    virtual void destruction( );
    virtual void handleEvent( const type_index &eventType, const Event &event ) const;
};

#endif
