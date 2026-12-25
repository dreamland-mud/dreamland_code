/* $Id: act_look.cpp,v 1.1.2.12.6.37 2014-09-19 11:34:32 rufina Exp $
 *
 * ruffina, 2005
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
#include <map>
#include <list>
#include <sstream>
#include <iomanip>
#include <cctype>
#include <cstring>
#include <algorithm>

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "grammar_entities_impl.h"
#include "string_utils.h"
#include "morphology.h"
#include "commandtemplate.h"
#include "command.h"
#include "commandmanager.h"
#include "mobilebehavior.h"
#include "core/behavior/behavior_utils.h"
#include "../loadsave/behavior_utils.h"
#include "skill.h"
#include "affecthandler.h"
#include "spelltarget.h"
#include "affect.h"
#include "core/object.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "pcrace.h"
#include "liquid.h"
#include "room.h"
#include "roomutils.h"
#include "roomtempdescr.h"
#include "itemutils.h"
#include "desire.h"
#include "fight.h"
#include "subclassrules.h"
#include "screenreader.h"
#include "stringlist.h"
#include "dl_ctype.h"
#include "descriptor.h"
#include "webmanip.h"
#include "websocketrpc.h"
#include "comm.h"
#include "weapontier.h"
#include "directions.h"
#include "occupations.h"
#include "player_utils.h"
#include "occupations.h"
#include "terrains.h"
#include "move_utils.h"
#include "keyhole.h"
#include "loadsave.h"
#include "msgformatter.h"
#include "../loadsave/behavior_utils.h"
#include "morphology.h"
#include "act.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"
#include "fenia_utils.h"
#include "run.h"
#include "commonattributes.h"
#include "follow_utils.h"

#define MILD(ch)     (IS_SET((ch)->comm, COMM_MILDCOLOR))

#define CLR_MOB(ch)        (MILD(ch) ? "y" : "Y")
#define CLR_PLAYER(ch)        (MILD(ch) ? "W" : "W")
#define CLR_OBJ(ch)        (MILD(ch) ? "w" : "G")
#define CLR_OBJROOM(ch)        (MILD(ch) ? "g" : "G")
#define CLR_NOEQ(ch)        (MILD(ch) ? "D" : "w")
#define CLR_RNAME(ch)        (MILD(ch) ? "W" : "W")
#define CLR_RVNUM(ch)        (MILD(ch) ? "c" : "C")

DESIRE(bloodlust);
GSN(stardust);
GSN(rainbow_shield);
GSN(demonic_mantle);
GSN(shapeshift);
GSN(steal);
GSN(manacles);
GSN(jail);
GSN(dark_shroud);
GSN(peek);
GSN(curl);
GSN(corrosion);
GSN(chill_touch);
RELIG(godiva);
PROF(druid);

/*
 * Extern functions needed
 */
bool oprog_can_fetch_corpse_pc( Character *ch, Object *container, Object *obj, bool verbose );
void show_exits_to_char( Character *ch, Room *targetRoom );
void do_look_into( Character *ch, char *arg2 );
bool smell_tracks( Character *ch, bool fManual );

/*
 * Local functions.
 */
static DLString format_obj_to_char( Object *obj, Character *ch, bool fShort );
static void do_look_object( Character *ch, Object *obj );
static void show_pockets_to_char( Object *container, Character *ch, ostringstream &buf );
void show_list_to_char( Object *list, Character *ch, bool fShort, 
                        bool fShowNothing, DLString pocket = "", Object *container = NULL );
static void show_char_to_char_0( Character *victim, Character *ch );
void show_char_to_char_1( Character *victim, Character *ch, bool fBrief );
static void show_people_to_char( Character *list, Character *ch, bool fShowMount = true );
bool show_char_equip( Character *ch, Character *victim, ostringstream &buf, bool fShowEmpty );

// Translate colour coding (tier, unusual item) into auras when screenreader is on or colours are off.
static void format_screenreader_flags(Object *obj, ostringstream &buf, Character *ch)
{
    // getPC() is the controlling player for a possessed body.
    if (!ch->getPC())
        return;

    if (!uses_screenreader(ch) && ch->getPC()->getConfig().color)
        return;

    // weapon_tiers.json "aura" is Russian only and empty for common items:
    // it decides whether a tag shows, the text comes per viewer language.
    if (!get_tier_aura(obj).empty()) {
        lang_t lang = Player::lang(ch);
        switch (get_item_tier(obj)) {
        case 1: buf << lmsg(lang, "(Legendary) ", "(Легенда) ", "(Легенда) "); return;
        case 2: buf << lmsg(lang, "(Epic) ", "(Эпик) ", "(Епік) "); return;
        case 3: buf << lmsg(lang, "(Rare) ", "(Редкое) ", "(Рідкісне) "); return;
        case 4: buf << lmsg(lang, "(Uncommon) ", "(Необычное) ", "(Незвичайне) "); return;
        default: buf << get_tier_aura(obj) << " "; return;
        }
    }

    DLString myshort = obj->getShortDescr(LANG_DEFAULT);
    if (myshort.find('{') != DLString::npos)
        buf << lmsg(Player::lang(ch), "(Bright) ", "(Яркое) ", "(Яскраве) ");
}

// Jeweler sockets: sighted players get coloured stars appended to the short name
// (see the fShort branch below); screenreader/no-colour viewers get this tag instead.
static void format_socket_mark(Object *obj, ostringstream &buf, Character *ch)
{
    if (!ch->getPC())
        return;

    if (!uses_screenreader(ch) && ch->getPC()->getConfig().color)
        return;

    DLString sockets = obj->getProperty("sockets");
    if (sockets.empty() || sockets == "0")
        return;

    buf << lmsg(Player::lang(ch), "(Socketed) ", "(Инкрустированное) ", "(Інкрустоване) ");
}

// Display aura if the item can be looted from PC corpse
static void format_loot_mark(Object *obj, ostringstream &buf, Character *ch)
{
    if (!obj->in_obj || obj->in_obj->item_type != ITEM_CORPSE_PC)
        return;

    if (!oprog_can_fetch_corpse_pc(ch, obj->in_obj, obj, false))
        return;

    if (obj->in_obj->hasOwner( ch ))
        return;

    buf << lmsg(Player::lang(ch), "({cLoot{x) ", "({cДобыча{x) ", "({cЗдобич{x) ");
}

// Mark someone else's named item, so it is obvious why it cannot be picked up
static void format_personal_mark(Object *obj, ostringstream &buf, Character *ch)
{
    if (obj->getOwner().empty())
        return;

    // Corpses are owned too, but they carry the loot mark instead.
    if (obj->item_type == ITEM_CORPSE_PC || obj->item_type == ITEM_CORPSE_NPC)
        return;

    if (obj->hasOwner( ch ))
        return;

    buf << lmsg(Player::lang(ch), "({YPersonal{x) ", "({YЛичное{x) ", "({YОсобисте{x) ");
}

// Thieves recognise goods that changed hands through the steal skill.
static void format_stolen_mark(Object *obj, ostringstream &buf, Character *ch)
{
    if (obj->getProperty("stolen").empty())
        return;

    if (!gsn_steal->usable(ch))
        return;

    buf << lmsg(Player::lang(ch), "({rStolen{x) ", "({rКраденое{x) ", "({rКрадене{x) ");
}

static void oprog_show(Object *obj, Character *ch, ostringstream &buf)
{
    if (obj->behavior)
        obj->behavior->show(ch, buf);

    for (auto &paf: obj->affected.findAllWithHandler())
        if (paf->type->getAffect())
            paf->type->getAffect( )->onShow(SpellTarget::Pointer(NEW, obj), paf, ch, buf);    
}

/*
 * Show object on the floor or in inventory/equipment/container...
 */
