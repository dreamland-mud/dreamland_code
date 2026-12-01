#include "pcharacter.h"
#include "npcharacter.h"
#include "core/object.h"
#include "room.h"
#include "grammar_entities_impl.h"
#include "commandtemplate.h"
#include "areaquestutils.h"
#include "../loadsave/behavior_utils.h"
#include "core/behavior/behavior_utils.h"
#include "wrapperbase.h"
#include "wrappertarget.h"
#include "wearloc_utils.h"
#include "interp.h"
#include "act.h"
#include "loadsave.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"
#include "item_progs.h"
#include "dl_ctype.h"

DLString get_pocket_argument( char *arg );


/*
 *   PUT OBJECT [IN|ON] CONTAINER[:POCKET]
 */

#define PUT_OBJ_STOP        -1
#define PUT_OBJ_ERR        0
#define PUT_OBJ_OK        1

/* Pocket names are shown to everyone who looks into the container, and the
 * web client carries them inside item menu commands (look.cpp, webitemmanip).
 * A new name is one plain word: no braces, markup, quotes, commas or $ to
 * break out of the text or the command list, and no spaces, which the menu
 * cannot send back. A pocket that already holds something keeps working
 * whatever its name: it is stored and shown already. */
static const DLString::size_type POCKET_NAME_MAX = 30;

static bool pocket_name_valid( const DLString &pocket )
{
    if (pocket.size( ) > POCKET_NAME_MAX)
        return false;

    for (DLString::size_type i = 0; i < pocket.size( ); i++) {
        char c = pocket[i];

        // dl_isalnum misses capital hard sign, the last koi8 byte.
        if (dl_isalnum( c ) || c == 'Ъ')
            continue;

        if (!strchr( "_-+()=*/", c ))
            return false;
    }

    return true;
}

static bool pocket_exists( Object *container, const DLString &pocket )
{
    for (Object *obj = container->contains; obj; obj = obj->next_content)
        if (obj->pocket == pocket)
            return true;

    return false;
}

/* Same three words look.cpp uses for the list: compartments, shelves, pockets. */
static bool can_name_pocket( Character *ch, Object *container, const DLString &pocket )
{
    if (pocket.empty( )
        || container->item_type == ITEM_KEYRING
        || pocket_exists( container, pocket )
        || pocket_name_valid( pocket ))
        return true;

    int max = POCKET_NAME_MAX;

    if (IS_SET(container->value1(), CONT_PUT_ON|CONT_PUT_ON2))
        ch->pecho( _("Имя нового отделения может состоять только из букв, цифр и знаков: минус, плюс, равно, звездочка, косая черта, подчеркивание, круглые скобки. Без пробелов, не длиннее %1$d символов."), max );
    else if (!container->can_wear( ITEM_TAKE ))
        ch->pecho( _("Имя новой полки может состоять только из букв, цифр и знаков: минус, плюс, равно, звездочка, косая черта, подчеркивание, круглые скобки. Без пробелов, не длиннее %1$d символов."), max );
    else
        ch->pecho( _("Имя нового кармана может состоять только из букв, цифр и знаков: минус, плюс, равно, звездочка, косая черта, подчеркивание, круглые скобки. Без пробелов, не длиннее %1$d символов."), max );

    return false;
}

static bool oprog_cant_put( Character *ch, Object *obj, Object *container,
                            const char *pocket, bool verbose )
{
    if (behavior_trigger(container, "CantPut", "OCOsi", container, ch, obj, pocket, verbose))
        return true;

    FENIA_CALL( container, "CantPut", "COsi", ch, obj, pocket, verbose );
    FENIA_NDX_CALL( container, "CantPut", "OCOsi", container, ch, obj, pocket, verbose );
    return false;
}

static bool can_put_into( Character *ch, Object *container, const DLString &pocket )
{
    switch (container->item_type) {
    case ITEM_CONTAINER:
        if (IS_SET(container->value1(), CONT_LOCKED)) {
            ch->pecho(_("%1$^O1 заперт%1$Gо||а|ы на ключ, попробуй отпереть."), container);
            return false;
        }
        if (IS_SET(container->value1(), CONT_CLOSED)) {
            ch->pecho(_("%1$^O1 закрыт%1$Gо||а|ы, попробуй открыть."), container);
            return false;
        }

        if (!pocket.empty( ) && !IS_SET(container->value1(), CONT_WITH_POCKETS)) {
            ch->pecho( _("Тебе не удалось нашарить ни одного кармана на %O6."), container );
            return false;
        }

        return true;

    case ITEM_KEYRING:
        return true;

    default:
        ch->pecho(_("%^O1 не контейнер, туда ничего нельзя положить."), container);
        return false;
    }
}

