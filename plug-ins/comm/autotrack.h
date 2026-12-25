#ifndef AUTOTRACK_H
#define AUTOTRACK_H

#include "plugin.h"

/** Plugs the sniff of config autotrack into movement while this library is loaded. */
class AutotrackPlugin : public Plugin {
public:
    virtual void initialization( );
    virtual void destruction( );
};

#endif