static DLString format_obj_to_char( Object *obj, Character *ch, bool fShort )
{
    std::ostringstream buf;
    Wearlocation *wearloc = obj->wear_loc.getElement();
    lang_t lang = Player::lang(ch);

    // Hide items without short description inside object lists.
    if (fShort && obj->getShortDescr(LANG_DEFAULT).empty())
            return "";
    
    // Hide items without long description on the floor.
    if (!fShort && obj->getDescription(LANG_DEFAULT).empty())
        return "";
    
#define FMT(cond, buf, ch, lng, color, letter)        \
    if (!(ch)->is_npc() && IS_SET((ch)->getPC()->config, CONFIG_SHORT_OBJFLAG))   \
        buf << color << ((cond) ? letter : ".");      \
    else if ((cond))                                  \
        buf << lng;                                   

    if (wearloc->displayFlags(ch, obj)) {
        format_screenreader_flags(obj, buf, ch);

        format_socket_mark(obj, buf, ch);

        format_loot_mark(obj, buf, ch);

        format_personal_mark(obj, buf, ch);

        format_stolen_mark(obj, buf, ch);

        oprog_show(obj, ch, buf);

        FMT( true, buf, ch, "", "{x", "[" );
        
        FMT( IS_OBJ_STAT(obj, ITEM_INVIS), buf, ch,
            lmsg(lang, "({DInvisible{x) ", "({DНевидимо{x) ", "({DНевидимо{x) "),
            "{D", lmsg(lang, "I", "Н", "Н") );
            
        FMT( CAN_DETECT(ch, DETECT_EVIL) && IS_OBJ_STAT(obj, ITEM_EVIL), buf, ch,
            lmsg(lang, "({RRed aura{x) ", "({RКрасная аура{x) ", "({RЧервона аура{x) "),
            "{R", lmsg(lang, "N", "З", "З") );
            
        FMT( CAN_DETECT(ch, DETECT_GOOD) && IS_OBJ_STAT(obj,ITEM_BLESS), buf, ch,
            lmsg(lang, "({CBlue aura{x) ", "({CГолубая аура{x) ", "({CБлакитна аура{x) "),
            "{C", lmsg(lang, "B", "Б", "Б") );
                
        if (obj->item_type == ITEM_PORTAL) {
            FMT( CAN_DETECT(ch, DETECT_MAGIC) && IS_OBJ_STAT(obj, ITEM_MAGIC), buf, ch, 
                lmsg(lang, "(Magic) ", "(Магическое) ", "(Магічне) "),
                "{w", lmsg(lang, "M", "М", "М") );
        } else {
            FMT( CAN_DETECT(ch, DETECT_MAGIC) && IS_OBJ_STAT(obj, ITEM_MAGIC), buf, ch,
                lmsg(lang, "(Enchanted) ", "(Заколдовано) ", "(Зачакловано) "),
                "{w", lmsg(lang, "M", "М", "М") );
        }

        FMT( IS_OBJ_STAT(obj, ITEM_GLOW), buf, ch,
            lmsg(lang, "({MGlowing{x) ", "({MПылает{x) ", "({MПалає{x) "),
            "{M", lmsg(lang, "G", "П", "П") );

        FMT( IS_OBJ_STAT(obj, ITEM_HUM), buf, ch,   
            lmsg(lang, "({cVibrating{x) ", "({cВибрирует{x) ", "({cВібрує{x) "),
            "{c", lmsg(lang, "V", "В", "В") );
    
        // Corrosion is an object affect (gsn_corrosion), not an extra-flag; show it
        // as a bit marker like the others, visible to everyone (no detect gate).
        FMT( obj->isAffected(gsn_corrosion), buf, ch,
            lmsg(lang, "({yCorrosion{x) ", "({yКоррозия{x) ", "({yКорозія{x) "),
            "{y", lmsg(lang, "C", "К", "К") );

        FMT( true, buf, ch, "", "{x", "] " );
    }
#undef FMT
    
    if (fShort)
    {
        DLString name = wearloc->displayName(ch, obj, lang);
        if (uses_screenreader(ch))
            name = screenreader_clean_name(name);
        buf << "{" << CLR_OBJ(ch) << name << "{x";

        if (obj->pIndexData->vnum > 5)        /* money, gold, etc */
            if (obj->condition <= 99 )
                buf << " [" << obj->get_cond_alias( lang ) << "]";

        // Jeweler sockets, sighted players: coloured stars next to the short name.
        // Screenreader/no-colour viewers get format_socket_mark's tag instead (above).
        if (ch->getPC() && !uses_screenreader(ch) && ch->getPC()->getConfig().color) {
            DLString sockets = obj->getProperty("sockets");
            if (!sockets.empty() && sockets != "0") {
                DLString socketstr = obj->getProperty("socketstr");
                if (!socketstr.empty())
                    buf << " (" << socketstr << ")";
            }
        }
    }
    else
    {
        if (obj->in_room 
                && RoomUtils::isWater(obj->in_room)
                && !IS_SET(obj->extra_flags, ITEM_HOVER))
        {
            ostringstream msg;
            DLString liq = obj->in_room->getLiquid()->getShortDescr(lang);

            msg << "{" << CLR_OBJ(ch) << "{1" << "%1$^O1" << "{2 ";

            switch(dice(1,3)) {
            case 1: msg << lmsg(lang,
                "floats quietly on %2$N6.",
                "тихо круж%1$nится|атся на %2$N6.",
                "тихо кружля%1$nє|ють на %2$N6.");break;
            case 2: msg << lmsg(lang,
                "drifts along %2$N3.",
                "плыв%1$nет|ут по %2$N3.",
                "пли%1$nве|вуть по %2$N3.");break;
            case 3: msg << lmsg(lang,
                "soaks in %2$N2.",
                "намока%1$nет|ют от %2$N2.",
                "намока%1$nє|ють від %2$N2.");break;
            }

            msg << "{x";

            buf << fmt( ch, msg.str().c_str( ), obj, liq.c_str( ) );
        }
        else {
            DLString longd = obj->getDescription(lang);
            if (longd.empty())
                longd = obj->getDescription(LANG_DEFAULT);
            buf << "{" << CLR_OBJROOM(ch) << longd << "{x";
        }
    }

    return buf.str( );
}

/*
 * Show list of all container pockets to a character
 */
static void show_pockets_to_char( Object *container, Character *ch, ostringstream &buf )
{
    DLString name;
    std::map<DLString, int> pockets;
    Object *obj;
    
    if (container->item_type != ITEM_CONTAINER
        || !IS_SET(container->value1(), CONT_WITH_POCKETS))
        return;

    if (IS_SET(container->value1(), CONT_PUT_ON|CONT_PUT_ON2))
        buf << fmt(ch, _("Отделения: ")) << endl;
    else if (!container->can_wear( ITEM_TAKE ))
        buf << fmt(ch, _("Полки: ")) << endl;
    else
        buf << fmt(ch, _("Карманы: ")) << endl;
    
    for (obj = container->contains; obj; obj = obj->next_content) {
        if (obj->pocket.empty( ))
            continue;
        
        pockets[obj->pocket]++;
    }

    if (pockets.empty( )) {
        buf << fmt(ch, _("      (пустые)")) << endl;
    } 
    else {
       for (std::map<DLString, int>::iterator i = pockets.begin( ); i != pockets.end( ); i++) {
           buf << "     ";
           webManipManager->decoratePocket( buf, i->first, container, ch );
           buf << "{x" << endl;
       }
    }

    buf << endl
        << fmt(ch, _("Основное отделение:")) << endl;
}


/*
 * Show a list to a character.
 * Can coalesce duplicated items.
 */
void show_list_to_char( Object *list, Character *ch, bool fShort, bool fShowNothing, DLString pocket, Object *container )
{
    ostringstream output;
    bool fCombine, fConfigCombine;
    map<DLString, int> dups;
    map<DLString, int>::iterator d;
    std::list<DLString> shortDescriptions;
    std::list<Object *> items;
    Object *obj;

    if ( ch->desc == 0 )
            return;
    
    if (container && pocket.empty( ))
        show_pockets_to_char( container, ch, output );
    
    // 'combine' config option retired -- similar items are always grouped.
    fConfigCombine = true;

    /*
     * Format the list of objects.
     */
    for ( obj = list; obj != 0; obj = obj->next_content )
    {
        DLString strShow;

        if (obj->wear_loc != wear_none)
            continue;

        // A humming item is sensed by its vibration, so blindness or darkness
        // doesn't hide it -- same rule get_obj_* already use for targeting.
        if (!ch->can_see( obj ) && !ch->can_hear( obj ))
            continue;
            
        if (pocket.empty( ) && !obj->pocket.empty( ))
            continue;

        if (!pocket.empty( ) && obj->pocket != pocket)
            continue;
        
        strShow = format_obj_to_char( obj, ch, fShort );

        if (strShow.empty( ))
            continue;

        fCombine = false;

        if (fConfigCombine) {
            /*
             * Look for duplicates, case sensitive.
             */
            d = dups.find( strShow );

            if (d != dups.end( )) {
                d->second++;
                fCombine = true;
            }
        }

        /*
         * Couldn't combine, or didn't want to.
         */
        if (!fCombine) {
            dups[strShow] = 1;
            shortDescriptions.push_back( strShow );
            // Remember actual items, to later construct a list of possible manipulations.
            // For combined lists, only the first object with a given description is going to be
            // considered, which is not exactly accurate.
            items.push_back( obj );
        }
    }


    /*
     * Output the formatted list.
     */
    if (shortDescriptions.empty( ))
    {
        if (fShowNothing)
            output << "     " << l(ch, "Ничего.") << endl;
    }
    else {
        std::list<DLString>::iterator sd;
        std::list<Object *>::iterator item;
        int iShow;
        
        for (sd = shortDescriptions.begin( ), item = items.begin( ), iShow = 0; 
             sd != shortDescriptions.end( ); 
             sd++, item++, iShow++) {
            if (iShow >= 200) {
                output << "{" << CLR_OBJ(ch)
                        << fmt(ch, _("     ...и много чего еще.{x")) << endl;
                break;
            }

            d = dups.find( *sd );

            if (fConfigCombine && d->second != 1) {
                output << fmt(0, "(%2d) ", d->second);
            }
            else
                output << "     ";

            webManipManager->decorateItem( output, *sd, *item, ch, pocket, d->second );
            output << endl;
        }
    }

    page_to_char(output.str( ).c_str( ), ch);
}


/*
 * Display PK-flags
 */
/* `victim` owns the flags, `to` is the one reading them. The old single
 * parameter was the flagged player, so the label resolved in that player's
 * language instead of the reader's; splitting them is what makes the badge
 * follow whoever is looking. */
void show_char_pk_flags( PCharacter *victim, Character *to, ostringstream &buf )
{
    struct PKFlag {
        int bit;
        char color;
        const char *descr;
    };
    static const struct PKFlag pk_flag_table [] = {
        { PK_VIOLENT, 'B', "АДРЕНАЛИН" },
        { PK_KILLER,  'R', "УБИЙЦА"  },
        { PK_THIEF,   'R', "ВОРЮГА"   },
        { PK_SLAIN,   'D', "ЖЕРТВА"   },
        { PK_GHOST,   'D', "ПРИЗРАК"   },
    };
    static const int size = sizeof(pk_flag_table) / sizeof(*pk_flag_table);

    for (int i = 0; i < size; i++)
        if (IS_SET(victim->PK_flag, pk_flag_table[i].bit))
            buf << "[{" << pk_flag_table[i].color
                << l(to, pk_flag_table[i].descr) << "{x]";
}

static void show_char_blindness(Character* ch, Character* victim, ostringstream& buf)
{
    if (IS_AFFECTED(victim, AFF_BLIND) && IS_AWAKE(victim)) {
        if (victim->fighting == ch)
            buf << fmt(ch, _("{x...вслепую размахивая во все стороны.{x")) << endl;
        else
            buf << fmt(ch, _("{x...%1$P1 выгляд%1$nит|ят слеп%1$Gым|ым|ой|ыми и дезориентированн%1$Gым|ым|ой|ыми.{x"), victim) << endl;
    }
}

static DLString oprog_show_where( Object *furniture, Character *ch, Character *looker )
{   
    FENIA_STR_CALL( furniture, "ShowWhere", "CC", ch, looker )
    FENIA_NDX_STR_CALL( furniture, "ShowWhere", "OCC", furniture, ch, looker )
    return DLString::emptyString;
}

