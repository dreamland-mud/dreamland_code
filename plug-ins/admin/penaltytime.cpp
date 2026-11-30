#include "penaltytime.h"

#include "character.h"
#include "date.h"
#include "act.h"
#include "l10n.h"

// "2 часа 30 минут": the nonzero units, largest first, in the accusative
// the "на"/"for" phrase wants.
static DLString duration( int seconds, Character *ch )
{
    static const int units[] = {
        Date::SECOND_IN_MONTH, Date::SECOND_IN_DAY, Date::SECOND_IN_HOUR, Date::SECOND_IN_MINUTE, 1
    };
    const MultiMessage names[] = {
        _("%1$d месяц%1$I|а|ев"),
        _("%1$d д%1$Iень|ня|ней"),
        _("%1$d час%1$I|а|ов"),
        _("%1$d минут%1$Iу|ы|"),
        _("%1$d секунд%1$Iу|ы|"),
    };
    DLString str;

    for (int i = 0; i < 5; i++) {
        int n = seconds / units[i];

        if (n <= 0)
            continue;

        seconds -= n * units[i];

        if (!str.empty( ))
            str += " ";

        str += fmt( ch, names[i], n );
    }

    return str;
}

DLString penalty_for( int seconds, Character *ch )
{
    if (seconds < 0)
        return fmt( ch, _("навсегда") );

    return fmt( ch, _("на %1$s"), duration( seconds, ch ).c_str( ) );
}

DLString penalty_until( int seconds, time_t until, Character *ch )
{
    if (seconds < 0)
        return fmt( ch, _("навсегда") );

    return fmt( ch, _("до %1$s"), Date::getTimeAsString( until ).c_str( ) );
}
