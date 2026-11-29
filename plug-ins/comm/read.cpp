#include "commandtemplate.h"
#include "character.h"
#include "loadsave.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"

bool do_look_extradescr( Character *ch, const char *arg, int number );

/*-------------------------------------------------------------------------
 * 'read' command 
 *-------------------------------------------------------------------------*/
CMDRUNP( read )
{
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];
    int number;

    if (eyes_blinded( ch )) {
        eyes_blinded_msg( ch );
        return;
    }

    // The whole phrase goes to the extra-description lookup, so 'read in back'
    // finds the node keyworded 'in back' instead of whatever 'in' prefixes.
    // The number prefix ('2.book') is taken from the first word only; the rest
    // is re-joined word by word, which strips quotes and extra spaces.
    argument = one_argument( argument, arg1 );
    number = number_argument( arg1, arg2 );

    while (*argument) {
        argument = one_argument( argument, arg1 );
        if (arg1[0] == '\0')
            break;
        if (strlen( arg2 ) + strlen( arg1 ) + 2 > sizeof( arg2 ))
            break;
        strcat( arg2, " " );
        strcat( arg2, arg1 );
    }

    if (!do_look_extradescr( ch, arg2, number ))
        ch->pecho( _("Ты не видишь этого тут.") );
}