static void show_char_position( Character *ch, Character *victim, 
                         const char *verb, int atFlag, int onFlag,
                         ostringstream &buf )
{
    int furniture_flag = 0;
    lang_t lang = Player::lang(ch);
    if (!MOUNTED(victim)) {
        // verb is the RU stem ("спит"/"сидит"/...) resolved per-viewer through
        // the catalog: EN gets the Anatolia present-continuous ("is sleeping"),
        // the noun that follows already declines per language via getShortDescr.
        buf << fmt(ch, _(verb)) << " ";

        if (victim->on != 0) {
            furniture_flag = Item::furnitureFlags(victim->on);

            DLString rc = oprog_show_where( victim->on, victim, ch );

            if (!rc.empty( ))
                buf << rc;
            else if (IS_SET(furniture_flag, atFlag))
                buf << fmt(ch, _("возле ")) << victim->on->getShortDescr( '2', lang );
            else if (IS_SET(furniture_flag, onFlag))
                buf << fmt(ch, _("на ")) << victim->on->getShortDescr( '6', lang );
            else
                buf << fmt(ch, _("в ")) << victim->on->getShortDescr( '6', lang );
        }
        else
            buf << fmt(ch, _("здесь"));

        if (victim->position == POS_SLEEPING && !IS_AFFECTED(victim, AFF_SLEEP))
            if (gsn_curl->getEffective( victim ) > 1)
                buf << fmt(ch, _(", свернувшись клубочком"));
    }
    else
        buf << fmt(ch, _("сидит здесь верхом на "))
            << (ch == victim->mount ? fmt(ch, _("тебе")) : ch->sees( MOUNTED(victim), '6' ));

    buf << "." << endl;
    show_char_blindness( ch, victim, buf );
}

static DLString oprog_show_end( Object *furniture, Character *ch, Character *looker )
{
    FENIA_STR_CALL( furniture, "ShowEnd", "CC", ch, looker ) 
    FENIA_NDX_STR_CALL( furniture, "ShowEnd", "OCC", furniture, ch, looker )
    return DLString::emptyString;
}

static DLString rprog_show_end( Room *room, Character *ch, Character *looker )
{
    DLString rc = behavior_trigger_str(room, "ShowEnd", "RCC", room, ch, looker);
    if (!rc.empty())
        return rc;
        
    FENIA_STR_CALL( room, "ShowEnd", "CC", ch, looker ) 
    return DLString::emptyString;
}

/** Decides if a long description can be displayed, or we need to specify position. 
 *  Long descriptions are only shown if a mob is still it ins initial (starting) position
 *  after area reset. Alternatively, for overridden descriptions, show it when a mob is standing.
 */
static bool can_show_long_descr(NPCharacter *nVict)
{
    if (nVict->position == nVict->start_pos 
            && !nVict->on
            && !nVict->getLongDescr(LANG_DEFAULT).empty()) 
    {
        return true;
    }

    if (nVict->position == POS_STANDING
        && !nVict->on
        && !nVict->getRealLongDescr(LANG_DEFAULT).empty())
    {
        return true;
    }

    return false;
}

/** True when a mob has nothing to show: short and long both blank once colour
 *  codes are stripped, in the reader's language and the default one. Such mobs
 *  (the rat god, 777) are props meant to be unseen, not "(Aura)  is here." lines.
 */
static bool mob_has_no_descr(NPCharacter *nVict, Character *ch)
{
    lang_t lang = Player::lang(ch);
    const DLString *texts[] = {
        &nVict->getShortDescr(lang), &nVict->getShortDescr(LANG_DEFAULT),
        &nVict->getLongDescr(lang),  &nVict->getLongDescr(LANG_DEFAULT),
    };

    for (auto t: texts) {
        DLString stripped = t->colourStrip();
        if (!stripped.stripWhiteSpace().empty())
            return false;
    }

    return true;
}

/*
 * An affect's own tail line under its bearer in the room list, e.g. a
 * sailor's "...at the helm of the boat X": the Fenia trigger ShowEnd of
 * the affect handler, (ch, af, looker), returns the text or "".
 */
static DLString afprog_show_end_one( AffectHandler *ah, Character *victim, Affect *paf, Character *looker )
{
    FENIA_STR_CALL( ah, "ShowEnd", "CAC", victim, paf, looker );
    return DLString::emptyString;
}

static void afprog_show_end( Character *victim, Character *looker, ostringstream &buf )
{
    for (auto &paf: victim->affected.findAllWithHandler( )) {
        AffectHandler::Pointer ah = paf->type->getAffect( );

        if (!ah)
            continue;

        DLString rc = afprog_show_end_one( *ah, victim, paf, looker );

        if (!rc.empty( ))
            buf << " ..." << rc << endl;
    }
}

/*
 * Show a character in the room ('look' or 'look auto')
 */
static void show_char_to_char_0( Character *victim, Character *ch )
{
    std::basic_ostringstream<char> buf;
    Character *origVict;
    NPCharacter *nVict;
    PCharacter *pVict;
    
    origVict = victim;
    victim = victim->getDoppel( );

    if (victim->is_npc( )) {
        nVict = victim->getNPC( );
        pVict = 0;

        if (mob_has_no_descr( nVict, ch ))
            return;
    }
    else {
        nVict = 0;
        pVict = victim->getPC( );
    }

    // Remember where the affect/aura/status prefixes begin, so we can put a
    // space between them and the name below. Without it "(Sanctuary)" glued
    // straight onto the long, and the web client, having no break point there,
    // wrapped in the middle of a marker instead.
    std::streamoff prefixStart = buf.tellp( );

    if (nVict && nVict->behavior)
        nVict->behavior->show( ch, buf );

    // Fenia behaviors (bedit: blacksmith, healer...) add their own aura tags,
    // then the mob instance its own (a global quest marks the mobs it picked).
    if (nVict)
        buf << npc_fenia_show( nVict, ch );

    if (pVict) {
        show_char_pk_flags( pVict, ch, buf );

        if (pVict->desc == 0 )
            buf << fmt(ch, _("[{DБез связи{x]"));

        if (IS_SET(pVict->comm, COMM_AFK ))
            buf << fmt(ch, _("[{CАФК{x]"));

        if (pVict->act.isSet(PLR_RITUAL))
            buf << fmt(ch, _("({bРитуал{x)"));

        if (IS_SET(pVict->act, PLR_WANTED))
            buf << fmt(ch, _("({RРАЗЫСКИВАЕТСЯ{x)"));

        if (pVict->isAffected(gsn_manacles ))
            buf << fmt(ch, _("({DКАНДАЛЫ{x)"));

        if (victim->isAffected(gsn_jail ))
            buf << fmt(ch, _("({DТЮРЬМА{x)"));
        
        if (pVict->invis_level >= LEVEL_HERO)
            buf << "(Wizi)";
    }

    if (RIDDEN(victim))
        buf << fmt(ch, _("({1{gОседлан%Gо||а{2)"), victim);

    if (IS_AFFECTED(victim, AFF_INVISIBLE))
        buf << fmt(ch, _("({1{DНевидим%Gо||а{2)"), victim);

    if (IS_AFFECTED(victim, AFF_IMP_INVIS))
        buf << fmt(ch, _("({1{bОчень невидим%Gо||а{2)"), victim);

    if (IS_AFFECTED(victim, AFF_HIDE))
        buf << fmt(ch, _("({1{DУкрыт%Gо||а{2)"), victim);

    if (IS_AFFECTED(victim, AFF_FADE))
        buf << fmt(ch, _("({1{DСпрятан%Gо||а{2)"), victim);

    if (IS_AFFECTED(victim, AFF_CAMOUFLAGE))
        buf << fmt(ch, _("({1{GЗамаскирован%Gо||а{2)"), victim);

    if (IS_AFFECTED(victim, AFF_CHARM))
        buf << fmt(ch, _("({1{mОчарован%Gо||а{2)"), victim);

    if (CAN_DETECT(ch, DETECT_UNDEAD)) {
        bool npcUndead = victim->is_npc() && 
            (IS_SET(victim->act, ACT_UNDEAD) || IS_SET(victim->form, FORM_SKELETAL));
    
        if (npcUndead || IS_VAMPIRE(victim))
            buf << fmt(ch, _("({1{rНежить{2)"));
    }

    if (IS_AFFECTED(victim, AFF_PASS_DOOR))
        buf << fmt(ch, _("({1{wПр{Dо{wзр{Dа{wч%Gно|ен|на{2)"), victim);

    if (IS_AFFECTED(victim, AFF_FAERIE_FIRE))
        buf << fmt(ch, _("({MРозовая Аура{x)"));

    if (IS_EVIL(victim) && CAN_DETECT(ch, DETECT_EVIL))
        buf << fmt(ch, _("({RКрасная Аура{x)"));

    if (IS_GOOD(victim) && CAN_DETECT(ch, DETECT_GOOD))
        buf << fmt(ch, _("({YЗолотая Аура{x)"));

    // Dark shroud and stardust are drawn as their own auras; a White Aura on
    // top of either reads as two auras at once, so it yields to them.
    if (IS_AFFECTED(victim, AFF_SANCTUARY)
        && !victim->isAffected(gsn_dark_shroud)
        && !victim->isAffected(gsn_stardust))
        buf << fmt(ch, _("({WБелая Аура{x)"));

    if (victim->isAffected(gsn_rainbow_shield))
        buf << fmt(ch, _("({RР{Yа{Gд{Cу{Bг{Mа{x)"));

    if (victim->isAffected(gsn_demonic_mantle))
        buf << fmt(ch, _("({RМ{Dантия{x)"));

    if (victim->isAffected(gsn_dark_shroud))
        buf << fmt(ch, _("({DАура Тьмы{x)"));

    if (victim->isAffected(gsn_stardust))
        buf << fmt(ch, _("({WЗ{wве{Wзд{wная {WП{wыль{x)"));

    // If any prefix marker was shown, separate it from the name/long with a
    // space so the line can wrap between the markers and the name -- unless the
    // last prefix already ended in a space (some behavior markers do), to avoid
    // a double space.
    if (buf.tellp( ) > prefixStart) {
        std::string prefixSoFar = buf.str( );
        if (!prefixSoFar.empty( ) && prefixSoFar[prefixSoFar.size( ) - 1] != ' ')
            buf << " ";
    }

    if (nVict)
        if (can_show_long_descr(nVict)) {
            ostringstream longd;
            lang_t lang = Player::lang(ch);
            DLString mlong = nVict->getLongDescr(lang);
            if (mlong.empty())
                mlong = nVict->getLongDescr(LANG_DEFAULT);

            longd << mlong << "{x";

            buf << "{" << CLR_MOB(ch);
            webManipManager->decorateCharacter(buf, longd.str(), victim, ch);
            buf << "{x" << endl;

            show_char_blindness( ch, victim, buf );
            ch->send_to( buf);
            return;
        }
    
    if (nVict) {
        buf << "{" << CLR_MOB(ch) << "{1";;
        webManipManager->decorateCharacter(buf, ch->sees( victim, '1' ).upperFirstCharacter(), victim, ch);
    }
    else {
        if (ch->getConfig( ).holy && origVict != victim)
            buf << "{1" << "{" << CLR_PLAYER(ch) << ch->sees( origVict, '1' ).upperFirstCharacter() << "{2 "
                << fmt(ch, _("(под личиной ")) << ch->sees( victim, '2' ) << ") ";
        else {
            buf << "{1" << "{" << CLR_PLAYER(ch);
            webManipManager->decorateCharacter( buf, ch->sees( victim, '1' ).upperFirstCharacter(), victim, ch );
            buf << "{2";
        }

        if (!IS_SET(ch->comm, COMM_BRIEF) 
            && victim->position == POS_STANDING 
            && ch->on == 0)
        {
            buf << Player::title(pVict, Player::displayLang(ch));
        }
    }

    buf << "{2";

    buf << " ";

    switch (victim->position.getValue( )) {
    case POS_DEAD:
        buf << fmt(ch, _("уже {1{RТРУП!!!{2")) << endl;
        break;

    case POS_MORTAL:
        buf << fmt(ch, _("при смерти.")) << endl;
        break;

    case POS_INCAP:
        buf << fmt(ch, _("в беспомощном состоянии.")) << endl;
        break;

    case POS_STUNNED:
        buf << fmt(ch, _("лежит без сознания.")) << endl;
        break;
        
    case POS_SLEEPING:
        show_char_position( ch, victim, "спит", SLEEP_AT, SLEEP_ON, buf );
        break;

    case POS_RESTING:
        show_char_position( ch, victim, "отдыхает", REST_AT, REST_ON, buf );
        break;

    case POS_SITTING:
        show_char_position( ch, victim, "сидит", SIT_AT, SIT_ON, buf );
        break;
            
    case POS_STANDING:
        show_char_position( ch, victim, "стоит", STAND_AT, STAND_ON, buf );
        break;

    case POS_FIGHTING:
        buf << fmt(ch, _("здесь, сражается "));

        if (victim->fighting == 0)
            buf << fmt(ch, _("неизвестно с кем..."));
        else if (victim->fighting == ch)
            buf << fmt(ch, _("с {1{RТОБОЙ!!!{2"));
        else if (victim->in_room == victim->fighting->in_room) {
            // RU/UA prepose "с "/"з " before the instrumental-case name; EN
            // takes a direct object ("fighting <name>.").
            if (Player::displayLang(ch) != LANG_EN)
                buf << fmt(ch, _("с "));
            buf << ch->sees( victim->fighting, '5') << ".";
        }
        else
            buf << fmt(ch, _("кем-то, кто ушел..."));

        buf << endl;
        show_char_blindness( ch, victim, buf );
        break;
    }

    if (HAS_SHADOW(victim))
        buf << fmt(ch, _(" ...отбрасывает странную тень.")) << endl;

    afprog_show_end( victim, ch, buf );
    
    if (victim->death_ground_delay > 0) {
        DLString rc = rprog_show_end( victim->in_room, victim, ch );

        if (!rc.empty( ))
            buf << " ... " << rc << endl;
    }
    
    if (victim->on) {
        DLString rc = oprog_show_end( victim->on, victim, ch );

        if (!rc.empty( ))
            buf << rc << endl;
    }

    ch->send_to( buf );
}

