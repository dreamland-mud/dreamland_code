/* $Id: socialbase.cpp,v 1.1.2.3.6.8 2009/08/16 02:50:31 rufina Exp $
 * 
 * ruffina, 2004
 */
/* 
 *
 * sturm, 2003
 */

#include "socialbase.h"

#include "inflectedstring.h"
#include "character.h"
#include "pcharacter.h"
#include "room.h"

#include "merc.h"
#include "loadsave.h"
#include "act.h"
#include "def.h"
#include "l10n.h"

SocialBase::SocialBase( ) 
{
}

SocialBase::~SocialBase( )
{
}

short SocialBase::getLog( ) const
{
    return LOG_NORMAL;
}

MultiMessage SocialBase::plain( const DLString &msg )
{
    return MultiMessage( msg, msg, msg );
}

MultiMessage SocialBase::getNoargOtherMsg( ) const { return plain( getNoargOther( ) ); }
MultiMessage SocialBase::getNoargMeMsg( ) const { return plain( getNoargMe( ) ); }
MultiMessage SocialBase::getAutoOtherMsg( ) const { return plain( getAutoOther( ) ); }
MultiMessage SocialBase::getAutoMeMsg( ) const { return plain( getAutoMe( ) ); }
MultiMessage SocialBase::getArgOtherMsg( ) const { return plain( getArgOther( ) ); }
MultiMessage SocialBase::getArgMeMsg( ) const { return plain( getArgMe( ) ); }
MultiMessage SocialBase::getArgVictimMsg( ) const { return plain( getArgVictim( ) ); }
MultiMessage SocialBase::getErrorMsgMsg( ) const { return plain( getErrorMsg( ) ); }
MultiMessage SocialBase::getArgOther2Msg( ) const { return plain( getArgOther2( ) ); }
MultiMessage SocialBase::getArgMe2Msg( ) const { return plain( getArgMe2( ) ); }
MultiMessage SocialBase::getArgVictim2Msg( ) const { return plain( getArgVictim2( ) ); }
MultiMessage SocialBase::getObjVictimMsg( ) const { return plain( getObjVictim( ) ); }
MultiMessage SocialBase::getObjCharMsg( ) const { return plain( getObjChar( ) ); }
MultiMessage SocialBase::getObjOthersMsg( ) const { return plain( getObjOthers( ) ); }
MultiMessage SocialBase::getObjNoVictimSelfMsg( ) const { return plain( getObjNoVictimSelf( ) ); }
MultiMessage SocialBase::getObjNoVictimOthersMsg( ) const { return plain( getObjNoVictimOthers( ) ); }

bool SocialBase::matches( const DLString& argument ) const
{
    if (argument.empty( )) 
        return false;

    if (argument.strPrefix( getName( ) )) 
        return true;
    
    if (argument.strPrefix( getRussianName( ) )) 
        return true;

    return false;
}

int SocialBase::properOrder( Character * ) const
{
    return RC_ORDER_OK;
}

int SocialBase::dispatchOrder( const InterpretArguments &iargs )
{
    return dispatch( iargs );
}

int SocialBase::dispatch( const InterpretArguments &iargs )
{
    Character *ch = iargs.ch;
    // Same rule as Command::dispatchOrder: freeze the player behind a
    // switched body too.
    PCharacter *pc = ch->getPC( );

    if (pc && IS_SET(pc->act, PLR_FREEZE)) {
        ch->pecho(_("Ты полностью замороже%Gно|н|на!"), pc);
        return RC_DISPATCH_PENALTY;
    }

    if (!ch->is_npc( )) {
        if (IS_SET( ch->comm, COMM_NOEMOTE )) {
            ch->pecho(_("Ты анти-социал%Gьно|ен|ьна!"), ch);
            return RC_DISPATCH_PENALTY;
        }

        if (IS_SET( ch->comm, COMM_AFK )) {
            ch->pecho(_("Выйди сначала из {WAFK{x"));
            return RC_DISPATCH_AFK;
        }

        if (ch->act.isSet(PLR_RITUAL)) {
            ch->pecho(_("Ты не можешь выражать эмоции, не прервав ритуал."));
            return RC_DISPATCH_POSITION;
        }
    }
    
    if (!checkPosition( ch )) 
        return RC_DISPATCH_POSITION;
    
    visualize( ch );
    return RC_DISPATCH_OK;
}

