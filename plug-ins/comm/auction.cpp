/* $Id$
 *
 * ruffina, 2004
 */
/***************************************************************************
 * Все права на этот код 'Dream Land' пренадлежат Igor {Leo} и Olga {Varda}*
 * Некоторую помощь в написании этого кода, а также своими идеями помогали:*
 *    Igor S. Petrenko     {NoFate, Demogorgon}                            *
 *    Koval Nazar          {Nazar, Redrum}                                 *
 *    Doropey Vladimir     {Reorx}                                         *
 *    Kulgeyko Denis       {Burzum}                                        *
 *    Andreyanov Aleksandr {Manwe}                                         *
 *    и все остальные, кто советовал и играл в этот MUD                    *
 ***************************************************************************/
/***************************************************************************
 *     ANATOLIA 2.1 is copyright 1996-1997 Serdar BULUT, Ibrahim CANPUNAR  *        
 *     ANATOLIA has been brought to you by ANATOLIA consortium                   *
 *         Serdar BULUT {Chronos}                bulut@rorqual.cc.metu.edu.tr       *        
 *         Ibrahim Canpunar  {Asena}        canpunar@rorqual.cc.metu.edu.tr    *        
 *         Murat BICER  {KIO}                mbicer@rorqual.cc.metu.edu.tr           *        
 *         D.Baris ACAR {Powerman}        dbacar@rorqual.cc.metu.edu.tr           *        
 *     By using this code, you have agreed to follow the terms of the      *
 *     ANATOLIA license, in the file Anatolia/anatolia.licence             *        
 ***************************************************************************/

/***************************************************************************
 *  Original Diku Mud copyright (C) 1990, 1991 by Sebastian Hammer,        *
 *  Michael Seifert, Hans Henrik St{rfeldt, Tom Madsen, and Katja Nyboe.   *
 *                                                                         *
 *  Merc Diku Mud improvments copyright (C) 1992, 1993 by Michael          *
 *  Chastain, Michael Quan, and Mitchell Tse.                              *
 *                                                                         *
 *  In order to use any part of this Merc Diku Mud, you must comply with   *
 *  both the original Diku license in 'license.doc' as well the Merc       *
 *  license in 'license.txt'.  In particular, you may not remove either of *
 *  these copyright notices.                                               *
 *                                                                         *
 *  Much time and thought has gone into this software and you are          *
 *  benefitting.  We hope that you share your changes too.  What goes      *
 *  around, comes around.                                                  *
 ***************************************************************************/

/***************************************************************************
*        ROM 2.4 is copyright 1993-1995 Russ Taylor                           *
*        ROM has been brought to you by the ROM consortium                   *
*            Russ Taylor (rtaylor@pacinfo.com)                                   *
*            Gabrielle Taylor (gtaylor@pacinfo.com)                           *
*            Brian Moore (rom@rom.efn.org)                                   *
*        By using this code, you have agreed to follow the terms of the           *
*        ROM license, in the file Rom24/doc/rom.license                           *
***************************************************************************/

#include <string.h>

#include "skill.h"
#include "spell.h"


#include "commandtemplate.h"
#include "affect.h"
#include "room.h"

#include "dreamland.h"
#include "chatframe.h"
#include "merc.h"
#include "descriptor.h"
#include "ban.h"
#include "act.h"


#include "npcharacter.h"
#include "pcharacter.h"
#include "player_utils.h"
#include "race.h"
#include "transferlog.h"
#include "object.h"
#include "dlscheduler.h"
#include "wiznet.h"
#include "loadsave.h"
#include "instances.h"
#include "weapons.h"
#include "weapontier.h"
#include "movetypes.h"
#include "directions.h"
#include "terrains.h"
#include "move_utils.h"
#include "doors.h"
#include "vnum.h"
#include "def.h"
#include "messengers.h"
#include "msgformatter.h"
#include "l10n.h"

GSN(identify);

/***************************************************************************
 ************************      auction.c      ******************************
 ***************************************************************************/

#define PULSE_AUCTION             (45 * dreamland->getPulsePerSecond( )) /* 60 seconds */
#define AUC_TIMER_CUTOFF          24
#define AUC_RELIST_DELAY          (3 * 60) /* seconds a seller waits after a cancel */

