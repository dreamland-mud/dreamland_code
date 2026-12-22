#include "commandtemplate.h"
#include "character.h"
#include "loadsave.h"
#include "core/object.h"
#include "liquid.h"
#include "wrappertarget.h"
#include "wrapperbase.h"
#include "core/behavior/behavior_utils.h"
#include "keyhole.h"
#include "player_utils.h"
#include "terrains.h"
#include "wearloc_utils.h"
#include "msgformatter.h"
#include "act.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"
#include "webmanip.h"

DLString get_pocket_argument( char *arg );
bool do_look_extradescr( Character *ch, const char *arg, int number );
void show_char_to_char_1( Character *victim, Character *ch, bool fBrief );
void show_list_to_char( Object *list, Character *ch, bool fShort, 
                        bool fShowNothing, DLString pocket = "", Object *container = NULL );


/*---------------------------------------------------------------------------
 * examine object trigger
 *--------------------------------------------------------------------------*/
static bool oprog_examine_money( Object *obj, Character *ch, const DLString& )
{
    if (obj->value0() == 0)
    {
        if (obj->value1() == 0)
                ch->pecho(_("Жаль, но здесь нет золота."));
        else if (obj->value1() == 1)
                ch->pecho(_("Ух ты! Одна золотая монетка!"));
        else
                ch->pecho(_("Здесь %1$d золот%1$Iая|ые|ых монет%1$Iа|ы|."), obj->value1());
    }
    else if (obj->value1() == 0)
    {
        if (obj->value0() == 1)
                ch->pecho(_("Ух ты! Одна серебряная монетка."));
        else
                ch->pecho(_("Здесь %1$d серебрян%1$Iая|ые|ых монет%1$Iа|ы|."), obj->value0());
    }
    else
        ch->pecho(_("Здесь %1$d золот%1$Iая|ые|ых и %2$d серебрян%2$Iая|ые|ых монет%2$Iа|ы|."),
                obj->value1(), obj->value0());
    return true;
}

bool fountain_has_liquid( Object *obj );
void show_fountain_liquid( Character *ch, Object *obj );

// How full a vessel is and what colour its liquid is. A negative max means an
// endless source, always full to the brim; so is a finite one at capacity.
static void show_liquid_fill( Character *ch, int liquid, int cur, int max )
{
    lang_t lang = Player::lang(ch);
    const char *level;

    if (max < 0 || (max > 0 && cur >= max))
        level = lmsg(lang, "Completely", "До краев", "По вінця");
    else
        level = lmsg(lang,
            cur < max / 4 ? "Less than half" :
                cur < 3 * max / 4 ? "Half" : "A bit over half",
            cur < max / 4 ? "Меньше, чем до половины" :
                cur < 3 * max / 4 ? "До половины" : "Чуть более, чем наполовину",
            cur < max / 4 ? "Менш ніж наполовину" :
                cur < 3 * max / 4 ? "Наполовину" : "Трохи більше половини");

    ch->pecho( lmsg(lang,
                "%s filled with %s liquid.",
                "%s наполнен жидкостью %s цвета.",
                "%s наповнений рідиною %s кольору."),
                level,
                liquidManager->find( liquid )->getColor( lang ).ruscase( '2' ).c_str( )
              );
}

static bool oprog_examine_drink_container( Object *obj, Character *ch, const DLString& )
{
    lang_t lang = Player::lang(ch);

    if (IS_SET(obj->value3(), DRINK_CLOSED)) {
        ch->pecho(lmsg(lang,
            "This container is closed.",
            "Эта емкость закрыта.",
            "Ця посудина закрита."));
        return true;
    }

    if (obj->value1() <= 0) {
        ch->pecho(lmsg(lang, "It is empty.", "Тут пусто.", "Тут порожньо."));
        return true;
    }

    show_liquid_fill( ch, obj->value2(), obj->value1(), obj->value0() );
    return true;
}