static const void *victimOrSelf(Character *ch, Character *victim)
{
    static InflectedString self("с||ебя||ебя||ебе||ебя||обой||ебе");
    if (ch == victim)
        return &self;
    else
        return victim;
}

enum {
    RC_NOARG,
    RC_VICT,
    RC_SELF,
    RC_OBJ,
    RC_VICT_NOT_FOUND,
    RC_VICT_VICT,
    RC_VICT_OBJ,
    RC_VICT2_NOT_FOUND
};

static int parseArguments(Character *ch, const DLString &arg1, const DLString &arg2, 
                                Character *&victim, Character *&victim2, Object *&obj)
{
    victim = 0;
    victim2 = 0;
    obj = 0;

    // No arguments specified: RC_NOARG.
    if (arg1.empty())
        return RC_NOARG;

    // Only one argument. Allowed syntax:
    // <social> <char1|self>      : RC_VICT, RC_SELF
    // <social> <char not found>  : RC_VICT_NOT_FOUND
    // <social> <obj>             : RC_OBJ
    if (arg2.empty()) {
        victim = get_char_room(ch, arg1);
        if (!victim)
            obj = get_obj_here(ch, arg1);

        if (victim == ch)
            return RC_SELF;
        else if (victim)
            return RC_VICT;
        else if (obj)
            return RC_OBJ;
        else
            return RC_VICT_NOT_FOUND;
    }

    // Two arguments. Allowed syntax:
    // <social> <char1|self> <char2|self>    : RC_VICT_VICT, RC_SELF, RC_VICT
    // <social> <char|self> <obj>            : RC_VICT_OBJ
    // <social> <char|not found> <not found> : RC_VICT_NOT_FOUND, RC_VICT2_NOT_FOUND
    victim = get_char_room(ch, arg1);
    victim2 = get_char_room(ch, arg2);
    if (!victim2)
        obj = get_obj_here(ch, arg2);

    if (!victim)
        return RC_VICT_NOT_FOUND;
    else if (obj)
        return RC_VICT_OBJ;
    else if (victim2 == ch && victim == ch)
        return RC_SELF;
    else if (victim2 == victim)
        return RC_VICT;
    else if (victim2)
        return RC_VICT_VICT;
    else
        return RC_VICT2_NOT_FOUND;
}

void SocialBase::entryPoint( Character *ch, const DLString &constArguments )
{
    // Main method called from interpret handler. Can add here a Fenia override for socials.
    run(ch, constArguments);
}

/**
 * Parse arguments and execute the social. Accepted combination of arguments:
 *
 * <none>                    : msgCharNoArgument, msgOthersNoArgument
 * <char1>                   : msgCharFound, msgVictimFound, msgOthersFound
 * <char not found>          : msgCharNotFound
 * <self>                    : msgCharAuto, msgOthersAuto
 * <char1|self> <char2|self> : msgCharFound2, msgVictimFound2, msgOthersFound2
 *                             hard-coded msg for not found
 * <obj>                     : msgCharObj, msgOthersObj
 * <char|self> <obj>         : msgCharVictimObj, msgVictimObj, msgOthersVictimObj
 */