static bool can_put_money_into( Character *ch, Object *container )
{
    if (container->item_type != ITEM_CONTAINER) {
        ch->pecho(_("Ты пытаешься положить деньги в %O4, но это не контейнер."), container);
        return false;
    }

    if (IS_SET(container->wear_flags, ITEM_TAKE) || !container->in_room) {
        ch->pecho(_("Ты можешь положить деньги только в стационарные контейнеры: ямы для пожертвований, алтари."));
        return false;
    }

    if (IS_SET(container->value1(), CONT_CLOSED)) {
        ch->pecho(_("%1$^O1 закрыт%1$Gо||а|ы."), container);
        return false;
    }

    return true;
}

static int can_put_obj_into( Character *ch, Object *obj, Object *container, const DLString &pocket, bool verbose )
{
    int pcount;

    if (obj == container) {
        if (verbose)
            ch->pecho(_("Ты не можешь положить что-то в себя же."));
        return PUT_OBJ_ERR;
    }
    
    if (oprog_cant_put( ch, obj, container, pocket.c_str( ), verbose )) 
        return PUT_OBJ_ERR;

    if (!Item::canDrop( ch, obj )) {
        if (verbose)
            oldact(_("Ты не можешь избавиться от $o2."), ch, obj, 0, TO_CHAR );
        return PUT_OBJ_ERR;
    }
    
    pcount = count_obj_in_obj( container );

    if (container->item_type == ITEM_KEYRING) {
        if (pcount >= container->value0()) {
            oldact(_("На $o6 не осталось свободного места."), ch, container, 0, TO_CHAR );
            return PUT_OBJ_STOP;
        }

        if (obj->item_type != ITEM_KEY && obj->item_type != ITEM_LOCKPICK) {
            if (verbose)
                oldact(_("На $o4 ты можешь нанизать только ключи или отмычки."), ch, container, 0, TO_CHAR );
            return PUT_OBJ_ERR;
        }

        return PUT_OBJ_OK;
    }

    if (pcount > container->value0()) {
        oldact(_("Опасно запихивать столько вещей в $o4!"), ch,container,0, TO_CHAR);
        return PUT_OBJ_STOP;
    }

    if (obj->getWeightMultiplier() != 100 && !IS_SET(container->value1(), CONT_NESTED)) {
        if (verbose)
            ch->pecho(_("Ты не можешь положить %O4 в другой контейнер."), obj);
        return PUT_OBJ_ERR;
    }

    if (obj->pIndexData->limit != -1) {
        if (verbose)
            oldact(_("$o4 нельзя хранить в такой дребедени."), ch,obj,0,TO_CHAR );
        return PUT_OBJ_ERR;
    }

    if (IS_SET(container->value1(),CONT_FOR_ARROW)
            && (obj->item_type != ITEM_WEAPON
            || obj->value0()  != WEAPON_ARROW ))
    {
        if (verbose)
            oldact(_("Ты можешь положить только стрелы в $o4."),ch,container,0,TO_CHAR);
        return PUT_OBJ_ERR;
    }

    if (obj->getWeight( ) + container->getTrueWeight( ) > (container->value0() * 10)
        ||  obj->getWeight( ) > (container->value3() * 10))
    {
        if (verbose)
            ch->pecho(_("%1$^O1 не сможет вместить в себя %2$O4."), container, obj);
        return PUT_OBJ_ERR;
    }

    if (obj->item_type == ITEM_POTION && IS_SET(container->wear_flags, ITEM_TAKE)) {
        pcount = count_obj_in_obj( container, ITEM_POTION );
                
       if (pcount > 15) {
            if (verbose)
                oldact(_("Небезопасно далее складывать снадобья в $o4."),ch,container,0, TO_CHAR);
            return PUT_OBJ_ERR;
       }
    }

    return PUT_OBJ_OK;
}