static bool oprog_examine_fountain( Object *obj, Character *ch, const DLString& )
{
    if (!fountain_has_liquid( obj )) {
        lang_t lang = Player::lang(ch);
        ch->pecho(lmsg(lang, "It is empty.", "Тут пусто.", "Тут порожньо."));
        return true;
    }

    show_liquid_fill( ch, obj->value2(), obj->value1(), obj->value0() );
    show_fountain_liquid( ch, obj );
    return true;
}

static bool oprog_examine_portal( Object *obj, Character *ch, const DLString &pocket )
{
    return PortalKeyhole( ch, obj ).doExamine( );
}

static bool oprog_examine_container( Object *obj, Character *ch, const DLString &pocket )
{
    ContainerKeyhole( ch, obj ).doExamine( );

    if (IS_SET(obj->value1(), CONT_LOCKED)) {
        if (obj->behavior && !obj->behavior->canLock(ch) && obj->value2() <= 0)
            ch->pecho(_("%^O1 -- чья-то личная собственность, отпереть сможет только хозяин или хозяйка."), obj);
        else
            ch->pecho(_("%1$^O1 заперт%1$Gо||а|ы на ключ, сперва отопри."), obj);
        return true;
    }

    if (IS_SET(obj->value1(), CONT_CLOSED)) {
        ch->pecho(_("%1$^O1 закрыт%1$Gо||а|ы, сперва открой."), obj);
        return true;
    }
    
    if (!pocket.empty( )) {
        if (!IS_SET(obj->value1(), CONT_WITH_POCKETS)) {
            ch->pecho( _("Ты не видишь здесь ни одного кармана.") );
            return true;
        }
    }
    
    const char *p = pocket.c_str( );
    const char *where;
    lang_t elang = viewerLang(ch);
    if (obj->in_room) {
        const terrain_t &t = room_terrain(obj->in_room);
        if (elang == LANG_EN)
            where = t.whereEn;
        else if (elang == LANG_UA)
            where = t.whereUa;
        else
            where = t.where;
    }
    else if (obj->wear_loc == wear_none)
        where = lmsg(elang, "in your hands", "в твоих руках", "в твоїх руках");
    else
        where = lmsg(elang, "in your equipment", "в твоей экипировке", "у твоєму спорядженні");

    if (IS_SET(obj->value1(),CONT_PUT_ON|CONT_PUT_ON2)) {
        if (!pocket.empty( ))
            ch->pecho( _("Отделение '%2$s' %1$O2 содержит:"), obj, p );
        else
            ch->pecho( _("На %1$O6 ты видишь:"), obj );
    }
    else {
        if (!pocket.empty( )) {
            if (!obj->can_wear( ITEM_TAKE ))
                ch->pecho( _("На полке %1$O2 с надписью '%2$s' ты видишь:"), obj, p );
            else
                ch->pecho( _("В кармане %1$O2 с надписью '%2$s' ты видишь:"), obj, p );
        }
        else {
            ch->pecho( _("%1$^O1 %2s содерж%1$nит|ат:"), obj, where );
        }
    }

    show_list_to_char( obj->contains, ch, true, true, pocket, obj );
    return true;
}    

static bool oprog_examine_corpse( Object *obj, Character *ch, const DLString & )
{
    oldact(_("На $o6 ты видишь:"), ch, obj, 0, TO_CHAR );
    show_list_to_char( obj->contains, ch, true, true );
    return true;
}        

static bool oprog_examine_keyring( Object *obj, Character *ch, const DLString & )
{
    oldact(_("На $o4 нанизано:"), ch, obj, 0, TO_CHAR );
    show_list_to_char( obj->contains, ch, true, true );
    return true;
}        

