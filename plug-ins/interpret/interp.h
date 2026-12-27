/* $Id$
 *
 * ruffina, 2004
 */
#ifndef __INTERP_H__
#define __INTERP_H__

class Character;

bool        interpret        ( Character *ch, const char *line );
void        interpret_fmt        ( Character *ch, const char *format, ... );
void        interpret_raw        ( Character *ch, const char *cmd, const char *format = "", ... );
bool    interpret_cmd        ( Character *ch, const char *cmd, const char *argsFormat, ... );

/*
 * The character whose command is running right now, or 0 between commands.
 * Lets the wait/daze setters tell a char's own command lag from lag that
 * someone else puts on it.
 */
Character * interpret_actor( );

/*
 * Grows by one with every command interpret() runs, so a check made twice
 * inside one command (preRun and run) can tell itself from a repeated one.
 */
long interpret_serial( );

/**
 * Command::visualize marks ch when it dispatches a late_reveal command (cast).
 * The body takes the mark first thing and, if there was one, breaks hiding
 * (reveal_actor) once nothing can refuse the command. interpret_raw skips
 * dispatch, so 'buff' never breaks hiding. Whoever drops a dispatched command
 * instead of running it must take the mark too, or it leaks into ch's next raw cast.
 */
void mark_late_reveal( Character *ch );
bool take_late_reveal( Character *ch );

class InterpretActorGuard {
public:
    InterpretActorGuard( Character *ch );
    ~InterpretActorGuard( );
private:
    Character *saved;
};


void do_say( Character *, const char * );
void do_yell( Character *, const char * );

#endif