/*
 * Observation 
 */
static void show_char_diagnose( Character *ch, Character *victim, ostringstream &buf )
{
    ostringstream str;

    if (!CAN_DETECT( ch, DETECT_OBSERVATION ))
        return;

    /* Each line is resolved for the reader as it goes into the buffer, so the
     * blob handed to fmt() below is already in the reader's language; the
     * %1$n / %1$G markers inside it still decline against `victim`. */
    if (IS_AFFECTED( victim, AFF_BLIND ))
        str << l(ch, "Похоже, ничего не вид%1$nит|ят.") << endl;
    if (IS_AFFECTED( victim, AFF_SCREAM ))
        str << l(ch, "В ужасе зажима%1$nет|ют уши.") << endl;
    if (IS_AFFECTED( victim,  AFF_PLAGUE ))
        str << l(ch, "Покрыт%1$Gо||а|ы чумными язвочками.") << endl;
    if (IS_AFFECTED( victim, AFF_POISON ))
        str << l(ch, "Отравлен%1$Gо||а|ы.") << endl;
    if (IS_AFFECTED( victim, AFF_SLOW ))
        str << l(ch, "Под воздействием З А М Е Д  Л  Е  Н   И    Я.") << endl;
    if (IS_AFFECTED( victim, AFF_HASTE ))
        str << l(ch, "Под воздействием ускорения, уииии!") << endl;
    if (IS_AFFECTED( victim, AFF_WEAKEN ))
        str << l(ch, "Выгляд%1$nит|ят беспомощно и слабо.") << endl;
    if (IS_AFFECTED( victim, AFF_CORRUPTION ))
        str << l(ch, "Гни%1$nет|ют заживо.") << endl;
    if (CAN_DETECT( victim, ADET_FEAR ))
        str << l(ch, "Дрож%1$nит|ат от страха.") << endl;
    if (IS_AFFECTED( victim, AFF_CURSE ))
        str << l(ch, "Проклят%1$Gо||а|ы.") << endl;
    if (IS_AFFECTED( victim, AFF_PROTECT_EVIL ))
        str << l(ch, "Защищен%1$Gо||а|ы от зла.") << endl;
    if (IS_AFFECTED( victim, AFF_PROTECT_GOOD ))
        str << l(ch, "Защищен%1$Gо||а|ы от добра.") << endl;

    DLString details = str.str();
    if (!details.empty())
        buf << endl << fmt(ch, _("Ты замечаешь важные детали:")) << endl
            << fmt(ch, details.c_str(), victim) << endl;
}

/*
 * Show character wounds
 */
static void show_char_wounds( Character *ch, Character *victim, ostringstream &buf )
{
    int percent;

    if (victim->max_hit > 0)
        percent = HEALTH(victim);
    else
        percent = -1;

    if (percent >= 100)
        buf << l(ch, "{C в прекрасном состоянии");
    else if (percent >= 90)
        buf << fmt(ch, _("{B име%1$nет|ют несколько царапин"), victim);
    else if (percent >= 75)
        buf << fmt(ch, _("{B име%1$nет|ют несколько маленьких ран и синяков"), victim);
    else if (percent >= 50)
        buf << fmt(ch, _("{G име%1$nет|ют довольно много ран"), victim);
    else if (percent >=  30)
        buf << fmt(ch, _("{Y име%1$nет|ют несколько больших, опасных ран и царапин"), victim);
    else if (percent >= 15)
        buf << fmt(ch, _("{M выгляд%1$nит|ят сильно поврежденн%1$Gым|ым|ой|ыми"), victim);
    else if (percent >= 0 )
        buf << l(ch, "{R в ужасном состоянии");
    else
        buf << fmt(ch, _("{R истека%1$nет|ют кровью"), victim);

    buf << ".{x" << endl;
}

static void show_char_description( Character *ch, Character *vict )
{
    if(IS_VAMPIRE(vict)){
        ostringstream buf;
        // The bloodline's own form (subclass record form_desc), else the plain one.
        const Json::Value &formDesc = subclass_rules( vict )["form_desc"][lang2attr( Player::lang( ch ) )];

        if (formDesc.isString( ) && !formDesc.asString( ).empty( ))
            buf << formDesc.asString( ) << endl;
        else
            buf << fmt(ch, _("Монстр в своем ужасающем обличии. Нечисть и порождение тьмы.")) << endl
                << fmt(ch, _("Пара ярко-красных глаз и ослепительно острых клыков сверкают на фоне обсидиановой, почти черной, как ночь, кожи.")) << endl
                << fmt(ch, _("Огромное и мускулистое тело ночно%1$Gго|го|й хищни%1$Gка|ка|цы, обрамленное крыльями, какие есть у летучих мышей, замерло в ожидании.\n\r"), vict);

        // Golkonda this life (int attribute subclass_golkonda, dies at remort).
        if (!vict->is_npc( ) && vict->getPC( )->getAttributes( ).isAvailable( "subclass_golkonda" ))
            buf << fmt(ch, _("В этих глазах нет голода совсем, и почему-то от этого только страшнее.")) << endl;

        ch->send_to(buf);
        return;  
    }

    lang_t lang = Player::lang(ch);
    const DLString *descRef = &vict->getDescription(lang);
    if (descRef->empty())
        descRef = &vict->getDescription(LANG_DEFAULT);
    const char *dsc = descRef->c_str();

    if ((vict->is_npc( ) && dsc) || (!vict->is_npc( ) && dsc[0])) {
        // Normalize the terminator: some descriptions carry no trailing newline
        // (or trailing spaces), which lets the following "(race, size) name in
        // <condition>" appearance line run on and render mis-aligned. Guarantee
        // exactly one newline so the appearance line always starts fresh.
        DLString d = dsc;
        d.stripRightWhiteSpace( );
        d += "\n";
        ch->send_to( d.c_str( ) );
        return;
    }

    if (vict->getRace( )->isPC( )) {
        PCRace::Pointer pcRace = vict->getRace( )->getPC( );
        const char *rname = GET_SEX(vict, 
                                    pcRace->getMaleName( ).c_str( ),
                                    pcRace->getMaleName( ).c_str( ),
                                    pcRace->getFemaleName( ).c_str( ));
        if (ch == vict)
            oldact(_("Ты выглядишь как обычн$Gое|ый|ая $n1."), ch, rname, vict, TO_CHAR );
        else
            oldact(_("$E выглядит как обычн$Gое|ый|ая $n1."), ch, rname, vict, TO_CHAR );

        return;
    }
    
    oldact(_("Ты не видишь ничего особенного в $Z."), ch, 0, vict, TO_CHAR );
}

