#ifndef ACCOUNTWALL_H
#define ACCOUNTWALL_H

#include <time.h>
#include "dlstring.h"

/*
 * The account wall (accounts roadmap Phase 7.2). From the deadline in
 * config/accounts.json on, a mortal character without an account does not
 * enter the world until it links one: the nanny walks it through the link
 * after the password, the backdoor refuses it. A brand-new character plays its
 * first session (creation to quit or droplink) and meets the wall at the next
 * login. Login is blocked, a character is never deleted.
 */

// Midnight (server time) of wall.deadline, or 0 when none is set.
time_t account_wall_deadline();

// True when the wall stands in front of this character now: no account,
// below immortal trust, and the deadline has passed -- or the name is on the
// wall.drill list, which raises the wall early for a test character only and
// can never lower it. Never up while account linking itself is closed.
bool account_wall_applies(const DLString &charName);

#endif