/* Seller name -> time of their last cancel. In memory only: a reboot or a
   plugin reload forgets it, which is harmless for a three-minute delay and
   keeps pfiles untouched. Without it, list + cancel loops the global channel
   (and the Discord/Telegram new-lot relay) at input speed. */
static map<DLString, time_t> auction_cancels;

/* Seconds left before ch may list again after a cancel, 0 if free. */
static int auction_relist_wait( Character *ch )
{
    auto c = auction_cancels.find( DLString( ch->getNameC( ) ) );
    if (c == auction_cancels.end( ))
        return 0;

    int left = AUC_RELIST_DELAY - (int)(dreamland->getCurrentTime( ) - c->second);
    if (left <= 0) {
        auction_cancels.erase( c );
        return 0;
    }

    return left;
}

// The room's own Area: a private copy opened with respawn "dungeon" carries
// the flag on its Area, not on the area index. A vampire asleep in a grave
// stands where he dug in.
static bool buyer_can_trade()
{
    Room *room = instance_stand_room(auction->buyer, auction->buyer->in_room);

    if (room && IS_SET(room->area->area_flag, AREA_DUNGEON))
        return false;

    return true;
}

/* Per-viewer auction broadcast: resolves the MultiMessage (and its args) in
   each listener's own language, then prepends the localized "AUCTION:" prefix.
   Item/char args (%O/%C) and count inflections (%I) localize per recipient. */
void talk_auction( const MultiMessage &message, ... )
{
    va_list ap;
    MultiMessage prefix( "AUCTION", "АУКЦИОН", "АУКЦІОН" );

    for (Descriptor *d = descriptor_list; d != 0; d = d->next) {
        if (d->connected != CON_PLAYING)
            continue;

        Character *ch = d->character;

        if (!ch)
            continue;

        if (IS_SET(ch->getPC( )->comm, COMM_NOAUCTION))
            continue;

        va_start( ap, message );
        DLString body = vfmt( ch, message.getMessage( ch ).c_str( ), ap );
        va_end( ap );

        DLString line = DLString("{Y") + prefix.getMessage( ch ) + ": " + body + "{x";

        // An argument, not a format: body is already built by vfmt above with
        // its own arguments, and a second pass over it is pure risk. Players
        // name their own lots (restring), and a percent sign in a name would
        // be read as a substitution.
        ch->pecho( POS_SLEEPING, "%s", line.c_str( ) );
        if (chat_subscribed(ch))
            chat_emit(ch, 0, false, "auction", "world", line);
    }
}


/*
  This function allows the following kinds of bets to be made:

  Absolute bet
  ============

  bet 14

  Relative bet
  ============

  These bets are calculated relative to the current bet. The '+' symbol adds
  a certain number of percent to the current bet. The default is 25, so
  with a current bet of 1000, bet + gives 1250, bet +50 gives 1500 etc.
  Please note that the number must follow exactly after the +, without any
  spaces!

  The '*' or 'x' bet multiplies the current bet by the number specified,
  defaulting to 2. If the current bet is 1000, bet x  gives 2000, bet x10
  gives 10,000 etc.

*/

static int parsebet (const int currentbet, const DLString &constArgument)
{
    int newbet = 0;          
    DLString args(constArgument);
    args.stripWhiteSpace();

    try {
        if (args.size() > 0) {
            if (isdigit(args.at(0))) {
                newbet = args.toInt();       

            } else if (args.at(0) == '+') {
                int percent = 25;

                if (args.size() > 1)
                    percent = DLString(args.substr(1)).toInt();

                newbet = (currentbet * (100 + percent)) / 100; 

            } else if (args.at(0) == '*' || args.at(0) == 'x') {
                int coef = 2;

                if (args.size() > 1)
                    coef = DLString(args.substr(1)).toInt();

                newbet = currentbet * coef;
            }
        }
        
    } catch (const ExceptionBadType &e) {
        newbet = 0;
    }

    return newbet;    
}

/* An unsold or withdrawn lot goes back to its seller, and the auction is clear. */
static void auction_return_lot()
{
    oldact_p(_("Из дымки перед тобой появляется аукционер и возвращает тебе {W$o4{w."),
          auction->seller,auction->item,0,TO_CHAR,POS_DEAD);
    oldact_p(_("Аукционер появляется перед $c5 и возвращает $m {W$o4{w."),
          auction->seller,auction->item,0,TO_ROOM,POS_RESTING);
    obj_to_char (auction->item,auction->seller);
    auction->item = 0; /* clear auction */
    auction->seller = 0;
}

