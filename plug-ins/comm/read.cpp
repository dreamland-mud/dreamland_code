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

    // The number prefix ('2.book') is taken from the first word only; the
    // rest is re-joined word by word, which strips quotes and extra spaces.
    argument = one_argument( argument, arg1 );
    number = number_argument( arg1, arg2 );

    DLString first = arg2, phrase = arg2, glued = arg2;
    int words = 1;

    while (*argument) {
        argument = one_argument( argument, arg1 );
        if (arg1[0] == '\0')
            break;
        phrase << " " << arg1;
        glued << arg1;
        words++;
    }

    // The whole phrase first, so 'read in back' finds the node keyworded
    // 'in back' instead of whatever 'in' prefixes. Page keywords are one
    // token ('page1 страница1') and screen reader users type 'page 1':
    // retry with the words glued, then with the first word alone.
    if (do_look_extradescr( ch, phrase.c_str( ), number ))
        return;

    if (words > 1
        && (do_look_extradescr( ch, glued.c_str( ), number )
            || do_look_extradescr( ch, first.c_str( ), number )))
        return;

    ch->pecho( _("Ты не видишь этого тут.") );
}
