#ifndef FADEOPENER_H
#define FADEOPENER_H

class Character;

/**
 * The character whose outermost command was dispatched while faded, and the
 * interpret_serial() that command runs under. Fenia reads the pair as
 * ch.fadeBroken (fade+ sudden death reroll): by the time a skill rolls, fade
 * is either stripped already (Command::visualize) or about to be (set_fighting).
 */
extern Character *fade_broken_by;
extern long fade_broken_serial;

/**
 * True once, for the body of a late_reveal command that has just been dispatched
 * for ch: the body must call reveal_actor when its own refusals are over. False
 * for interpret_raw, which skips dispatch and so never breaks hiding ('buff').
 * Take it first thing in run( ), so a refused command leaves nothing behind.
 */
bool take_late_reveal( Character *ch );

/** Out of hide and fade, and out of improved invisibility. */
void reveal_actor( Character *ch );

#endif
