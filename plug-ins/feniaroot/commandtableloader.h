#ifndef COMMANDTABLELOADER_H
#define COMMANDTABLELOADER_H

#include "xmltableloaderplugin.h"


/** 
 * A loader that can load/save a single command and also load and instantiate 
 * all commands from XMLs in a catalog. This specific implementation loads
 * from 'commands/fenia' folder.
*/

TABLE_LOADER_DECL(CommandTableLoader)

/**
 * Detect-only check, registered after CommandTableLoader so it runs once the
 * Fenia DB is recovered and every commands/fenia element is loaded and linked:
 * at boot and on every feniaroot reload (which a reload of any plugin feniaroot
 * depends on, e.g. command, triggers too). A CommandElement has only the C++
 * "under construction" placeholder, so one without a Fenia runFunc is broken
 * for players. The usual cause is a moved wrapper id (getID() follows the help
 * id), which linkAux skips without a word. Logs and screams, repairs nothing.
 */
class FeniaCommandBindingCheck : public Plugin {
public:
    virtual void initialization( );
    virtual void destruction( );
};

#endif