static void show_char_sexrace( Character *ch, Character *vict, ostringstream &buf )
{
    buf << "(";

    // Render sex+race in the viewer's DISPLAY language ('config lang').
    // EN uses a sex word + ungendered race name ("female angel"); RU/UA use
    // the gendered race name alone -- getNameFor() is display-language-aware and
    // returns the UA field (RU fallback) for UA viewers, so no sex word is needed.
    if (Player::displayLang(ch) == LANG_EN) {
        buf << GET_SEX(vict, "male", "sexless", "female")
            << " "
            << (IS_VAMPIRE(vict) ? "vampire" : vict->getRace( )->getName( ));
    } else if (IS_VAMPIRE(vict)) {
        // Vampire overrides the race name with its own gendered word per viewer lang.
        if (Player::displayLang(ch) == LANG_UA)
            buf << GET_SEX(vict, "вампір", "вампір", "вампірка");
        else
            buf << GET_SEX(vict, "вампир", "вампир", "вампирша");
    } else {
        buf << vict->getRace( )->getNameFor( ch, vict ).ruscase('1');
    }
    buf << ", " << size_table.message(vict->getSize( ), '2', Player::displayLang(ch))
        << " " << _("размера").getMessage(Player::displayLang(ch));
    buf << ") ";
}

/*
 * Does ch see through victim's veil of Godiva and into victim's inventory?
 * Asked of the Fenia global trigger onSeeThrough (dreamland_fenia
 * global/onSeeThrough: a Nosferat's page on victim). False when no handler
 * answers yes, so a world without one looks as before. A druid's battle
 * form still hides the gear: that rule is about a body, not a veil.
 */
static bool look_sees_through( Character *ch, Character *victim )
{
    return gprog( "onSeeThrough", "CC", ch, victim );
}

/*
 *  Look at somebody 
 */
void show_char_to_char_1( Character *victim, Character *ch, bool fBrief )
{
    ostringstream buf;
    Character*        vict;
    bool naked;
    
    vict = victim->getDoppel( );
    
    if (!fBrief) {
        show_char_description( ch, vict );

        // Fenia behaviors append a standard hint line: what this mob does, where to read.
        DLString hint = behavior_trigger_str( vict, "Descr", "CC", vict, ch );
        hint.stripRightWhiteSpace( );
        if (!hint.empty( ))
            ch->send_to( hint + "\n" );
    }

    // ch->sees() already yields the mount/rider name in the viewer's language
    // and grammatical case (toNoun+decline); only the connecting prose needs l10n.
    lang_t lang = Player::lang(ch);

    if (MOUNTED(vict))
        buf << ch->sees( vict, '1' )
            << lmsg(lang, " riding ", " верхом на ", " верхи на ")
            << (ch == vict->mount ? lmsg(lang, "you", "тебе", "тобі")
                                  : ch->sees( MOUNTED( vict ), '6' ))
            << endl;

    if (RIDDEN(vict)) {
        buf << ch->sees( vict, '1' );

        if (ch == vict->mount)
            buf << lmsg(lang, " with you in the saddle", " под твоим седлом", " під твоїм сідлом");
        else
            buf << lmsg(lang, " under a saddle, ridden by ", " под седлом, в котором сидит ", " під сідлом, в якому сидить ")
                << ch->sees( RIDDEN( vict ), '1' );
        buf << "." << endl;
    }
    
    show_char_diagnose( ch, victim, buf );
    show_char_sexrace( ch, vict, buf ); 
    buf << ch->sees( vict, '1' );
    show_char_wounds( ch, victim, buf );
    ch->send_to( buf);
    
    if (fBrief)
        return;
    
    buf.str( "" );
    naked = show_char_equip( ch, victim, buf, false );

    if (ch != victim && victim->getReligion() == god_godiva && !ch->is_immortal()
            && !look_sees_through( ch, victim )) {
        ch->pecho(_("\r\n{DПризрачное покрывало окутывает %1$C4, скрывая %1$P2 экипировку от твоего взора.{x"), victim);
        return;
    }
    if (victim->getProfession( ) == prof_druid && victim->isAffected(gsn_shapeshift)) {
        ch->pecho(_("\r\nБоевая трансформация скрывает экипировку от твоего взора."));
        return;
    }

    if (!naked) {
        oldact(_("\r\n$C1 использует: "), ch, 0, victim, TO_CHAR );
        ch->send_to( buf );
    }
            
    if (victim->is_npc() && victim->getNPC()->behavior)
        if (victim->getNPC()->behavior->look_inv( ch ))
            return;

    if (victim != ch 
            && !ch->is_npc()
            && (number_percent( ) < gsn_peek->getEffective( ch )
                || ch->is_immortal()
                || look_sees_through( ch, victim )))

    {
        ch->pecho( _("\n\rТы заглядываешь в инвентарь: ") );
        gsn_peek->improve( ch, true );
        show_list_to_char( victim->is_mirror() ?
                vict->carrying : victim->carrying, ch, true, true );
    }
}

/*
 * display character equip list
 */
bool show_char_equip_ex( Character *ch, Character *victim, ostringstream &buf, bool fShowEmpty, bool fShowUnseen );

bool show_char_equip( Character *ch, Character *victim, ostringstream &buf, bool fShowEmpty )
{
    return show_char_equip_ex( ch, victim, buf, fShowEmpty, fShowEmpty );
}

/*
 * fShowEmpty: list empty slots as 'nothing.'; fShowUnseen: list worn items the
 * viewer can't perceive as 'something.' (a blind owner still wears them).
 * Returns true when no item was listed.
 */
bool show_char_equip_ex( Character *ch, Character *victim, ostringstream &buf, bool fShowEmpty, bool fShowUnseen )
{
    Wearlocation::DisplayList eq;
    Wearlocation::DisplayList::iterator e;
    bool naked = true;
    Character *        vict = (victim->is_mirror( ) ? victim->getDoppel( ) : victim);

    // vict is the equipment owner (whose items we iterate), but slot labels must
    // render in the VIEWER's language (ch), not the owner's config.
    wearlocationManager->display( vict, eq, Player::lang(ch) );
    
    for (e = eq.begin( ); e != eq.end( ); e++) {
        DLString objName, wearName = e->first;
        Object *obj = e->second;

        if (!obj) {
            if (fShowEmpty)
                objName << "{" << CLR_NOEQ(ch) << lmsg(Player::lang(ch), "nothing.", "ничего.", "нічого.") << "{x";
            else
                continue;
        }
        else if (!ch->can_see( obj ) && !ch->can_hear( obj )) {
            if (fShowUnseen)
                objName = lmsg(Player::lang(ch), "something.", "нечто.", "щось.");
            else
                continue;
        }
        else 
            objName = format_obj_to_char( obj, ch, true );

        ostringstream mbuf;
        if (obj)
            webManipManager->decorateItem( mbuf, objName, obj, ch, DLString::emptyString, 1 );
        else
            mbuf << objName;

        buf << fmt(0, "%-21s %s\r\n", wearName.c_str( ), mbuf.str( ).c_str( ) );
        if (obj)
            naked = false;
    }

    return naked;
}
        


/*
 * Show people in the room
 */
static void show_people_to_char( Character *list, Character *ch, bool fShowMount )
{
    Character *rch;
    int life_count=0;

    for ( rch = list; rch != 0; rch = rch->next_in_room )
    {
        if (rch == ch)
            continue;

        if (!fShowMount && rch == ch->mount)
            continue;

        if (!rch->is_npc() && ch->get_trust() < rch->getPC()->invis_level)
            continue;
        
        if (ch->can_see( rch ))
            show_char_to_char_0( rch, ch );
        else if (!rch->is_immortal( )) {
            // Glowing eyes give away only those the dark alone hides: an
            // invisible or hidden infravision user stays unseen.
            if (rch->in_room->isDark( ) && IS_AFFECTED(rch, AFF_INFRARED )
                && IS_SET(rch->parts, PART_EYE|PART_EYESTALKS)
                && ch->can_see( rch, true ))
                ch->pecho( _("{WТы видишь взгляд {Rпылающих красных глаз{W, следящих за ТОБОЙ!{x") );
                
            life_count++;
        }
    }

    // onSenseLife (dreamland_fenia global/onSenseLife) words the line.
    if (life_count && CAN_DETECT(ch, DETECT_LIFE))
        gprog( "onSenseLife", "CRi", ch, list->in_room, life_count );
}


/*---------------------------------------------------------------------------
 * extra-description looking (for 'look' and 'read') 
 *--------------------------------------------------------------------------*/
static bool oprog_look( Object *obj, Character *ch, const char *keyword )
{
    if (behavior_trigger( obj, "Look", "OCs", obj, ch, keyword ))
        return true;

    FENIA_CALL( obj, "Look", "Cs", ch, keyword );
    FENIA_NDX_CALL( obj, "Look", "OCs", obj, ch, keyword );
    return false;
}

static bool rprog_look( Room *room, Character *ch, const char *keyword )
{
    FENIA_CALL( room, "Look", "Cs", ch, keyword );
    return false;
}

static DLString oprog_extra_descr(Object *obj, Character *ch, const char *arg)
{
    FENIA_STR_CALL( obj, "ExtraDescr", "Cs", ch, arg )
    FENIA_NDX_STR_CALL( obj, "ExtraDescr", "OCs", obj, ch, arg )

    if (obj->behavior)
        return obj->behavior->extraDescription( ch, arg );

    return DLString::emptyString;
}

// Every word of arg is a whole word of keyword, case aside. Temporary room
// descriptions (graffiti) answer only to whole words, never to a prefix, so
// 'look w' or 'look с' still reaches the exit and builder text keeps its words.
static bool temp_keyword_matches( const char *arg, const DLString &keyword )
{
    StringList words( DLString( arg ).colourStrip( ).toLower( ) );
    StringList names( keyword.toLower( ) );

    if (words.empty( ))
        return false;

    for (auto &w: words)
        if (std::find( names.begin( ), names.end( ), w ) == names.end( ))
            return false;

    return true;
}

struct EDInfo {
    EDInfo( DLString k, DLString d, Object *o, Room *r, bool def = false, bool tmp = false ) :
        keyword( k ), description( d ), source( o ), sourceRoom( r ), isDefault( def ), isTemp( tmp )
    {
    }

