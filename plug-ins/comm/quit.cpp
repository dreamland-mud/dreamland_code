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
 *    Zadvinsky Aleksandr  {Kiddy}                                         *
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
 **************************************************************************/
/***************************************************************************
*        ROM 2.4 is copyright 1993-1995 Russ Taylor                           *
*        ROM has been brought to you by the ROM consortium                   *
*            Russ Taylor (rtaylor@pacinfo.com)                                   *
*            Gabrielle Taylor (gtaylor@pacinfo.com)                           *
*            Brian Moore (rom@rom.efn.org)                                   *
*        By using this code, you have agreed to follow the terms of the           *
*        ROM license, in the file Rom24/doc/rom.license                           *
***************************************************************************/

#include "dreamland.h"
#include "pcharactermanager.h"
#include "resume.h"
#include "logstream.h"
#include "dlfileop.h"
#include "integer.h"
#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "core/behavior/behavior_utils.h"
#include "commandtemplate.h"
#include "commonattributes.h"
#include "affecthandler.h"
#include "skill.h"
#include "fight_extract.h"
#include "fight.h"
#include "follow_utils.h"
#include "objectbehavior.h"
#include "wiznet.h"
#include "infonet.h"
#include "messengers.h"
#include "accountmanager.h"
#include "descriptorstatemanager.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "race.h"
#include "room.h"
#include "save.h"
#include "merc.h"
#include "descriptor.h"
#include "act.h"
#include "interp.h"
#include "object.h"
#include "character.h"
#include "clanreference.h"
#include "skillreference.h"
#include "vnum.h"
#include "movetypes.h"
#include "directions.h"
#include "terrains.h"
#include "move_utils.h"
#include "doors.h"
#include "loadsave.h"
#include "player_exp.h"
#include "def.h"
#include "l10n.h"
#include "fenia_utils.h"
#include "tohit.h"
#include "dl_strings.h"
#include "dl_ctype.h"

CLAN(invader);
CLAN(none);
GSN(evil_spirit);
GSN(suspect);

CMDRUNP( rent )
{
    ch->pecho(_("Здесь нет ренты. Просто покинь мир."));
    return;
}

static bool oprog_quit( Object *obj, Character *ch, bool count )
{
    Object *o, *o_next;
    
    FENIA_CALL( obj, "Quit", "Ci", ch, count );
    FENIA_NDX_CALL( obj, "Quit", "OCi", obj, ch, count );
    BEHAVIOR_CALL( obj, quit, ch, count );

    for (o = obj->contains; o; o = o_next) {
        o_next = o->next_content;
        oprog_quit( o, ch, count );
    }

    return false;
}


// Ko-fi supporter quit echo (account echo): one finished sentence per language,
// written by Fenia into pfile attributes echo_quit_en/ru/ua. Empty when the
// char has none, any language is missing, or support has lapsed (the text is
// kept and shows again on renewal).
static DLString quit_echo( PCharacter *pch, lang_t lang )
{
    static const char *attrNames[] = { "echo_quit_en", "echo_quit_ru", "echo_quit_ua" };
    DLString texts[3];

    for (int i = 0; i < 3; i++) {
        XMLStringAttribute::Pointer a = pch->getAttributes( ).findAttr<XMLStringAttribute>( attrNames[i] );
        if (!a || a->getValue( ).empty( ))
            return DLString::emptyString;
        texts[i] = a->getValue( );
    }

    DLString id = AccountManager::accountOf( pch->getName( ) );
    if (id.empty( ) || AccountManager::supporterUntil( id ) <= dreamland->getCurrentTime( ))
        return DLString::emptyString;

    switch (lang) {
    case LANG_EN: return texts[0];
    case LANG_UA: return texts[2];
    default:      return texts[1];
    }
}

// Colour letter of pch's name in the world news: the clan colour, white for
// no clan (a hidden clan, or one without its own colour).
// Twin of .tmp.clan.newsColor (dreamland_fenia/utils/clan).
static DLString news_name_color( PCharacter *pch )
{
    const Clan *clan = &*pch->getClan( );
    const DLString &color = clan->getColor( );

    if (clan->isHidden( ) || color.empty( ) || color == "x")
        return "W";
    return color;
}