static bool oprog_put(Object *obj, Character *ch, Object *container)
{
    aquest_trigger(container, ch, "Put", "OCO", container, ch, obj);

    if (behavior_trigger(container, "Put", "OCO", container, ch, obj))
        return true;

    FENIA_CALL( ch, "Put", "COO", ch, obj, container );
    FENIA_CALL( obj, "Put", "COO", ch, obj, container );
    FENIA_CALL( container, "Put", "COO", ch, obj, container );

    FENIA_NDX_CALL( ch->getNPC( ), "Put", "CCOO", ch, ch, obj, container );
    FENIA_NDX_CALL( obj, "Put", "OCOO", obj, ch, obj, container );
    FENIA_NDX_CALL( container, "Put", "OCOO", container, ch, obj, container );
    
    return false;
}

static bool oprog_put_msg(Object *obj, Character *ch, Object *container)
{
    FENIA_CALL( container, "PutMsg", "COO", ch, obj, container );
    FENIA_NDX_CALL( container, "PutMsg", "OCOO", container, ch, obj, container );

    FENIA_CALL( obj, "PutMsg", "COO", ch, obj, container );
    FENIA_NDX_CALL( obj, "PutMsg", "OCOO", obj, ch, obj, container );

    return false;
}


static bool oprog_put_money(Object *container, Character *ch, int gold, int silver)
{
    FENIA_CALL( container, "PutMoney", "Cii", ch, gold, silver );
    FENIA_NDX_CALL( container, "PutMoney", "OCii", container, ch, gold, silver );
    return false;
}

static bool oprog_put_money_msg(Object *container, Character *ch, int gold, int silver)
{
    FENIA_CALL( container, "PutMoneyMsg", "Cii", ch, gold, silver );
    FENIA_NDX_CALL( container, "PutMoneyMsg", "OCii", container, ch, gold, silver );
    return false;
}

/* Whole sentences per branch, never a preposition glued into a half-sentence:
 * "in" and "on" do not sit in the same place in every language, and the
 * composed string could not be looked up in the catalog at all -- an English
 * player was told "Ты кладешь a monocle lens в a horn monocle rim." */
/* Handoff stamps only for a container nobody carries: a bag in the putter's
 * own inventory is not "let go of", and a chest on the floor is. */
static bool container_unattended( Object *container )
{
    Object *top = container;
    while (top->in_obj)
        top = top->in_obj;
    return top->carried_by == 0;
}

static bool put_obj_container( Character *ch, Object *obj, Object *container, 
                               DLString &pocket )
{
    obj_from_char( obj );
    obj_to_obj( obj, container );

    bool keyring = container->item_type == ITEM_KEYRING;
    bool putOn = IS_SET( container->value1(), CONT_PUT_ON|CONT_PUT_ON2 );

    if (!keyring && !pocket.empty( ))
        obj->pocket = pocket;

    if (!oprog_put_msg( obj, ch, container )) {
        if (keyring)
            oldact( _("$c1 нанизывает $o4 на $O4."), ch, obj, container, TO_ROOM );
        else if (putOn)
            oldact( _("$c1 кладет $o4 на $O4."), ch, obj, container, TO_ROOM );
        else
            oldact( _("$c1 кладет $o4 в $O4."), ch, obj, container, TO_ROOM );

        if (keyring)
            ch->pecho( _("Ты нанизываешь %1$O4 на %2$O4."), obj, container );
        else if (pocket.empty( )) {
            if (putOn)
                ch->pecho( _("Ты кладешь %1$O4 на %2$O4."), obj, container );
            else
                ch->pecho( _("Ты кладешь %1$O4 в %2$O4."), obj, container );
        }
        else if (putOn)
            ch->pecho( _("Ты кладешь %1$O4 на %2$O4 в отделение '%3$s'."),
                       obj, container, pocket.c_str( ) );
        else if (!container->can_wear(ITEM_TAKE))
            ch->pecho( _("Ты кладешь %1$O4 на полку %2$O2 с надписью '%3$s'."),
                       obj, container, pocket.c_str( ) );
        else
            ch->pecho( _("Ты кладешь %1$O4 в карман %2$O2 с надписью '%3$s'."),
                       obj, container, pocket.c_str( ) );
    }

    if (container_unattended( container ))
        oprog_handoff_stamp( obj, ch );
    return oprog_put( obj, ch, container );
}