    DLString keyword;
    DLString description;
    Object *source;
    Room *sourceRoom;
    // Keyword matched the object itself, no extra description answered:
    // shown as a full 'look at object', same as the web client's click.
    bool isDefault;
    // A temporary room description (RoomTempDescr), not the prototype's.
    bool isTemp;
};

struct ExtraDescList : public list<EDInfo> {
    ExtraDescList( Character *ch, const char *arg, int number = 1 ) 
         : ch( ch ), arg( arg ), number( number )
    {
    }
    
    void putObjects( Object *list ) 
    { 
        for (Object *obj = list; obj != 0; obj = obj->next_content) {
            if (!ch->can_see( obj )) 
                continue;

            size_type startSize = size( );

            putObject( obj );

            if (size( ) == startSize)
                putDefaultDescription( obj );
        }
    }

    // What this one item says about the word, without the 'nothing special' line.
    void putObject( Object *obj )
    {
        DLString desc = oprog_extra_descr( obj, ch, arg );
        if (!desc.empty( ))
            push_back( EDInfo( arg, desc, obj, 0 ) );

        size_type mySize = size( );
        putDescriptions( obj->extraDescriptions, obj, 0 );

        if (size( ) == mySize)
            putDescriptions( obj->pIndexData->extraDescriptions, obj, 0 );
    }
    
    void putDefaultDescription( Object *obj )
    {
        if (obj->getKeyword().matchesUnstrict(arg)) {
            if (obj->in_room) {
                push_back( EDInfo(String::toString(obj->getKeyword()),
                                  obj->getDescription(Player::lang(ch)), obj, 0, true ) );
                return;
            }

            // Carried item, keyword matches, but it has nothing to say about this
            // word. That is a non-answer, and carried items are polled before the
            // room -- so it used to outrank the room's real extra description and
            // become result #1. A player holding any of the dozen objects keyworded
            // `sign` got "you see nothing special" instead of the bakery placard in
            // room 3009, while the full `read sign вывеска вивіска` still worked,
            // because three words no longer matched the item. Keep the line as a
            // last resort, after everything that actually answers.
            fallbacks.push_back( EDInfo(String::toString(obj->getKeyword()),
                                        l(ch, "Ты не видишь здесь ничего особенного."), obj, 0, true ) );
        }
    }

    void putDescriptions( const ExtraDescrList &edList, Object *obj, Room *room )
    {
        for (auto &ed: edList)
            if (is_name( arg, ed->keyword.c_str() ))
                push_back( EDInfo( ed->keyword, ed->description.getForLang(Player::lang(ch)), obj, room ) );
    }

    // After the room's own descriptions, whole words only.
    void putTempDescriptions( Room *room )
    {
        for (auto &ed: RoomTempDescr::list( room ))
            if (temp_keyword_matches( arg, ed->keyword ))
                push_back( EDInfo( ed->keyword, ed->description.getForLang(Player::lang(ch)), 0, room, false, true ) );
    }
    
    bool output( )
    {
        int count;
        iterator i;
        ostringstream buf;

        // Non-answers from carried items rank below every real description, and
        // only below: a `2.<word>` still numbers them, just last.
        splice( end( ), fallbacks );

        for (count = 1, i = begin( ); i != end( ); i++, count++)
            if (count == number) {
                if (i->isDefault && i->source) {
                    do_look_object( ch, i->source );
                    return true;
                }

                const ExtraDescrList *sourceEdList;
                if (i->source)
                    sourceEdList = &i->source->pIndexData->extraDescriptions;
                else if (i->isTemp)
                    sourceEdList = &RoomTempDescr::list( i->sourceRoom );
                else
                    sourceEdList = &i->sourceRoom->getExtraDescr( );
                buf << "{x";
                webManipManager->decorateExtraDescr( buf, i->description.c_str( ), *sourceEdList, ch );
                buf << endl;

                ch->send_to( buf );

                if (i->source)
                    oprog_look( i->source, ch, i->keyword.c_str( ) );
                if (i->sourceRoom)
                    rprog_look( i->sourceRoom, ch, i->keyword.c_str( ) );
                return true;
            }

        return false;
    }

    Character *ch;
    const char *arg;
    int number;
    // Keyword-matched carried items with no description for this word. Spliced
    // onto the end in output(), so they never shadow a real one.
    list<EDInfo> fallbacks;
};

// 'book:page1' or '2.book:page1': a description of that one item, for when several
// books in reach have a page1. Same item:part form as container pockets, and the
// number counts the items.
static bool look_item_extradescr( Character *ch, const char *arg, int number )
{
    DLString item = arg;
    DLString::size_type pos = item.find( ':' );
    if (pos == DLString::npos || pos == 0 || pos + 1 >= item.size( ))
        return false;

    DLString part = item.substr( pos + 1 );
    part.stripWhiteSpace( );
    item = item.substr( 0, pos );
    if (part.empty( ))
        return false;

    if (number > 1)
        item = DLString( number ) + "." + item;

    // get_obj_here also finds what the character can only hear.
    Object *obj = get_obj_here( ch, item );
    if (!obj || !ch->can_see( obj ))
        return false;

    ExtraDescList edlist( ch, part.c_str( ) );
    edlist.putObject( obj );
    return edlist.output( );
}

bool do_look_extradescr( Character *ch, const char *arg, int number )
{
    if (look_item_extradescr( ch, arg, number ))
        return true;

    ExtraDescList edlist( ch, arg, number );
    
    edlist.putObjects( ch->carrying );
    edlist.putObjects( ch->in_room->contents );
    edlist.putDescriptions( ch->in_room->getExtraDescr(), 0, ch->in_room );
    edlist.putTempDescriptions( ch->in_room );

    return edlist.output( );
}

/*---------------------------------------------------------------------------
 * 'look' subroutines 
 *--------------------------------------------------------------------------*/
static DLString rprog_descr( Room *room, Character *ch, const DLString &descr )
{   
    FENIA_STR_CALL( room, "Descr", "Cs", ch, descr.c_str( ) )
    return descr;
}

static DLString rprog_eexit_descr( Room *room, EXTRA_EXIT_DATA *peexit, Character *ch, const DLString &descr )
{   
    FENIA_STR_CALL( room, "ExtraExitDescr", "sCs", peexit->keyword, ch, descr.c_str( ) )
    return descr;
}

// onDescrChar: an affect on the looker recolours or extends the room text the
// looker sees. A separate trigger from the room-affect onDescr, because some
// affect types live on both rooms and characters (heat, evil spirit, prevent)
// and their room onDescr must not follow the character around.
static DLString afprog_descr_char( AffectHandler *ah, Character *ch, Affect *paf, const DLString &descr )
{
    FENIA_STR_CALL( ah, "DescrChar", "CAs", ch, paf, descr.c_str( ) )
    return descr;
}

// Pick a keyword to show from an extra-descr's space-separated, multi-language
// keyword blob, favouring the reader's language: Latin for EN, words with
// Ukrainian-specific letters for UA, Cyrillic-without-Ukrainian-marks for RU.
// Falls back to the first word when nothing matches the reader's script.
static DLString pick_display_keyword( const DLString &keywords, lang_t lang )
{
    DLString firstWord, firstLatin, firstCyr, firstUkr, firstRus;

    const char *p = keywords.c_str( );
    while (*p) {
        while (*p && isspace((unsigned char)*p))
            ++p;
        const char *start = p;
        while (*p && !isspace((unsigned char)*p))
            ++p;
        if (p == start)
            break;

        DLString w;
        w.assign( start, p - start );
        if (firstWord.empty( ))
            firstWord = w;

        bool cyr = false, ukr = false;
        for (auto c: w) {
            if (dl_is_cyrillic( c )) cyr = true;
            if (dl_is_ukr_specific( c )) ukr = true;
        }

        if (!cyr) {
            if (firstLatin.empty( )) firstLatin = w;
        } else {
            if (firstCyr.empty( )) firstCyr = w;
            if (ukr) {
                if (firstUkr.empty( )) firstUkr = w;
            } else {
                if (firstRus.empty( )) firstRus = w;
            }
        }
    }

    switch (lang) {
        case LANG_EN:
            if (!firstLatin.empty( )) return firstLatin;
            break;
        case LANG_UA:
            if (!firstUkr.empty( )) return firstUkr;
            if (!firstCyr.empty( )) return firstCyr;
            break;
        default: // LANG_RU and anything else
            if (!firstRus.empty( )) return firstRus;
            if (!firstCyr.empty( )) return firstCyr;
            break;
    }

    return firstWord;
}

// Announce examinable extra descriptions after a room description, for players
// who can't perceive the inline "(keyword)" hint: screenreader users and those
// browsing without colour. Driven by the room's extra-descr list rather than the
// (parentheses) markers, so it also lists "secret" extras whose keyword is
// deliberately absent from the visible text.
static DLString look_targets_hint( Character *ch, Room *room, lang_t lang )
{
    if (!ch->getPC( ))
        return DLString::emptyString;
    if (!uses_screenreader( ch ) && ch->getPC( )->getConfig( ).color)
        return DLString::emptyString;

    // The room's own first, then the temporary ones (RoomTempDescr).
    StringList targets;
    for (const ExtraDescrList *edList: { &room->getExtraDescr( ), &RoomTempDescr::list( room ) })
        for (auto &ed: *edList) {
            DLString kw = pick_display_keyword( ed->keyword, lang );
            if (!kw.empty( ))
                targets.addUnique( kw );
        }
    if (targets.empty( ))
        return DLString::emptyString;

    DLString label;
    switch (lang) {
        case LANG_EN: label = "You can look at: "; break;
        case LANG_UA: label = "Можна подивитися: "; break;
        default:      label = "Можно посмотреть: "; break;
    }

    return DLString("\n") + label + targets.join(", ") + ".";
}

// True if the text already closes its last line, colour codes after the line
// break aside. Blank text counts as closed: there is no line to end.
static bool ends_with_newline( const DLString &text )
{
    if (text.find_first_not_of( " \n\r\t" ) == DLString::npos)
        return true;

    DLString::size_type end = text.size( );
    while (end >= 2 && text.at( end - 2 ) == '{')
        end -= 2;

    return end > 0 && (text.at( end - 1 ) == '\n' || text.at( end - 1 ) == '\r');
}

