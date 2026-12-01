#include "commandtableloader.h"
#include "commandmanager.h"
#include "commandelement.h"
#include "wrapperbase.h"
#include "idcontainer.h"
#include "feniamanager.h"
#include "fenia/register-impl.h"
#include "messengers.h"
#include "logstream.h"
#include "dreamland.h"
#include "merc.h"

#include "def.h"


TABLE_LOADER_IMPL(CommandTableLoader, "commands/fenia", "Command");

/** True when players running this command reach a Fenia runFunc, the same
 *  lookup WrappedCommand::feniaOverride does. */
static bool command_has_run_func( CommandElement *cmd )
{
    WrapperBase *base = cmd->getWrapper( );
    if (!base)
        return false;

    static Scripting::IdRef runFuncId( "runFunc" );
    Scripting::Register method;
    return base->triggerFunction( runFuncId, method );
}

void FeniaCommandBindingCheck::initialization( )
{
    // A buildplot boot (area round trip) runs on a wiped Fenia DB: nothing is bound.
    if (!FeniaManager::wrapperManager || dreamland->hasOption( DL_BUILDPLOT ))
        return;

    DLString unbound;

    for (auto &cmd: commandManager->getCommands( )) {
        CommandElement *element = cmd.getDynamicPointer<CommandElement>( );
        if (!element || command_has_run_func( element ))
            continue;

        LogStream::sendError( ) << "Fenia command: no runFunc for " << element->getName( )
                                << " (wrapper " << (element->wrapper ? "found" : "missing")
                                << ", id " << element->getID( ) << "), players get the placeholder" << endl;

        if (!unbound.empty( ))
            unbound << ", ";
        unbound << element->getName( );
    }

    if (unbound.empty( ))
        return;

    send_discord_wiznet(
        DLString( "Fenia commands with no runFunc, players get 'under construction': " ) + unbound
        + ". A help id change moves the wrapper id. Redeploy command/<name>/runFunc." );
}

void FeniaCommandBindingCheck::destruction( )
{
}
