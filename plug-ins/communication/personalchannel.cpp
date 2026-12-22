/* $Id$
 *
 * ruffina, 2004
 */
#include <sstream>

#include "personalchannel.h"
#include "channels.h"
#include "chatframe.h"
#include "replay.h"

#include "logstream.h"
#include "commonattributes.h"
#include "skillreference.h"
#include "pcharacter.h"

#include "dreamland.h"
#include "loadsave.h"
#include "act.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"
#include "msp.h"

GSN(deafen);

/*-----------------------------------------------------------------------
 * PersonalChannel
 *-----------------------------------------------------------------------*/
PersonalChannel::PersonalChannel( )                   
{
}

Character * PersonalChannel::findListener( Character *ch, const DLString &arg ) const
{
    Character *victim = get_char_world( ch, arg.c_str( ) );

    if (!victim)
        ch->pecho( _("Ты не находишь этого персонажа.") );
    
    return victim;
}

void PersonalChannel::tellToBuffer( Character *ch, Character *victim, const DLString &messageChar, const DLString &messageVict ) const
{
    if (!victim->is_npc())
        victim->getPC()->getAttributes().getAttr<ReplayAttribute>("replay")->addMessage(messageVict);

    postOutput(victim, messageVict, ch);
    postOutput(ch, messageChar, ch);

    // THE ONE PLACE WHERE A FRAME DOES NOT MIRROR THE CONSOLE. On the deferred
    // path the console writes NEITHER copy: there is nowhere to tell the
    // addressee, and the sender is only told that they are away. Both lines go
    // to replay, and the sender's frame follows replay: you have to see your
    // own words in the panel, or the conversation breaks off mid-sentence.
    // The addressee gets no frame -- they read the message when they return.
    if (chat_subscribed( ch ))
        chat_emit(ch, victim, true, getName( ), webKind( ), messageChar);

    victim->reply = ch;
}

bool PersonalChannel::checkAFK( Character *ch, Character *victim, const DLString &msg ) const
{
    if (!IS_SET(victim->comm, COMM_AFK))
        return false;
   
    if (victim->is_npc( ) || !victim->getPC( )->getAttributes( ).isAvailable( "afk" ))
        oldact_p(_("$C1 отсутствует и не может сейчас получить твое сообщение."), 
                ch, 0, victim, TO_CHAR, position );
    else
        oldact_p(_("$C1 не может сейчас получить твое сообщение, т.к. $E отсутствует: {c$t{x."), 
                ch, 
                victim->getPC( )->getAttributes( ).findAttr<XMLStringAttribute>( 
                                    "afk" )->getValue( ).c_str( ), 
                victim, TO_CHAR, position );

    oldact_p(_("Сообщение будет прочитано, когда $E вернется."), ch, 0, victim, TO_CHAR, position );
    return true;
}

bool PersonalChannel::checkAutoStore( Character *ch, Character *victim, const DLString &msg ) const
{
    if (!victim->fighting)
        return false;

    if (!IS_SET( victim->add_comm, COMM_STORE ))
        return false;

    if (victim->is_npc( )) {
        oldact_p(_("$E сейчас сражается и не может получить твое сообщение."),ch,0,victim,TO_CHAR,position);
        return true;
    }
    
    oldact_p(_("$C1 сейчас сражается, но твое сообщение будет прочитано, когда $E закончит бой."),
            ch,0,victim,TO_CHAR,position);
    return true;
}

bool PersonalChannel::checkDisconnect( Character *ch, Character *victim, const DLString &msg ) const
{
    if (victim->is_npc( ))
        return false;

    if (reader_desc( victim ))
        return false;

    oldact_p(_("У $C2 нет связи с этим миром, но твое сообщение будет прочитано, когда $E вернется."),
            ch,0,victim,TO_CHAR,position);
    return true;
}

bool PersonalChannel::checkPosition( Character *ch, Character *victim ) const
{
    if (ch->is_immortal( ))
        return false;
    
    if (positionOther <= victim->position)
        return false;
    
    oldact_p(_("$E не слышит тебя, попробуй позже."), ch, 0, victim, TO_CHAR, position );
    return true;
}

bool PersonalChannel::checkVictimDeaf( Character *ch, Character *victim ) const
{
    if (ch->is_immortal( ))
        return false;

    // An ignored sender reads the same line as a deaf one: the ignore list
    // is never revealed to the person on it.
    if (IS_SET(victim->comm, COMM_QUIET) || IS_SET(victim->comm, COMM_DEAF)
        || checkIgnore( ch, victim ))
    {
        oldact_p(_("Твое сообщение не дошло $M."), ch, 0, victim, TO_CHAR, position );
        return true;
    }

    return false;
}