// The echo line with every whole-word form of pch's name in the news colour
// and the rest in the default one. Forms: EN the name; RU/UA the six cases of
// the Russian/Ukrainian name, or of the plain name when that one is empty
// (the forms the echo writer got). The longest form wins at each word start.
// Twin of .tmp.premium.echoPaint (dreamland_fenia/utils/premium): same rule.
static DLString quit_echo_paint( PCharacter *pch, const DLString &text, lang_t lang )
{
    list<DLString> forms;

    if (lang == LANG_EN) {
        forms.push_back( pch->getName( ) );
    }
    else {
        DLString pad = (lang == LANG_UA ? pch->getUkrainianName( ) : pch->getRussianName( )).getFullForm( );
        if (pad.empty( ))
            pad = pch->getName( );
        for (char c = '1'; c <= '6'; c++)
            forms.push_back( russian_case( pad, c ) );
    }

    DLString color = news_name_color( pch );
    DLString out;
    size_t i = 0, n = text.size( );

    while (i < n) {
        size_t best = 0;

        if (i == 0 || !dl_isalnum( text[i - 1] ))
            for (const auto &form: forms) {
                size_t len = form.size( );
                if (len > best && text.compare( i, len, form ) == 0
                    && (i + len == n || !dl_isalnum( text[i + len] )))
                    best = len;
            }

        if (best == 0) {
            out += text[i++];
            continue;
        }

        out += "{" + color + text.substr( i, best ) + "{x";
        i += best;
    }

    return out;
}

// The quit echo of pch in lang, painted; empty when there is none.
static DLString quit_echo_news( PCharacter *pch, lang_t lang )
{
    return quit_echo_paint( pch, quit_echo( pch, lang ), lang );
}