static void put_money_container(Character *ch, int amount, const char *currencyName, const char *containerArg)
{
    /* 'put -N ...' and 'put 0 ...' not allowed. */
    if (amount <= 0) {
        ch->pecho(_("Сколько-сколько монет?"));
        return;
    }

    DLString containerArgs = containerArg;
    DLString containerName = containerArgs.getOneArgument();
    /* 'put N gold|silver in|on container' becomes 'put N gold|silver container' */
    if (arg_is_in(containerName) || arg_is_on(containerName))
        containerName = containerArgs;

    Object *container = get_obj_here(ch, containerName.c_str());
    if (!container) {
        oldact(_("Ты не видишь здесь $T."), ch, 0, containerName.c_str(), TO_CHAR);
        return;
    }

    // See if it's an open no-take container on the floor.
    if (!can_put_money_into(ch, container))
        return;

    // Parse out gold and silver amounts.
    int gold = 0, silver = 0;
    if (!Money::parse(ch, currencyName, amount, gold, silver))
        return;

    // Create temporary money object and see if it fits.
    Object *money = Money::create(gold, silver);
    obj_to_char(money, ch);
    if (can_put_obj_into(ch, money, container, "", true) != PUT_OBJ_OK) {
        extract_obj(money);
        return;
    }
  
    oprog_put_money(container, ch, gold, silver); 

    if (!oprog_put_money_msg(container, ch, gold, silver)) {
        DLString moneyArg = Money::describe(gold, silver, 4, viewerLang(ch));
        if (IS_SET( container->value1(), CONT_PUT_ON|CONT_PUT_ON2 )) {
            ch->pecho(_("Ты кладешь %1$s на %2$O4."), moneyArg.c_str(), container);
            ch->recho(_("%1$^C1 кладет на %2$O4 несколько монет."), ch, container);
        } else {
            ch->pecho(_("Ты кладешь %1$s в %2$O4."), moneyArg.c_str(), container);
            ch->recho(_("%1$^C1 кладет в %2$O4 несколько монет."), ch, container);
        }
    }
    
    // Merged coins are not all the putter's: a fresh pile gets the full stamp,
    // a merged one a ledger-only stamp with what was added.
    bool coinsThere = false;
    for (Object *o = container->contains; o; o = o->next_content)
        if (o->item_type == ITEM_MONEY)
            coinsThere = true;
    int addedGold = gold, addedSilver = silver;

    // Add money to the container or merge with existing coins.
    ch->silver -= silver;
    ch->gold -= gold;
    Money::dematerialize( container->contains, gold, silver );
    extract_obj(money);
    money = Money::create( gold, silver );
    obj_to_obj(money, container);
    if (container_unattended( container )) {
        if (coinsThere)
            oprog_handoff_stamp_merged( money, ch, addedGold, addedSilver );
        else
            oprog_handoff_stamp( money, ch );
    }
}