static bool oprog_examine( Object *obj, Character *ch, const DLString &arg )
{
    FENIA_CALL( obj, "Examine", "Cs", ch, arg.c_str( ) );
    FENIA_NDX_CALL( obj, "Examine", "OCs", obj, ch, arg.c_str( ) );
    BEHAVIOR_CALL( obj, examine, ch );
   
    bool rc = false;
    switch (obj->item_type) {
    case ITEM_MONEY:
        rc = oprog_examine_money( obj, ch, arg );
        break;

    case ITEM_DRINK_CON:
        rc = oprog_examine_drink_container( obj, ch, arg );
        break;

    case ITEM_FOUNTAIN:
        rc = oprog_examine_fountain( obj, ch, arg );
        break;
        
    case ITEM_CONTAINER:
        rc = oprog_examine_container( obj, ch, arg );
        break;

    case ITEM_KEYRING:
        rc = oprog_examine_keyring( obj, ch, arg );
        break;
        
    case ITEM_CORPSE_NPC:
    case ITEM_CORPSE_PC:
        rc = oprog_examine_corpse( obj, ch, arg );
        break;

    case ITEM_PORTAL:
        rc = oprog_examine_portal( obj, ch, arg );
        break;
    }

    if (!rc)
        ch->pecho( _("Внутрь %O2 невозможно заглянуть."), obj );

    return rc;
}

/*-------------------------------------------------------------------------
 * 'examine' helper function, also called from 'look' 
 *-------------------------------------------------------------------------*/
DLString obj_own_extra_descr( Character *ch, Object *obj );

void do_look_into( Character *ch, char *arg2 )
{
    DLString pocket;
    Object *obj;
    
    if (arg2[0] == '\0')
    {
        ch->pecho( _("Посмотреть на что?") );
        return;
    }
    
    pocket = get_pocket_argument( arg2 );
    obj = get_obj_here( ch, arg2 );

    if (!obj) {
        ch->pecho( _("Ты не видишь этого тут.") );
        return;
    }
    
    oprog_examine( obj, ch, pocket );
}

/*-------------------------------------------------------------------------
 * 'examine' command 
 *-------------------------------------------------------------------------*/
CMDRUNP( examine )
{
    char arg[MAX_INPUT_LENGTH];
    Character *victim;

    if (eyes_blinded( ch )) {
        eyes_blinded_msg( ch );
        return;
    }

    argument = one_argument( argument, arg );

    if (arg[0] == '\0') {
        ch->pecho( _("Изучить что?") );
        return;
    }

    if ( ( victim = get_char_room( ch, arg ) ) != 0 )
    {
        if ( victim->can_see( ch ) )
        {
            if (ch == victim)
                oldact(_("$c1 осматривает себя."),ch,0,0,TO_ROOM);
            else
            {
                oldact(_("$c1 бросает взгляд на тебя."), ch, 0, victim, TO_VICT);
                oldact(_("$c1 бросает взгляд на $C4."),  ch, 0, victim, TO_NOTVICT);
            }
        }

        show_char_to_char_1( victim, ch, true );
        return;
    }

    // A container's own description first, then what is in it: examine is the
    // one verb that should tell the whole story. Look-in keeps contents only.
    char objarg[MAX_INPUT_LENGTH];
    strcpy( objarg, arg );
    DLString pocket = get_pocket_argument( objarg );
    Object *obj = get_obj_here( ch, objarg );

    // Not an object: a detail of the room or of an item, the target of the
    // web client's clickable (marker) links.
    if (!obj && pocket.empty( )) {
        char edarg[MAX_INPUT_LENGTH];
        int number = number_argument( arg, edarg );
        if (do_look_extradescr( ch, edarg, number ))
            return;
    }

    // 'examine book:page1': only containers have pockets, for the rest the part
    // after the colon is a description of the item.
    if (obj && obj->item_type != ITEM_CONTAINER && !pocket.empty( )) {
        char edarg[MAX_INPUT_LENGTH];
        int number = number_argument( arg, edarg );
        if (do_look_extradescr( ch, edarg, number ))
            return;
    }

    if (obj && obj->item_type == ITEM_CONTAINER && pocket.empty( )) {
        DLString desc = obj_own_extra_descr( ch, obj );
        if (!desc.empty( )) {
            ostringstream descBuf;
            webManipManager->decorateExtraDescr( descBuf, desc.c_str( ), obj->pIndexData->extraDescriptions, ch );
            // A one-line description has no line break of its own.
            if (desc.at( desc.size( ) - 1 ) != '\n')
                descBuf << endl;
            ch->send_to( descBuf );
        }
    }

    do_look_into(ch, arg);
}