void SocialBase::run( Character *ch, const DLString &constArguments )
{
    Character *victim, *victim2;
    const void *arg1, *arg2;
    Object *obj;
    DLString argument = constArguments;
    DLString firstArgument =  argument.getOneArgument( );
    DLString secondArgument = argument.getOneArgument( );
    int rc = parseArguments(ch, firstArgument, secondArgument, victim, victim2, obj);
    int pos = getPosition( );

    switch (rc) {
        case RC_NOARG:  // вызов без параметров
            oldact( getNoargOtherMsg( ), ch, 0, victim, TO_ROOM );
            oldact_p( getNoargMeMsg( ), ch, 0, victim, TO_CHAR, pos );
            break;

        case RC_SELF: // применение социала на себя, в т.ч. если оба аргумента - тоже я
            oldact( getAutoOtherMsg( ), ch, 0, victim, TO_ROOM );
            oldact_p( getAutoMeMsg( ), ch, 0, victim, TO_CHAR, pos );
            break;

        case RC_VICT: // применение социала на жертву, в т.ч. если оба аргумента - одна и та же жертва
            oldact( getArgOtherMsg( ), ch, 0, victim, TO_NOTVICT );
            oldact_p( getArgMeMsg( ), ch, 0, victim, TO_CHAR, pos );
            oldact( getArgVictimMsg( ), ch, 0, victim, TO_VICT );
            break;

        case RC_VICT_NOT_FOUND: // не найдет персонаж или предмет по первому аргументу
            // Handled after mobprogs had a chance to run.
            break;

        case RC_VICT2_NOT_FOUND: // не найден персонаж или предмет по второму аргументу
            if (victim == ch)
                ch->pecho( _("Ты видишь только себя здесь, кто такой %s?"), secondArgument.c_str( ));
            else
                ch->pecho( _("Ты видишь только %1$C4 здесь, кто такой %s?"), victim, secondArgument.c_str( ));
            return;


        case RC_VICT_VICT:
            // Output to actor and both victims. Substitute actor name with "self" if it matches victim.
            arg1 = victimOrSelf(ch, victim);
            arg2 = victimOrSelf(ch, victim2);

            ch->pecho( getArgMe2Msg( ), ch, arg1, arg2 );
            if (victim != ch ) victim->pecho( getArgVictim2Msg( ), ch, arg1, arg2 );
            if (victim2 != ch ) victim2->pecho( getArgVictim2Msg( ), ch, arg2, arg1 );

            // Output to everyone else in the room.
            for (Character *rch = ch->in_room->people; rch; rch = rch->next_in_room)
                if (rch != ch && rch != victim && rch != victim2)
                    rch->pecho( getArgOther2Msg( ), ch, arg1, arg2 );
            break;

        case RC_VICT_OBJ:
            arg1 = victimOrSelf(ch, victim);
            ch->pecho(getObjCharMsg(), ch, arg1, obj);
            if (victim != ch)
                victim->pecho(getObjVictimMsg(), ch, arg1, obj);
            ch->recho(victim, getObjOthersMsg(), ch, arg1, obj);
            break;

        case RC_OBJ:
            ch->pecho(getObjNoVictimSelfMsg(), ch, obj);
            ch->recho(getObjNoVictimOthersMsg(), ch, obj);
            break;
    }
    
    bool reacted = reaction( ch, victim, firstArgument );
    if (!reacted && rc == RC_VICT_NOT_FOUND) {
        if (!getErrorMsg( ).empty( ))
            oldact_p( getErrorMsgMsg( ), ch, 0, 0, TO_CHAR, getPosition( ) );
        else
            ch->pecho(_("Нет этого здесь."));
        return;
    }

    if (victim2 && victim2 != victim)
        reaction( ch, victim2, secondArgument );
}

bool SocialBase::checkPosition( Character *ch )
{
    if (ch->position >= getPosition( ))
        return true;

    switch (ch->position.getValue( )) {
    case POS_DEAD:
        ch->pecho(_("Лежи смирно! Ты {RТРУП{x."));
        break;

    case POS_INCAP:
    case POS_MORTAL:
        ch->pecho(_("Даже не думай об этом! Ты в ужасном состоянии."));
        break;

    case POS_STUNNED:
        ch->pecho(_("Ты не в состоянии сделать это."));
        break;

    case POS_SLEEPING:
        ch->pecho(_("Во сне? Или может сначала проснешься..."));
        break;

    case POS_RESTING:
        ch->pecho(_("Уфф... Но ведь ты отдыхаешь..."));
        break;

    case POS_SITTING:
        ch->pecho(_("Сидя? Или может сначала встанешь..."));
        break;

    case POS_FIGHTING:
        oldact_p(_("Тебе не до того, ты же сражаешься!"), ch, 0, 0, TO_CHAR, POS_FIGHTING );
        break;
    }

    return false;
}

void SocialBase::visualize( Character *ch )                                        
{
    strip_hide_and_fade(ch);
    strip_improved_invisibility(ch);
}