void auction_update (void)
{
    DLString msg;
    
    if (auction->item != 0)
        if (--auction->pulse <= 0) /* decrease pulse */
        {
            auction->pulse = PULSE_AUCTION;
            switch (++auction->going) /* increase the going state */
            {
            case 1 : /* going once */
            case 2 : /* going twice */
            if (auction->bet > 0)
            {
                if (auction->going == 1)
                    talk_auction(_("%1$O1{Y: буд%1$nет|ут прода%1$Gно|н|на|ны за %2$d золот%2$Iую|ых|ых монет%2$Iу|ы| -- раз{x."),
                            auction->item, auction->bet);
                else
                    talk_auction(_("%1$O1{Y: буд%1$nет|ут прода%1$Gно|н|на|ны за %2$d золот%2$Iую|ых|ых монет%2$Iу|ы| -- два{x."),
                            auction->item, auction->bet);
                break;                
            }
            else
            {
                if (auction->going == 1)
                    talk_auction(_("%1$O1{Y: ставок не получено -- раз{x."), auction->item);
                else
                    talk_auction(_("%1$O1{Y: ставок не получено -- два{x."), auction->item);

                if (auction->startbet != 0)
                {
                  talk_auction(_("Начальная цена: %1$d золот%1$Iая|ые|ых монет%1$Iа|ы|{x."),
                                auction->startbet);
                }
                break;
            }
            case 3 : /* SOLD! */

            if (auction->bet > 0 && buyer_can_trade())
            {
                msg = fmt(0, _("{1{C%1$^C1 {Yпокупает {2%2$O4{1 за %3$d золот%3$Iую|ых|ых монет%3$Iу|ы|{2."),
                    auction->buyer, auction->item, auction->bet);                           
                talk_auction(_("{1{C%1$^C1 {Yпокупает {2%2$O4{1 за %3$d золот%3$Iую|ых|ых монет%3$Iу|ы|{2."),
                    auction->buyer, auction->item, auction->bet);
                // Discord relay in English (%O renders the item's EN short_descr).
                send_to_discord_stream(":moneybag: " + fmtLang(LANG_EN,
                    _("{1{C%1$^C1 {Yпокупает {2%2$O4{1 за %3$d золот%3$Iую|ых|ых монет%3$Iу|ы|{2."),
                    auction->buyer, auction->item, auction->bet));
                send_telegram(msg);
                obj_to_char (auction->item,auction->buyer);
                oldact_p(_("Из дымки появляется аукционер и передает тебе $o4."),
                     auction->buyer,auction->item,0,TO_CHAR,POS_DEAD);
                oldact_p(_("$c1 получает от прибывшего аукционера $o4."),
                     auction->buyer,auction->item,0,TO_ROOM,POS_RESTING);

                auction->seller->gold += auction->bet; /* give him the money */

                Json::Value price;
                price["price"] = auction->bet;
                TransferLog::record( "auction", auction->seller, auction->buyer, auction->item, price );

                oldact_p(_("Из дымки появляется аукционер и передает тебе вырученные деньги."),
                     auction->seller,auction->item,0,TO_CHAR,POS_DEAD);
                oldact_p(_("$c1 получает вырученные деньги от прибывшего аукционера."),
                     auction->seller,auction->item,0,TO_ROOM,POS_RESTING);

                auction->item = 0; /* reset item */
                auction->seller = 0;

            }
            else /* not sold */
            {
                // A bidder the lot cannot reach (inside a dungeon) gets the bet back.
                if (auction->bet > 0 && auction->buyer != 0) {
                    talk_auction(_("%1$#O1{Y снят%1$Gо||а|ы с аукциона -- покупатель вне досягаемости{x."), auction->item);
                    auction->buyer->gold += auction->bet;
                    auction->buyer->pecho(_("Аукционер не может до тебя добраться. Твои деньги возвращены."));
                }
                else
                    talk_auction(_("Ставок не получено -- %1$#O1{Y снят%1$Gо||а|ы с аукциона{x."), auction->item);
                auction_return_lot();
            } /* else */

            } /* switch */
        } /* if */
} /* func */

class AuctionUpdateTask : public SchedulerTaskRoundPlugin {
public:
    typedef ::Pointer<AuctionUpdateTask> Pointer;

