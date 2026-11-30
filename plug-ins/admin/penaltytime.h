#ifndef PENALTYTIME_H
#define PENALTYTIME_H

#include "dlstring.h"

class Character;

// Penalty times as the punished player reads them, in their language.
// seconds is the penalty length, -1 for forever.

// "на 2 часа" / "for 2 hours" / "навсегда".
DLString penalty_for( int seconds, Character *ch );

// "до <date>" / "until <date>" / "навсегда"; until is the unix end time.
DLString penalty_until( int seconds, time_t until, Character *ch );

#endif