CMDRUNP( put )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    DLString pocket;
    Object *container;
    Object *obj;
    DLString origArguments = argument;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    /* 'put N*<name> container': up to N matching items, like all.<name>
     * with a cap (same syntax as get). */
    int limit = -1;
    const char *star = strchr( arg1, '*' );
    if (star && star > arg1
        && is_number( DLString( arg1 ).substr( 0, star - arg1 ).c_str( ) )
        && atoi( arg1 ) > 0)
    {
        limit = atoi( arg1 );
        DLString dotted = DLString( "all." ) + DLString( star + 1 );
        snprintf( arg1, sizeof( arg1 ), "%s", dotted.c_str( ) );
    }

    /* 'put N gold|silver container' */
    if (is_number(arg1) && get_arg_id(arg1) == 0 && arg_is_money(arg2)) {
        put_money_container(ch, atoi(arg1), arg2, argument);
        return;
    }

    /* 'put obj in|on container' becomes 'put obj container */
    if (arg_is_in( arg2 ) || arg_is_on( arg2 ))
        argument = one_argument(argument,arg2);

    if ( arg1[0] == '\0' || arg2[0] == '\0' )
    {
        ch->pecho(_("Положить что и куда?"));
        return;
    }

    /* no 'put obj all.container' syntax allowed */
    if (arg_is_alldot( arg2 ))
    {
        ch->pecho(_("Ты не можешь сделать этого."));
        return;
    }
    
    pocket = get_pocket_argument( arg2 );

    if ( ( container = get_obj_here( ch, arg2 ) ) == 0 ) {
        oldact(_("Ты не видишь здесь $T."), ch, 0, is_number(arg2) ? "этого" : arg2, TO_CHAR);
        return;
    }
    
    if (!can_put_into( ch, container, pocket ))
        return;

    if (!can_name_pocket( ch, container, pocket ))
        return;

    if (!arg_is_alldot( arg1 ))
    {
        /* 'put obj container' */
        if ( ( obj = get_obj_carry( ch, arg1 ) ) == 0 )
        {
            ch->pecho(_("У тебя нет этого."));
            return;
        }
        
        if (can_put_obj_into( ch, obj, container, pocket, true ) == PUT_OBJ_OK) 
            put_obj_container( ch, obj, container, pocket );
    }
    else
    {
        Object *obj_next;
        bool found = false;
        int refused = 0;
        int putCount = 0;
        Object *firstRefused = 0;

        /* 'put all container' or 'put all.obj container' */
        for (obj = ch->carrying; obj != 0; obj = obj_next) {
            obj_next = obj->next_content;

            // A prior put's trigger can extract or move a neighbour carried
            // item; it is then no longer carried by ch -- stop before the deref.
            if (obj->carried_by != ch)
                break;

            // the container itself is not a candidate, not a refusal
            if (obj == container)
                continue;

            if ((arg1[3] == '\0' || obj_has_name( obj, &arg1[4], ch ))
                &&   ch->can_see( obj )
                &&   obj->wear_loc == wear_none)
            {

                // One line per refused item turns 'put all' into a wall of
                // text; they are counted and reported once below instead.
                switch (can_put_obj_into( ch, obj, container, pocket, false )) {
                case PUT_OBJ_STOP:
                    return;

                case PUT_OBJ_OK:
                    if (put_obj_container( ch, obj, container, pocket ))
                        return;
                    found = true;
                    putCount++;
                    break;

                case PUT_OBJ_ERR:
                    if (!firstRefused)
                        firstRefused = obj;
                    refused++;
                    break;
                }

                // A CantPut or Put trigger fired for this item can extract the
                // container itself; stop before the next iteration touches it.
                if (container->extracted)
                    return;

                if (limit > 0 && putCount >= limit)
                    break;
            }
        }
        
        // Keyrings and quivers refuse most of an inventory by type; a count
        // of those is noise, not news.
        bool typed = container->item_type == ITEM_KEYRING
                     || IS_SET(container->value1(), CONT_FOR_ARROW);

        if (found && refused > 0 && !typed) {
            if (IS_SET(container->value1(), CONT_PUT_ON|CONT_PUT_ON2))
                ch->pecho(_("Кое-что (%1$d шт.) осталось у тебя: это нельзя положить на %2$O4."),
                          refused, container);
            else
                ch->pecho(_("Кое-что (%1$d шт.) осталось у тебя: это нельзя положить в %2$O4."),
                          refused, container);
        }

        // Nothing went in and exactly one item was turned away: say why.
        if (!found && refused == 1 && firstRefused && !firstRefused->extracted
            && firstRefused->carried_by == ch && !container->extracted) {
            can_put_obj_into( ch, firstRefused, container, pocket, true );
            return;
        }

        // Nothing went in and several items were turned away: one collated
        // line, not the first item's reason dressed up as the whole answer.
        // Typed containers fall through to the "found nothing" line below.
        if (!found && refused > 1 && !typed && !container->extracted) {
            if (IS_SET(container->value1(), CONT_PUT_ON|CONT_PUT_ON2))
                ch->pecho(_("Ничего не удалось положить на %2$O4: ни одна из вещей (%1$d шт.) не подходит."),
                          refused, container);
            else
                ch->pecho(_("Ничего не удалось положить в %2$O4: ни одна из вещей (%1$d шт.) не подходит."),
                          refused, container);
            return;
        }

        if (!found) {
            if (container->item_type == ITEM_KEYRING)
                oldact(_("Ты не наш$gло|ел|ла ничего, что можно нанизать на $o4."), ch, container, 0, TO_CHAR );
            else
                oldact(_("Ты не наш$gло|ел|ла ничего, что можно положить в $o4."), ch, container, 0, TO_CHAR );
        }
    }
}