// Seeing a dark room by its heat alone: no light anywhere in it, no holylight.
static bool sees_by_heat( Character *ch, Room *room )
{
    return room->isDark( ) && !ch->getConfig( ).holy && ch->seesInDark( );
}

// Repaint text in heat-sight grey: drop the builder's colours and push/pop,
// and re-assert the grey after every total reset ({x also closes links and
// visibility spans, so those tags stay untouched).
static DLString heat_tint( const DLString &text )
{
    static const char *colours = "bcgmrwyBCGMRWYD12";
    ostringstream out;

    out << "{D";
    for (const char *p = text.c_str( ); *p; p++) {
        if (*p != '{') {
            out << *p;
            continue;
        }

        if (!p[1]) {
            out << *p;
            break;
        }

        ++p;
        if (strchr( colours, *p ))
            continue;

        out << '{' << *p;
        if (*p == 'x' || *p == 'X')
            out << "{D";
    }
    out << "{x";
    return out.str( );
}

static void do_look_auto( Character *ch, Room *room, bool fBrief, bool fShowMount )
{
    ostringstream buf;
    lang_t lang = Player::lang(ch);
    DLString hint;

    if (eyes_darkened( ch )) {
        ch->pecho( _("Здесь слишком темно... ") );
        // Whatever still reaches you in the dark: glowing, lit or humming items.
        show_list_to_char( room->contents, ch, false, false );
        show_people_to_char( room->people, ch, fShowMount );
        return;
    }

    bool heat = sees_by_heat( ch, room );

    if (heat) {
        buf << "{r" << room->getName(lang) << "{x";
        // Without colour the tint is lost too: same audience as look_targets_hint.
        if (uses_screenreader( ch ) || (ch->getPC( ) && !ch->getPC( )->getConfig( ).color))
            buf << lmsg(lang, " (in the dark)", " (в темноте)", " (у темряві)");
    }
    else
        buf << "{" << CLR_RNAME(ch) << room->getName(lang) << "{x";

    if (ch->getConfig( ).holy) 
        buf << " {" << CLR_RVNUM(ch) << "[Room " << room->vnum
            << "][" << room->areaName(lang) << "{" << CLR_RVNUM(ch) << "]{x";

    buf << " " << web_edit_button(ch, "redit|show", room->vnum);
    
    buf << endl;

    if (!fBrief)
    {
        ostringstream rbuf;
        const char *dsc = room->getDescription(lang);

        // Get room description in current language, treat first '.' as space (legacy format)
        if (*dsc == '.')
            ++dsc;
        else
            rbuf << " ";
        
        // Decorate "(sign)" with web tags for extra descriptions, and "(door)"
        // markers that name a visible exit with clickable 'look' tags.
        webManipManager->decorateExtraDescr( rbuf, dsc, room->getExtraDescr(), ch, /*decorateExits=*/true );

        // Append room_description fields of all extra exits or their Fenia onExtraExitDescr overrides
        for (auto &peexit: room->extra_exits)
            if (ch->can_see( peexit ))
                rbuf << rprog_eexit_descr(room, peexit, ch, peexit->room_description.getForLang(lang));

        // Allow onDescr Fenia room trigger to override room description.
        DLString roomDescription = rprog_descr( room, ch, rbuf.str( ) );

        // Room behaviors append their own lines (a sea tier marker names the water).
        roomDescription += behavior_trigger_str( room, "Descr", "RC", room, ch );

        // Allow onDescr affect handlers to override room description. 
        for (auto &paf: room->affected.findAllWithHandler()) {
            auto ah = paf->type->getAffect();
            if (ah)
                roomDescription = ah->onDescr(SpellTarget::Pointer(NEW, ch), paf, roomDescription);
        }

        // Then the looker's own affects get a say (a mushroom trip paints the room).
        for (auto &paf: ch->affected.findAllWithHandler()) {
            auto ah = paf->type->getAffect();
            if (ah)
                roomDescription = afprog_descr_char(*ah, ch, paf, roomDescription);
        }

        // Many area descriptions are stored without a trailing line break: whatever
        // is printed next (items, people, the prompt) would be glued onto them.
        if (!ends_with_newline( roomDescription ))
            roomDescription += "\n";

        // Append resulting room description to the main output buffer.
        if (heat)
            buf << heat_tint( roomDescription );
        else
            buf << roomDescription;

        // A line for each temporary extra description that asked for one
        // ("Somebody has left (doodles) on the wall here."), its keyword made
        // clickable against the temporary descriptions alone. Read only now:
        // the Fenia hooks above may have changed them.
        DLString marks = RoomTempDescr::marks( room, lang );
        if (!marks.empty( )) {
            ostringstream mbuf;
            webManipManager->decorateExtraDescr( mbuf, marks.c_str( ), RoomTempDescr::list( room ), ch );
            if (heat)
                buf << heat_tint( mbuf.str( ) );
            else
                buf << mbuf.str( );
        }

        // For screenreader / colourless clients, list the examinable extras
        // (empty for everyone else).
        hint = look_targets_hint( ch, room, lang );
        buf << hint;
    }

    // 'autoexit' is a player option again: the exits line is read out loud on
    // every single move, so screen reader users are the ones who switch it off.
    if (ch->getPC( ) && IS_SET(ch->getPC( )->act, PLR_AUTOEXIT))
    {
        buf << endl;
        ch->send_to( buf );
        show_exits_to_char( ch, room );
    }
    else {
        // The hint line has no trailing newline of its own: without the exits
        // line after it, the first item in the room would be glued onto it.
        if (!hint.empty( ))
            buf << endl;
        ch->send_to( buf );
    }
    
    show_list_to_char( room->contents, ch, false, false );
    show_people_to_char( room->people, ch, fShowMount );
}

// A voyage under 'sail to' (Fenia utils/sea): the helm, or a group-mate in
// the same room, carries the string attribute "sailto" holding the vnum of the
// room the next step goes into. Arriving there shows nothing, because the
// script tells the stretch itself. A step anywhere else (the helm took the
// helm back) gets the normal look.
static bool sails_quietly( Character *ch )
{
    if (ch->is_npc( ) || !ch->in_room)
        return false;

    DLString here = DLString( ch->in_room->vnum );
    if (get_string_attribute( ch->getPC( ), "sailto" ) == here)
        return true;

    Character *leader = ch->leader;
    return leader && leader != ch && !leader->is_npc( )
        && leader->in_room == ch->in_room
        && is_same_group( ch, leader )
        && get_string_attribute( leader->getPC( ), "sailto" ) == here;
}

/** Config autotrack: a tracker sniffs for tracks on every step, sighted or not.
 *  Never for a ghost (typed smell refuses one too) or a ship's passenger. */
static void autotrack_move( Character *ch )
{
    if (ch->is_npc( ) || !ch->in_room || !IS_SET(ch->getPC( )->config, CONFIG_AUTOTRACK))
        return;

    if (IS_GHOST( ch ) || !IS_AWAKE( ch ) || sails_quietly( ch ))
        return;

    smell_tracks( ch, false );
}

static void do_look_move( Character *ch, bool fBrief )
{
    XMLAttributeSpeedWalk::Pointer walk;

    if (sails_quietly( ch ))
        return;

    if (!ch->is_npc( ))
        walk = ch->getPC( )->getAttributes( ).findAttr<XMLAttributeSpeedWalk>( "speedwalk" );

    // Mid-run rooms show just the name; the room the run ends in gets the full look.
    if (walk && !walk->isLastStep( )) {
        if (eyes_darkened( ch ))
            ch->pecho( _("Здесь слишком темно... ") );
        else
            ch->pecho( "{W%s{x", ch->in_room->getName(Player::lang(ch)) );
        return;
    }

    do_look_auto( ch, ch->in_room, fBrief, false );
}


static void afprog_look( Character *looker, Character *victim )
{
    for (auto &paf: victim->affected.findAllWithHandler())
        if (paf->type->getAffect())
            paf->type->getAffect( )->onLook(SpellTarget::Pointer(NEW, victim), paf, looker);
}

static void mprog_look(Character *looker, Character *victim)
{
    FENIA_VOID_CALL( looker, "Look", "CC", looker, victim );
    FENIA_NDX_VOID_CALL( looker->getNPC(), "Look", "CCC", looker, looker, victim );
    FENIA_VOID_CALL( victim, "Look", "CC", looker, victim );
    FENIA_NDX_VOID_CALL( victim->getNPC(), "Look", "CCC", victim, looker, victim );
}

static void do_look_character( Character *ch, Character *victim )
{
    if (victim->can_see( ch )) {
        if (ch == victim)
            oldact(_("$c1 смотрит на себя."),ch,0,0,TO_ROOM);
        else
        {
            oldact(_("$c1 смотрит на тебя."), ch, 0, victim, TO_VICT);
            oldact(_("$c1 смотрит на $C4."),  ch, 0, victim, TO_NOTVICT);
        }
    }

    show_char_to_char_1( victim, ch, false );
    afprog_look( ch, victim );    
    mprog_look(ch, victim);
}

/**
 * The 'look <direction>' text of an exit in the reader's language, empty if none.
 * Shared with the 'exits' command so both show the same words.
 */
DLString exit_description_text( Character *ch, EXIT_DATA *pexit )
{
    const DLString &text = pexit->description.getForLang(Player::lang(ch));
    if (text.empty())
        return text;

    // Decorate "(sign)" markers in the exit description for web clients,
    // resolving them against the room's extra descriptions -- so (runes)
    // carved on a door become clickable, same as markers in the room body.
    ostringstream ebuf;
    webManipManager->decorateExtraDescr( ebuf, text.c_str( ), ch->in_room->getExtraDescr( ), ch, /*decorateExits=*/true );
    return ebuf.str();
}

