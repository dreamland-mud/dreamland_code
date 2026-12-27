/* $Id: corder.cpp,v 1.1.2.14.6.6 2009/01/01 20:07:46 rufina Exp $
 *
 * ruffina, 2004
 * logic based on 'do_order' from DreamLand 2.0
 */

#include "corder.h"
#include "commandinterpreter.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "pcharacter.h"
#include "npcharacter.h"
#include "room.h"
#include "commonattributes.h"
#include "interp.h"
#include "follow_utils.h"
#include "arg_utils.h"
#include "loadsave.h"
#include "act.h"

#include "merc.h"
#include "def.h"
#include "morphology.h"
#include "l10n.h"
#include "player_utils.h"
#include "../loadsave/behavior_utils.h"
#include "fenia_utils.h"

static bool mprog_cantorder(Character *victim, Character *master, const char *cmdName, const char *cmdArgs)
{
    FENIA_CALL(victim, "CantOrder", "Css", master, cmdName, cmdArgs);
    FENIA_NDX_CALL(victim->getNPC(), "CantOrder", "CCss", victim, master, cmdName, cmdArgs);
    return false;
}

// The order text as typed, before it is read as a command: a follower may take
// words of its own (a Beastmaster's 'guard', 'hunt', 'heel' stances). Shop pets
// take them from behavior pet; every other follower (a tamed wolf, a zombie, a
// charmed guard) from the global onPreOrder trigger, since behaviors dispatch
// from the prototype only. True: the order was taken, and the handler told the master.
static bool mprog_preorder(Character *victim, Character *master, const char *text)
{
    if (behavior_trigger(victim, "PreOrder", "CCs", victim, master, text))
        return true;

    if (gprog("onPreOrder", "CCs", victim, master, text))
        return true;

    FENIA_CALL(victim, "PreOrder", "Cs", master, text);
    FENIA_NDX_CALL(victim->getNPC(), "PreOrder", "CCs", victim, master, text);
    return false;
}

static void mprog_order(Character *victim, Character *master, const char *cmdName, const char *cmdArgs)
{
    FENIA_VOID_CALL(victim, "Order", "Css", master, cmdName, cmdArgs);
    FENIA_NDX_VOID_CALL(victim->getNPC(), "Order", "CCss", victim, master, cmdName, cmdArgs);
}


