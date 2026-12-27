/* $Id$
 *
 * ruffina, 2004
 */
#include <stdarg.h>
#include <set>

#include "logstream.h"

#include "commandinterpreter.h"
#include "commandbase.h"
#include "character.h"

#include "interp.h"
#include "merc.h"
#include "def.h"

static Character *current_actor = 0;
static long current_serial = 0;
static std::set<Character *> late_reveals;

Character * interpret_actor( )
{
    return current_actor;
}

long interpret_serial( )
{
    return current_serial;
}

void mark_late_reveal( Character *ch )
{
    late_reveals.insert( ch );
}

bool take_late_reveal( Character *ch )
{
    return late_reveals.erase( ch ) > 0;
}

InterpretActorGuard::InterpretActorGuard( Character *ch )
        : saved( current_actor )
{
    // Only an outermost command gets a new serial: typed input reaches commands
    // through InterpretHandler, not interpret(), and a nested call keeps its parent's.
    if (!saved)
        current_serial++;
    current_actor = ch;
}

InterpretActorGuard::~InterpretActorGuard( )
{
    current_actor = saved;
}

bool interpret( Character *ch, const char *line )
{
    InterpretArguments iargs;
    static int phases [] = { 
        CMDP_LOG_INPUT,
        CMDP_GRAB_WORD,
        CMDP_FIND,
        CMDP_LOG_CMD,
        0
    };

    iargs.d = ch->desc;
    iargs.ch = ch;
    iargs.line = line;
    iargs.phases = phases;

    CommandInterpreter::getThis( )->run( iargs );
    
    if (!iargs.pCommand)
        return false;

    if (iargs.pCommand->dispatch( iargs ) == RC_DISPATCH_OK) {
        InterpretActorGuard guard( ch );
        iargs.pCommand->entryPoint( ch, iargs.cmdArgs );
    }

    return true;
}

void interpret_fmt( Character *ch, const char *format, ... ) 
{
    char buf[MAX_STRING_LENGTH];
    va_list ap;

    va_start( ap, format );
    vsnprintf( buf, sizeof(buf), format, ap );
    va_end( ap );
    
    interpret( ch, buf );
}

bool interpret_cmd( Character *ch, const char *cmd, const char *argsFormat, ... )
{
    InterpretArguments iargs;
    static int phases [] = {
        CMDP_FIND,
        0
    };
    char args[MAX_STRING_LENGTH];
    va_list ap;
    
    va_start( ap, argsFormat );
    vsnprintf( args, sizeof(args), argsFormat, ap );
    va_end( ap );

    iargs.d = ch->desc;
    iargs.ch = ch;
    iargs.cmdName = cmd;
    iargs.cmdArgs = args;
    iargs.phases = phases;

    CommandInterpreter::getThis( )->run( iargs );

    if (iargs.pCommand)
        if (iargs.pCommand->dispatch( iargs ) == RC_DISPATCH_OK) {
            InterpretActorGuard guard( ch );
            iargs.pCommand->entryPoint( ch, iargs.cmdArgs );
            return true;
        }

    return false;
}

void interpret_raw( Character *ch, const char *cmd, const char *format, ... ) 
{
    char buf[MAX_STRING_LENGTH];
    va_list ap;
    InterpretArguments iargs;
    static int phases [] = {
        CMDP_FIND,
        0
    };

    va_start( ap, format );
    vsnprintf( buf, sizeof(buf), format, ap );
    va_end( ap );
    
    iargs.d = ch->desc;
    iargs.ch = ch;
    iargs.cmdName = cmd;
    iargs.cmdArgs = buf;
    iargs.phases = phases;

    CommandInterpreter::getThis( )->run( iargs );

    if (iargs.pCommand) {
        InterpretActorGuard guard( ch );
        iargs.pCommand->entryPoint( ch, iargs.cmdArgs );
    }
//    else
//        LogStream::sendWarning( ) << "No command '" << cmd << "' for raw interpret!" << endl;
}

void do_yell( Character *ch, const char *argument )
{
    interpret_raw( ch, "yell", "%s", argument );
}

void do_say( Character *ch, const char *argument )
{
    interpret_raw( ch, "say", "%s", argument );
}