    virtual void run( ) 
    {
        auction_update();
    }

    virtual void after( )
    {
        DLScheduler::getThis( )->putTaskInitiate( Pointer( this ) );  
    }

    virtual int getPriority( ) const
    {
        return SCDP_AUTO + 10;
    }
};

PluginInitializer<AuctionUpdateTask> initAuctionUpdate;

CMDRUNP( auction )
{
        Object *obj;
        char arg1[MAX_INPUT_LENGTH];
        argument = one_argument (argument, arg1);
        DLString msg; 

        if (ch->is_npc())    /* NPC extracted can't auction! */
                return;

        if (IS_SET(ch->comm,COMM_NOAUCTION))
        {
                if (arg_is_switch_on( arg1 ))
                {
                        ch->pecho(_("Канал Аукциона теперь {Rвключен{x."));
                        REMOVE_BIT(ch->comm,COMM_NOAUCTION);
                        return;
                }
                else
                {
                        ch->pecho(_("Канал Аукциона теперь {Rвыключен{x."));
                        ch->pecho(_("Для получения информации по этому каналу включи его."));
                        return;
                }
        }

        if (arg1[0] == '\0')
        {
                if (auction->item != 0)
                {
                        if ( ch->is_immortal() )
                        {
                                ch->pecho(_("Продавец -- %s, текущая ставка -- %s"),
                                        auction->seller->getNameC(),
                                        auction->buyer ? auction->buyer->getNameC() : "Нет");
                        }
                        /* show item data here */
                        if (auction->bet > 0)
                        {
                                ch->pecho(_("Текущая ставка на выставленный лот -- %1$d золот%1$Iая|ые|ых монет%1$Iа|ы|{x."),
                                        auction->bet);
                        }
                        else
                        {
                                ch->pecho(_("Ставок на выставленный лот не получено{x."));
                                if (auction->startbet != 0)
                                {
                                        ch->pecho(_("Начальная цена -- %1$d золот%1$Iая|ые|ых монет%1$Iа|ы|{x."),
                                                auction->startbet);
                                }
                        }

                        obj = auction->item;
                        if ( ch->is_immortal() )
                        {
                            if (gsn_identify->getSpell( ))
                                gsn_identify->getSpell( )->run( ch, auction->item, gsn_identify, 0 );
                            return;
                        }
                        ch->pecho(
                                _("Лот: '%s{x'. Тип: %s. Экстра флаги: %s.\n\rВес: %d. Стоимость: %d. Уровень: %d."),
                                obj->getShortDescr( '1', Player::displayLang(ch) ).c_str( ),
                                item_table.message(obj->item_type, '1', Player::displayLang(ch)).c_str( ),
                                extra_flags.messages( obj->extra_flags, true, '1', Player::displayLang(ch)).c_str( ),
                                obj->weight / 10, obj->cost, obj->level );

                        // Rarity of random loot as text (docs/plans/tier-audit.md I15).
                        {
                            lang_t lang = Player::displayLang(ch);
                            switch (get_item_tier(obj)) {
                            case 1: ch->pecho(lmsg(lang, "Rarity: legendary.", "Редкость: легендарная.", "Рідкість: легендарна.")); break;
                            case 2: ch->pecho(lmsg(lang, "Rarity: epic.", "Редкость: эпическая.", "Рідкість: епічна.")); break;
                            case 3: ch->pecho(lmsg(lang, "Rarity: rare.", "Редкость: редкая.", "Рідкість: рідкісна.")); break;
                            case 4: ch->pecho(lmsg(lang, "Rarity: uncommon.", "Редкость: необычная.", "Рідкість: незвичайна.")); break;
                            case 5: ch->pecho(lmsg(lang, "Rarity: common.", "Редкость: обычная.", "Рідкість: звичайна.")); break;
                            default: break;
                            }
                        }

                        {        
                            map<DLString, bool> purposes;
                            map<DLString, bool>::iterator p;

                            for (int i = 0; i < wearlocationManager->size( ); i++) {
                                Wearlocation *loc = wearlocationManager->find( i );
                                if (loc->matches( obj ) && !loc->getPurpose( Player::displayLang(ch) ).empty())
                                    purposes[loc->getPurpose( Player::displayLang(ch) )] = true;
                            }
                            for (p = purposes.begin( ); p != purposes.end( ); p++)
                                ch->pecho( p->first.c_str( ) );
                        }

                        if  (obj->item_type == ITEM_WEAPON) {
                                ch->pecho(_("Тип оружия: %s (%s), среднее повреждение %d."),
                                           weapon_class.message(obj->value0(), '1', Player::displayLang(ch) ).c_str( ),
                                           weapon_class.name( obj->value0() ).c_str( ),
                                           weapon_ave(obj));
                        }

                        if (obj->timer != 0) {
                            ch->pecho(_("{WЭтот предмет исчезнет через %1$d мину%1$Iту|ты|т после продажи.{x"), obj->timer);
                        }

                        return;
                }
                else
                {
                        ch->pecho(_("Что ты хочешь выставить на аукцион?"));
                        return;
                }
        }

        if (arg_is_switch_off( arg1 ))
        {
                ch->pecho(_("Канал Аукциона теперь {Rвыключен{x."));
                SET_BIT(ch->comm,COMM_NOAUCTION);
                return;
        }
        
        if (ch->is_immortal() && arg_is_strict(arg1, "stop"))
        {
                if (auction->item == 0)
                {
                        ch->pecho(_("На аукцион ничего не выставлено. Будь внимательней!"));
                        return;
                }
                else /* stop the auction */
                {
                        talk_auction(_("Продажа остановлена Богами. Лот '%1$O1{Y' конфискован{x."),
                                auction->item);
                        obj_to_char(auction->item, auction->seller);
                        auction->item = 0;
                        auction->seller = 0;
                        if (auction->buyer != 0) /* return money to the buyer */
                        {
                                auction->buyer->gold += auction->bet;
                                auction->buyer->pecho(_("Твои деньги возвращены."));
                        }
                        return;
                }
        }

        if (arg_is_strict(arg1, "cancel"))
        {
                if (auction->item == 0)
                {
                        ch->pecho(_("В данный момент на аукцион ничего не выставлено."));
                        return;
                }

                if (ch != auction->seller)
                {
                        ch->pecho(_("Снять с аукциона можно только свой лот."));
                        return;
                }

                if (auction->buyer != 0)
                {
                        ch->pecho(_("На лот уже сделана ставка -- снять его нельзя."));
                        return;
                }

                talk_auction(_("Лот %1$O1{Y снят с аукциона владельцем{x."), auction->item);
                auction_return_lot();
                auction_cancels[DLString( ch->getNameC( ) )] = dreamland->getCurrentTime( );
                ch->setWaitViolence( 1 );
                return;
        }

        if (arg_is_strict(arg1, "bet"))
        {
                if (auction->item != 0)
                {
                        int newbet;

                        if ( ch == auction->seller )
                        {
                                ch->pecho(_("Ты не можешь купить свой же лот."));
                                return;
                        }

                        if (auction->item->pIndexData->limit != -1 && auction->item->isAntiAligned(ch)) {
                            ch->pecho(_("Твоя натура не позволит тебе владеть этим предметом."));
                            return;
                        }

                        /* make - perhaps - a bet now */
                        if (argument[0] == '\0')
                        {
                                ch->pecho(_("Какую ставку ты хочешь сделать на этот лот?"));
                                return;
                        }

                        int currentbet = max(auction->bet, auction->startbet);
                        newbet = parsebet(currentbet, argument);

                        if ((auction->startbet != 0) && (newbet < (auction->startbet + 1)))
                        {
                                ch->pecho(_("Тебе необходимо повысить ставку хотя бы на один золотой выше начальной цены."));
                                return;
                        }

                        if (newbet < (auction->bet + 1))
                        {
                                ch->pecho(_("Тебе необходимо повысить ставку хотя бы на один золотой выше текущей ставки."));
                                return;
                        }

                        if (newbet > ch->gold)
                        {
                                ch->pecho(_("У тебя нет необходимой суммы!"));
                                return;
                        }

                        /* the actual bet is OK! */

                        /* return the gold to the last buyer, if one exists */
                        if (auction->buyer != 0)
                                auction->buyer->gold += auction->bet;

                        ch->gold -= newbet; /* substract the gold - important :) */
                        auction->buyer = ch;
                        auction->bet   = newbet;
                        auction->going = 0;
                        auction->pulse = PULSE_AUCTION; /* start the auction over again */

                        talk_auction(_("На %1$O4{Y получена новая ставка: %2$d золот%2$Iая|ые|ых монет%2$Iа|ы|{x.\n\r"),
                                auction->item, newbet);
                        return;

                }
                else
                {
                        ch->pecho(_("В данный момент на аукцион ничего не выставлено."));
                        return;
                }
        }

        /* finally... */

        obj = get_obj_carry (ch, arg1 ); /* does char have the item ? */

        if (obj == 0)
        {
                ch->pecho(_("У тебя нет этого."));
                return;
        }

        if (obj->timer != 0 && obj->timer < AUC_TIMER_CUTOFF)
        {
                ch->pecho(_("Этот предмет нельзя выставить на аукцион -- он исчезнет всего через %1$d минут%1$Iу|ы|."), obj->timer);
                return;
        }

        if (IS_OBJ_STAT(obj, ITEM_NOSELL)) {
            ch->pecho(_("Этот предмет не подлежит продаже."));
            return;
        }
        if (IS_OBJ_STAT(obj, ITEM_NODROP) || IS_OBJ_STAT(obj, ITEM_NOREMOVE)) {
            ch->pecho(_("С этого предмета нужно снять проклятие перед продажей."));
            return;
        }
 
        if (auction->item == 0) {
                if (ch->desc && banManager->check( ch->desc, BAN_COMMUNICATE )) {
                    ch->pecho( _("Ты не можешь ничего выставлять на аукцион.") );
                    return;
                }

                int relist = auction_relist_wait( ch );
                if (relist > 0) {
                    int minutes = (relist + 59) / 60;
                    ch->pecho( _("Ты недавно снял%1$Gо||а лот с аукциона. Новый можно выставить через %2$d минут%2$Iу|ы|."),
                               ch, minutes );
                    return;
                }

                switch (obj->item_type)
                {
                case ITEM_MONEY:
                case ITEM_CORPSE_PC:
                case ITEM_CORPSE_NPC:
                case ITEM_TATTOO:
                case ITEM_CRAFT_TATTOO:
                        oldact_p(_("Ты не можешь выставить на аукцион $T."),
                                ch, 0, item_table.message(obj->item_type).c_str( ),TO_CHAR,POS_SLEEPING);
                        return;
                default:
                        obj_from_char (obj);
                        auction->item = obj;
                        auction->bet = 0;         /* obj->cost / 100 */
                        auction->startbet = parsebet (auction->startbet, argument);
                        auction->buyer = 0;
                        auction->seller = ch;
                        auction->pulse = PULSE_AUCTION;
                        auction->going = 0;

                        msg = fmt(0, _("{1{YНа аукцион выставлен новый лот -- {2%O1!"), auction->item);                           
                        talk_auction(_("{1{YНа аукцион выставлен новый лот -- {2%O1!"), auction->item);
                        // Discord relay in English (%O renders the item's EN short_descr).
                        {
                            DLString discord = fmtLang(LANG_EN,
                                _("{1{YНа аукцион выставлен новый лот -- {2%O1!"), auction->item);
                            // The relays carry the start price too: off-game
                            // readers decide whether to log in from it.
                            if (auction->startbet != 0) {
                                discord += " " + fmtLang(LANG_EN,
                                    _("Начальная цена: %1$d золот%1$Iая|ые|ых монет%1$Iа|ы|{x."), auction->startbet);
                                msg += " " + fmt(0,
                                    _("Начальная цена: %1$d золот%1$Iая|ые|ых монет%1$Iа|ы|{x."), auction->startbet);
                            }
                            send_to_discord_stream(":moneybag: " + discord);
                        }
                        send_telegram(msg);

                        if (auction->startbet == 0)
                        {
                                talk_auction(_("Начальная цена владельцем не установлена{x."));
                        }
                        else
                        {
                                talk_auction(_("Начальная цена: %1$d золот%1$Iая|ые|ых монет%1$Iа|ы|{x."),
                                        auction->startbet);
                        }
                        wiznet( 0, 0, 0, "Продавец -- %C1", ch );
                        return;

                } /* switch */
        }
        else
        {
                oldact_p(_("Попробуй позже! Кто-то другой уже выставил на аукцион $o4!"),
                        ch,auction->item,0,TO_CHAR,POS_RESTING);
                return;
        }
}