COMMAND(COrder, "order")
{
    Character *victim;
    InterpretArguments iargs;
    DLString argTarget, argOrder;
    DLString argument = constArguments;
    
    argTarget = argument.getOneArgument( );
    argOrder = argument;
    
    if (!ch->getPC()) {
        ch->pecho(_("Эта команда не для тебя."));
        return;
    }

    if (argTarget.empty( ) || argOrder.empty( )) {
        ch->pecho( _("Приказать кому и что?") );
        return;
    }

    if (IS_CHARMED(ch)) {
        ch->pecho( _("Ты можешь только принимать приказы, а не отдавать их.") );
        return;
    }
    
    if (arg_is_all(argTarget)) {
        ch->pecho( _("Ты не можешь отдать приказ всем сразу.") );
        return;
    }
    
    victim = get_char_room(ch, argTarget, FFIND_FOR_ORDER|FFIND_INVISIBLE);

    if (!victim) {
        // Check if it's an order for non-charmed mob that follows you, e.g. a knight horse.
        Character *followerSameRoom = get_char_room(ch, argTarget, FFIND_FOLLOWER | FFIND_INVISIBLE); 
        if (followerSameRoom) {
            ch->pecho(_("%1$^C1 следу%1$nет|ют за тобой, но не подчиня%1$nется|ются твоим приказам."), followerSameRoom);
            return;
        }

        // See if we have a group member elsewhere in the world.
        Character *followerWorld = get_char_world(ch, argTarget, FFIND_FOLLOWER | FFIND_INVISIBLE);
        if (followerWorld) {
            ch->pecho(_("Твой последователь должен быть рядом с тобой."));
            if (!ch->is_npc() && followerWorld->is_npc()) {
                // Ask in the owner's language: the gtell line is echoed back as said.
                interpret_raw(ch, "gtell", lmsg(Player::lang(ch), "where are you?", "где ты?", "де ти?"));
            }
        } else {
            ch->pecho(_("Среди твоих последователей такого нет."));
        }

        return;
    }

    if (mprog_preorder(victim, ch, argOrder.c_str()))
        return;

    // Lookup a matching command.
    interpretOrder( victim, iargs, argOrder );

    if (!iargs.pCommand) {
        ch->pecho(_("Похоже, такой команды не существует."));
        return;
    }

    // Check if command flags allow it to be ordered. Display verbose error message.
    int rc = iargs.pCommand->properOrder(victim);
    if (rc != RC_ORDER_OK) {
        switch (rc) {
            default:
            case RC_ORDER_ERROR:
                ch->pecho(_("Эту команду невозможно приказать."));
                break;
            case RC_ORDER_NOT_FIGHTING:
                ch->pecho(_("Эту команду можно приказать только в бою."));
                break;
            case RC_ORDER_NOT_PLAYER:
                ch->pecho(_("Эту команду можно приказать только игрокам."));
                break;
            case RC_ORDER_NOT_THIEF:
                ch->pecho(_("Эту команду можно приказать только ворам."));
                break;                
        }

        return;
    }

    // Check if victim can perform the command. Display verbose failure message to the master.
    rc = iargs.pCommand->dispatchOrder(iargs);
    if (rc != RC_DISPATCH_OK) {        
        // The master is the one reading every message in this block, so the
        // follower's name is picked in the master's language. Syntax::noun()
        // itself is language-agnostic: it takes the last word carrying a
        // Flexer pad, else simply the last word ("dog" out of "a hunting dog").
        lang_t lang = viewerLang(victim->master);
        DLString victName = victim->is_npc()
            ? Syntax::noun(victim->getNPC()->getShortDescr(lang))
            : victim->getNameP('1', lang);

        switch (rc) {
            case RC_DISPATCH_AFK:
                victim->master->pecho(_("%1$^C1 не сможет выполнить эту команду, находясь в режиме AFK ('отошел')."), victim);
                break;

            case RC_DISPATCH_PENALTY:
                victim->master->pecho(_("%1$^C1 наказан%1$Gо||а богами и не может выполнить эту команду."), victim);
                break;

            case RC_DISPATCH_GHOST:
                victim->master->pecho(_("%^C1 все еще призрак и не сможет выполнить эту команду."), victim);
                break;

            case RC_DISPATCH_SPELLOUT:
                victim->master->pecho(_("Эту команду необходимо указывать полностью."));
                break;

            case RC_DISPATCH_STUN:
                victim->master->pecho(_("%1$^C1 оглушен%1$Gо||а и ни на что не реагирует, подожди немного."), victim);
                break;

            case RC_DISPATCH_POSITION:
                victim->master->pecho(
                    _("%1$#^C1 %3$sне может ходить и выполнять некоторые команды. Напиши {y{hcприказать %2$N3 встать{x."),
                    victim,
                    victName.c_str(),
                    // The frame is translated, but this fragment is glued into
                    // it as a plain argument, so it needs its own three forms.
                    victim->position == POS_SLEEPING
                        ? lmsg(lang, "is asleep and ", "спит и ", "спить і ")
                        : (victim->position == POS_RESTING || victim->position == POS_SITTING)
                            ? lmsg(lang, "is sitting and ", "сидит и ", "сидить і ")
                            : "");
                break;

            case RC_DISPATCH_NOT_HERE:
            default:
                victim->master->pecho(_("Эта команда недоступна здесь и сейчас."));
                break;
        }

        return;
    }

    // Display exact message as typed by the master.
    victim->pecho(_("%^C1 приказывает тебе '%s'."), ch, argOrder.c_str());

    if (mprog_cantorder(victim, ch, iargs.cmdName.c_str(), iargs.cmdArgs.c_str())) {
        // All failure messages to the master should be displayed inside the trigger.
        take_late_reveal( victim );
        return;
    }

    // Run the command without further error feedback. Mark the master, to use later in echoMaster checks.
    ch->getPC()->getAttributes().getAttr<XMLEmptyAttribute>("ordering");
    {
        InterpretActorGuard guard( victim );
        iargs.pCommand->entryPoint( victim, iargs.cmdArgs );
    }
    ch->getPC()->getAttributes().eraseAttribute("ordering");
    
    ch->setWaitViolence( 1 );
    ch->pecho( "Ok.");

    mprog_order(victim, ch, iargs.cmdName.c_str(), iargs.cmdArgs.c_str());
}


void COrder::interpretOrder( Character *och, InterpretArguments &iargs, const DLString &args )
{
    static int phases [] = { 
        CMDP_LOG_INPUT,
        CMDP_GRAB_WORD,
        CMDP_FIND,
        CMDP_LOG_CMD,
        0
    };

    iargs.ch = och;
    iargs.line = args;
    iargs.phases = phases;

    CommandInterpreter::getThis( )->run( iargs );
}
