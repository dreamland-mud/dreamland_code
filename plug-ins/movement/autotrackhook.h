#ifndef AUTOTRACKHOOK_H
#define AUTOTRACKHOOK_H

class Character;

/**
 * The sniff of config autotrack, for movement, which can't link the comm plugin.
 * The comm plugin sets the hook on load and must reset it to NULL on unload.
 * Called on a step or a jump that shows the walker the new room, after the room
 * has seen the walker arrive.
 */
typedef void (*AutotrackHook)( Character * );
extern AutotrackHook autotrack_hook;

#endif