void PersonalChannel::run( Character *ch, const DLString &constArguments )
{
    Character *victim;
    DLString name, msg;
    
    if (!canTalkPersonally( ch ))
        return;
    
    if (!parseArguments( ch, constArguments, msg, name ))
        return;

    // Neutralize player-injected {h tags once, before the message feeds any output OR
    // the mob triggers below -- a "Tell" handler that echoes the text back would
    // otherwise re-inject a live command for web recipients.
    stripWeb( ch, msg );

    if (!( victim = findListener( ch, name ) ))
        return;

    if (!isPersonalListener(ch, victim, msg))
        return;

    // Talking to someone means wanting an answer: deaf mode drops itself.
    if (IS_SET(ch->comm, COMM_DEAF)) {
        REMOVE_BIT(ch->comm, COMM_DEAF);
        ch->pecho(_("Ты выходишь из режима глухоты, чтобы услышать ответ."));
    }

    // Format message to the talker.    
    bool fAuto = (ch == victim && !msgAuto.empty( ));
    const DLString &fmtChar = fAuto ? msgAuto : msgChar;
    DLString outChar = msg;
    applyGarble( ch, outChar );
    DLString messageChar = outputChar( ch, victim, fmtChar, outChar );

    // Format message to the victim.
    const DLString &fmtVict = msgVict;
    DLString outVict = msg;
    applyGarble( ch, outVict );
    DLString messageVict = outputVict( ch, victim, fmtVict, outVict );

    // MSP for tell and reply only, and also when the message waits in the
    // buffer: the sound is how a blind player away from the text learns of it.
    if (ch != victim && dynamic_cast<TellChannel *>( this ))
        msp_sound( victim, "chat/tell", 100, 1, 70 );

    if (checkAFK( ch, victim, msg )) {
        tellToBuffer( ch, victim, messageChar, messageVict );
        return;
    }
    
    if (checkAutoStore( ch, victim, msg )) {
        tellToBuffer( ch, victim, messageChar, messageVict );
        return;
    }
    
    if (checkDisconnect( ch, victim, msg )) {
        tellToBuffer( ch, victim, messageChar, messageVict );
        return;
    }
    
    if (needOutputChar( ch )) {
        ch->pecho(messageChar);
        postOutput(ch, messageChar, ch);
        // On a personal channel the outgoing copy has a counterpart: who it was
        // said to. A panel threads both halves of a conversation by it.
        if (chat_subscribed( ch ))
            chat_emit(ch, victim, true, getName( ), webKind( ), messageChar);
    }

    if (needOutputVict( ch, victim )) {
        victim->pecho(messageVict);
        postOutput(victim, messageVict, ch);
        if (chat_subscribed( victim ))
            chat_emit(victim, ch, false, getName( ), webKind( ), messageVict);
    }

    triggers( ch, victim, msg );
}

bool PersonalChannel::canTalkPersonally( Character *ch ) const
{
    if (IS_SET(ch->comm, COMM_NOTELL)) {
        ch->pecho( _("Боги лишили тебя возможности личного общения.") );
        return false;
    }

    if (IS_SET(ch->comm, COMM_QUIET)) {
        ch->pecho( _("Сперва выйди из режима тишины (quiet).") );
        return false;
    }

    return true;
}

/**
 * Checks if victim can receive a message from ch via private channels.
 * No side-effects such as storing messages to the buffer (they all occur in the run() method).
 */
bool PersonalChannel::isPersonalListener( Character *ch, Character *victim, const DLString &msg ) const
{
    if (checkPosition( ch, victim ))
        return false;
    
    if (checkVictimDeaf( ch, victim ))
        return false;

    return true;
}

bool PersonalChannel::parseArguments( Character *ch, const DLString &constArguments,
                                      DLString &msg, DLString &name ) const
{
    msg = constArguments;
    name = msg.getOneArgument( );

    if (name.empty( )) {
        ch->pecho( localized( msgNoName, ch ) );
        return false; 
    }

    if (msg.empty( )) {
        ch->pecho( localized( msgNoArg, ch ) );
        return false;
    }

    return true;
}

void PersonalChannel::triggers( Character *ch, Character *victim, const DLString &msg ) const
{
}

bool PersonalChannel::needOutputChar( Character *ch ) const
{
    if (deafen && ch->isAffected( gsn_deafen )) 
        return false;

    return true;
}

bool PersonalChannel::needOutputVict( Character *ch, Character *victim ) const
{
    return ch != victim;
}

void PersonalChannel::postOutput( Character *outputTo, const DLString &message, Character *speaker ) const
{
    if (!outputTo->is_npc())
        remember_history_private( outputTo->getPC( ), message, speaker );
}

DLString PersonalChannel::webKind( ) const
{
    return "personal";
}