static bool do_look_direction( Character *ch, const char *arg1 )
{
    EXIT_DATA *pexit;
    int door;
    
    door = find_exit( ch, arg1, FEX_NONE );

    if (door < 0)
        return false;

    if ( ( pexit = ch->in_room->exit[door] ) == 0 )
    {
            ch->pecho( _("Ничего особенного тут.") );
            return true;
    }

    DLString descr = exit_description_text( ch, pexit );
    if (!descr.empty()) {
            ch->send_to( descr );
            ch->pecho("");
    }
    else
            ch->pecho( _("Здесь нет ничего особенного.") );

    if ( IS_SET(pexit->exit_info, EX_CLOSED) ) {
        DoorName dn = direction_doorname_langtext(pexit, '1');
        LangText lt = dn.lt();
        oldact(_("$W: тут закрыто."), ch, 0, &lt, TO_CHAR);
    }
    else if ( IS_SET(pexit->exit_info, EX_ISDOOR) ) {
        DoorName dn = direction_doorname_langtext(pexit, '1');
        LangText lt = dn.lt();
        oldact(_("$W: тут открыто."), ch, 0, &lt, TO_CHAR);
    }
    
    DoorKeyhole( ch, ch->in_room, door ).doExamine( );
    return true;
}

/* getKeyword(lang) has NO fallback: an object with no keyword in the reader's
 * language returns "", which would build a hint reading "изучить ." -- fall back
 * the way plug-ins/web/webitemmanip.cpp:92 does, and take the first word only,
 * since the hint is a command the player is meant to click or type. */
static DLString first_keyword_for( Object *obj, lang_t lang )
{
    DLString kw = obj->getKeyword( lang );
    if (kw.empty( ))
        kw = obj->getKeyword( LANG_RU );
    if (kw.empty( ))
        kw = obj->getKeyword( LANG_EN );

    return kw.getOneArgument( );
}

/* The object's own extra description: a Fenia onExtraDescr answer, then the
 * instance's, then the prototype's ED matching the object's keywords. Empty when
 * it has none. Shared with 'examine', which shows it above a container's contents. */
DLString obj_own_extra_descr( Character *ch, Object *obj )
{
        lang_t lang = Player::lang(ch);
        DLString desc = oprog_extra_descr( obj, ch, String::toString(obj->getKeyword()).c_str() );
        DLString keywords = String::toString(obj->getKeyword());

        if (desc.empty( )) {
            for (auto &ed: obj->extraDescriptions)
                if (arg_contains_someof( ed->keyword, keywords.c_str() )) {
                    desc = ed->description.getForLang(lang);
                    break;
                }
        }

        if (desc.empty( )) {
            for (auto &ed: obj->pIndexData->extraDescriptions)
                if (arg_contains_someof( ed->keyword, keywords.c_str() )) {
                    desc = ed->description.getForLang(lang);
                    break;
                }
        }

        return desc;
}

// A fountain whose liquid can be drunk right now: endless (v0 = -1) or not dried
// out, and not frozen over. Same test as the Fenia fountain behavior.
bool fountain_has_liquid( Object *obj )
{
    if (obj->isAffected( gsn_chill_touch ))
        return false;

    return obj->value0( ) < 0 || obj->value1( ) > 0;
}

// Name what flows in a fountain, so nobody drinks blood expecting water.
// Shared by look and examine.
void show_fountain_liquid( Character *ch, Object *obj )
{
    if (!fountain_has_liquid( obj ))
        return;

    Liquid *liq = liquidManager->find( obj->value2( ) );
    ch->pecho( _("Жидкость здесь -- %1$s."),
               liq->getShortDescr( Player::lang( ch ) ).ruscase( '1' ).c_str( ) );
}

// TODO show act msg, item type and wear.
static void do_look_object( Character *ch, Object *obj )
{
        ostringstream buf;
        lang_t lang = Player::lang(ch);

        buf << fmt(ch, _("Ты смотришь на {c")) << obj->getShortDescr( '4', lang ) << fmt(ch, _("{x. Это {W"))
            << item_table.message(obj->item_type, '1', lang) << "{x";


        for (int i = 0; i < wearlocationManager->size( ); i++) {
            Wearlocation *loc = wearlocationManager->find( i );
            if (loc->matches( obj ) && !loc->getPurpose(lang).empty()) {
                buf << ", " << loc->getPurpose( lang ).toLower( );
                break;
            }
        }

        buf << "." << endl;
        ch->send_to( buf.str( ) );

        DLString desc = obj_own_extra_descr( ch, obj );
        DLString keywords = String::toString(obj->getKeyword());

        if (desc.empty( )) {
            if (obj->in_room) {
                desc = obj->getDescription(lang);
                if (desc.empty())
                    desc = obj->getDescription(LANG_DEFAULT);
            }
            else
                desc = l(ch, "Ты не видишь здесь ничего особенного.");
        }

        ostringstream descBuf;
        webManipManager->decorateExtraDescr( descBuf, desc.c_str( ), obj->pIndexData->extraDescriptions, ch );
        // A long description on the floor has no line break of its own.
        if (!desc.empty( ) && desc.at( desc.size( ) - 1 ) != '\n')
            descBuf << endl;
        ch->send_to( descBuf );

        // Looking at a container says nothing about what is inside it, and nothing
        // else tells the player that a second verb does. The command name inside
        // {hc has to be the reader's own, or clicking it types something the parser
        // will not take -- so the whole line is translated, not just its frame.
        // Player idea 23111.
        if (obj->item_type == ITEM_CONTAINER) {
            DLString kw = first_keyword_for( obj, lang );
            if (!kw.empty( )) {
                // Flag only contents the player could actually reveal: examine
                // shows nothing for a closed or locked container, so promising
                // "there is something inside" one would leak what it hides. An
                // item the looker cannot see does not count either.
                bool full = false;
                if (!IS_SET(obj->value1( ), CONT_CLOSED|CONT_LOCKED))
                    for (Object *c = obj->contains; c; c = c->next_content)
                        if (ch->can_see( c )) { full = true; break; }

                // A table or a shelf is a container you put things ON, and examine
                // answers "На столе ты видишь" for it -- so do not promise "inside".
                if (IS_SET(obj->value1( ), CONT_PUT_ON|CONT_PUT_ON2)) {
                    if (full)
                        ch->pecho( _("Сверху что-то лежит, посмотреть: {y{hcизучить %1$s{x."), kw.c_str( ) );
                    else
                        ch->pecho( _("Посмотреть, что сверху: {y{hcизучить %1$s{x."), kw.c_str( ) );
                }
                else {
                    if (full)
                        ch->pecho( _("Внутри что-то есть, заглянуть: {y{hcизучить %1$s{x."), kw.c_str( ) );
                    else
                        ch->pecho( _("Заглянуть внутрь: {y{hcизучить %1$s{x."), kw.c_str( ) );
                }
            }
        }

        if (obj->item_type == ITEM_FOUNTAIN)
            show_fountain_liquid( ch, obj );

        oprog_look( obj, ch, keywords.c_str() );
}

static bool do_look_extraexit( Character *ch, const char *arg3 )
{
    EXTRA_EXIT_DATA * peexit = ch->in_room->extra_exits.find(arg3);

    if (!peexit)
        return false;

    lang_t lang = Player::lang(ch);

    if (!peexit->description.empty()
            && ch->can_see( peexit ) )
            ch->send_to( peexit->description.getForLang(lang));
    else
            ch->pecho( _("Здесь нет ничего особенного.") );

    if (!peexit->short_desc_from.empty()
        && ch->can_see( peexit ) )
    {
            if ( IS_SET(peexit->exit_info, EX_CLOSED) )
            {
                ch->pecho( _("%1$N1: тут закрыто."), peexit->short_desc_from.getForLang(lang).c_str() );
            }
            else if ( IS_SET(peexit->exit_info, EX_ISDOOR) )
            {
                ch->pecho( _("%1$N1: тут открыто."), peexit->short_desc_from.getForLang(lang).c_str()  );
            }
    }
    
    ExtraExitKeyhole( ch, ch->in_room, peexit ).doExamine( );
    return true;
}

/*-------------------------------------------------------------------------
 * 'look' command 
 *-------------------------------------------------------------------------*/
CMDRUNP( look )
{
    static const DLString ARG_AUTO = "auto";
    static const DLString ARG_MOVE = "move";
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];
    char arg3 [MAX_INPUT_LENGTH];
    Character *victim;
    int number;
    bool fAuto, fMove, fBrief, fShowMount;

    if (ch->desc == 0)
        return;

    if (ch->position < POS_SLEEPING) {
        ch->pecho( _("Ты не видишь ничего, кроме звезд!") );
        return;
    }

    if (ch->position == POS_SLEEPING) {
        ch->pecho( _("Ты ничего не видишь, ты спишь!") );
        return;
    }
    
    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );
    number = number_argument(arg1,arg3);
    fAuto = ARG_AUTO == arg1;
    fMove = ARG_MOVE == arg1;
    fBrief = !ch->is_npc( ) && IS_SET(ch->comm, COMM_BRIEF);
    fShowMount = true;

    if (eyes_blinded( ch )) {
        if (fAuto || fMove)
            ch->pecho( _("Ты не можешь видеть вещи!") );
        else
            eyes_blinded_msg( ch );

        if (fMove)
            autotrack_move( ch );

        return;
    }

    if (arg1[0] == '\0') {
        do_look_auto( ch, ch->in_room, false, fShowMount );
        return;
    }
    
    if (fAuto) {
        do_look_auto( ch, ch->in_room, fBrief, fShowMount );
        return;
    }

    if (fMove) {
        Room *here = ch->in_room;
        do_look_move( ch, fBrief );

        // The look runs scripts: one may have taken the walker elsewhere.
        if (ch->in_room == here)
            autotrack_move( ch );

        return;
    }

    if (eyes_darkened( ch )) {
        ch->pecho( _("Тебе не удается ничего разглядеть в кромешной темноте.") );
        return;
    }
    
    if (arg_is_in( arg1 ) || arg_is_on( arg1 )) {
        do_look_into( ch, arg2 );
        return;
    }

    if (( victim = get_char_room( ch, arg1 ) ) != 0) {
        do_look_character( ch, victim );
        return;
    }

    Object *obj;
    if (get_arg_id( arg1 ) && (obj = get_obj_here( ch, arg1 ))) {
        do_look_object( ch, obj );
        return;
    }
    
    if (do_look_extradescr( ch, arg3, number ))
        return;

    if (do_look_extraexit( ch, arg3 ))
        return;

    if (do_look_direction( ch, arg1 ))
        return;

    ch->pecho( _("Ты не видишь этого тут.") );
}