CMDRUNP( quit )
{
    PCharacter *pch;
    Object *obj, *obj_next;
    bool fCount, fQuiet, fForced, fAuto;

    pch = ch->getPC( );

    if (!pch)
        return;

    if (pch->desc && pch->desc->connected == CON_NANNY) {
        // A session deliberately ending at the nanny (mid-login / mid-remort). Drop
        // the resume token so a stale web tab cannot resume the shell being torn down.
        resume_token_clear( pch );
        pch->desc->close( );
        return;
    }
   
    /*
     * Parse various quit flags passed as a player attribute, for situations
     * when quit is caused by deny, delete etc.
     */
    fCount = fQuiet = fForced = fAuto = false;
    XMLStringAttribute::Pointer quitFlagsAttr = pch->getAttributes( ).findAttr<XMLStringAttribute>( "quit_flags" );
    if (quitFlagsAttr) {
        // No save here: a refused quit would otherwise write the pfile on
        // every lostlink sweep pulse. A quit that goes through saves below.
        pch->getAttributes( ).eraseAttribute( "quit_flags" );

        DLString arg, args = quitFlagsAttr->getValue( );
        while (!( arg = args.getOneArgument( ) ).empty( )) {
            if (arg == "count")
                fCount = true;
            else if (arg == "quiet")
                fQuiet = true;
            else if (arg == "forced")
                fForced = true;
            else if (arg == "auto")
                fAuto = true;
        }
    }
    
    if (pch->switchedTo)
        interpret_raw( pch->switchedTo, "return" );
    
    if (pch->position == POS_FIGHTING || pch->fighting) {
        if (!fForced) {
            pch->pecho( _("Не сейчас! Тебе необходимо закончить сражение!"));
            return;
        }

        stop_fighting( pch, true );
    }

    if (pch->position  < POS_STUNNED) {
        if (!fForced) {
            pch->pecho(_("Ты еще не УМЕ%GРЛО|Р|РЛА."), pch);
            return;
        }

        pch->position = POS_STANDING;
        pch->hit = std::max( 1, (int)pch->hit );
    }
    
    if (!pch->is_immortal( ) && !fForced) {
        if (IS_VIOLENT(pch)) {
            pch->pecho(_("У тебя слишком много адреналина в крови."));
            return;
        }
        if (IS_SLAIN(pch)) {
            pch->pecho(_("Правда о твоем поражении еще не забыта."));
            return;
        }
        if (IS_KILLER(pch)) {
            pch->pecho(_("Боги еще помнят убийство, совершенное тобой."));
            return;
        }
    }

    if (IS_CHARMED(pch)) {
        if (!fForced) {
            pch->pecho( _("Ты не можешь покинуть сво%1$Gего|его|ю хозя%1$Gина|ина|йку."), pch->master);
            return;
        }

        follower_stop(pch);
    }

    if (!fForced 
        && !pch->is_immortal( )
        && Player::checkSoulJar( pch ))
    {
        pch->pecho(_("Ты не можешь покинуть этот мир! Твой дух во власти противника."));
        return;
    }

    if (auction->item != 0 && ((pch == auction->buyer) || (pch == auction->seller))) {
        if (!fForced) {
            pch->pecho(_("Подожди пока вещь, выставленная на аукцион, будет продана или возвращена."));
            return;
        }
        
        obj_to_char( auction->item, auction->seller );
        auction->item = 0;
    }

    if (!fForced
        && !pch->is_immortal()
        && IS_ROOM_AFFECTED( pch->in_room, AFF_ROOM_ESPIRIT ))
    {
        pch->pecho(_("Злые духи в этой зоне не отпускают тебя."));
        return;
    }

    if (!fForced
            && !pch->is_immortal() 
            && pch->getClan( ) != clan_invader 
            && pch->isAffected( gsn_evil_spirit ))
    {
        pch->pecho(_("Злые духи, овладевшие тобой, не позволяют тебе покинуть этот мир."));
        return;
    }

    if (!fForced
        && !pch->is_immortal()  
        && pch->isAffected(gsn_suspect))
    {
        pch->pecho(_("Ты не можешь этого сделать -- тебя ждет Суд!"));
        return;
    }

    if (!fForced
            && !pch->is_immortal( ) 
            && pch->death_ground_delay > 0
            && pch->trap.isSet( TF_NO_MOVE ))
    {
        pch->pecho(_("Сначала выберись из ловушки, а потом можно и покинуть этот мир."));
        return;
    }

    if (!pch->is_immortal( )  
            && pch->in_room->pIndexData->clan != clan_none 
            && pch->getClan() != pch->in_room->pIndexData->clan)
    {
        if (!fForced) {
            pch->pecho(_("Ты не можешь этого сделать -- здесь не твоя территория!"));
            return;
        }
        
        transfer_char( pch, 0, get_room_instance( ROOM_VNUM_TEMPLE ) );
        if (pch->pet)
            transfer_char( pch->pet, 0, pch->in_room );
    }

    undig( pch );
    pch->dismount( );

    /* Past every refusal gate, before the save: Fenia hands the pet's pack to
     * the owner and undresses charmed followers, so the save below keeps the
     * pet's items and no follower is written out wearing set bonuses. */
    gprog( "onLeaveWorld", "Cs", (Character *)pch, "quit" );

    rot_items_on_quit( pch );

    interpret_raw( pch, "save", "" );

    /* Past every refusal gate (fighting, adrenaline, ...), so this quit is really
     * happening. Drop the resume token HERE, not at the top: a lostlink auto-quit
     * that the fighting gate refuses must keep its token so the body stays
     * resumable. Cleared here, a web client's reconnect gets RESUME_FINAL and lands
     * on the nanny at once instead of burning its retry budget. */
    resume_token_clear( pch );

    PCharacterManager::quit( pch );

    pch->pecho(_("Жаль, но все хорошее когда-нибудь заканчивается."));
    
    if (pch->desc && !fQuiet)
        DescriptorStateManager::getThis( )->handle( CON_PLAYING, CON_QUIT, pch->desc );

    // The echo names the char, so a watcher who can't see them gets the stock
    // line ("someone"). Echo text is an argument, never a format string.
    bool hasEcho = !quit_echo( pch, LANG_RU ).empty( );
    if (!hasEcho)
        oldact_p(_("$c1 покину$gло|л|ла этот мир."), pch, 0, 0, TO_ROOM ,POS_DEAD);
    else if (pch->in_room)
        for (Character *rch = pch->in_room->people; rch; rch = rch->next_in_room) {
            if (rch == pch)
                continue;
            if (rch->can_see( pch ))
                rch->pecho( "%s", quit_echo_news( pch, viewerLang( rch ) ).c_str( ) );
            else
                oldact_p(_("$c1 покину$gло|л|ла этот мир."), pch, 0, rch, TO_VICT, POS_DEAD);
        }

    if (!pch->getPC( )->getAttributes( ).isAvailable("quietLogin")) {
        wiznet( WIZ_LOGINS, 0, pch->get_trust( ), "%1$#C1 покину%1$#Gло|л|ла этот мир.", pch );

        // Immortals come and go all the time; only wiznet hears about it.
        if (!pch->is_immortal( )) {
            if (hasEcho) {
                for (Descriptor *d = descriptor_list; d != 0; d = d->next)
                    if (infonet_listener( d, pch, 0 ))
                        d->character->pecho( "%s", quit_echo_news( pch, viewerLang( d->character ) ).c_str( ) );
                send_discord_orb( quit_echo( pch, LANG_EN ) );
            }
            else {
                infonet(pch, 0, _("{CВести: {%2$s%1$#C1{x покину%1$#Gло|л|ла Мир Мечты."), pch, news_name_color( pch ).c_str( ));
                send_discord_orb(fmtLang(LANG_EN, _("%1$#C1 покинул%1$#Gо||а Мир Мечты."), pch));
            }
        }
    }

    dreamland->removeOption( DL_SAVE_OBJS );

    for( obj = pch->carrying; obj ; obj = obj_next)
    {
        obj_next = obj->next_content;

        if (oprog_quit( obj, pch, fCount ))
            continue;
    }

    dreamland->resetOption( DL_SAVE_OBJS );

    save_items( pch->in_room );

    roll_drift_log( pch );

    /*
     * After extract_char the pch is no longer valid!
     */
    pch->save();
    
    Descriptor *dtmp = pch->desc;
    extract_char( pch, fCount );

    if (dtmp)
        dtmp->close( );
}



CMDRUNP( save )
{
    if( ch->is_npc() ) 
        return;

    ch->getPC( )->save();
    ch->pecho(_("Архивариус {CМира Мечты{x заносит сведения о тебе в свои манускрипты."));
    ch->setWaitViolence( 1 );
}

