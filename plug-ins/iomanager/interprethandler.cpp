/* $Id$
 *
 * ruffina, 2004
 */
#include "interp.h"
#include "json/json.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"


#include "ban.h"
#include "colour.h"
#include "telnet.h"
#include "interprethandler.h"
#include "descriptor.h"
#include "outofband.h"
#include "resume.h"
#include "webprompt.h"

#include "pcharacter.h"
#include "npcharacter.h"
#include "object.h"
#include "player_utils.h"
#include "char_weight.h"
#include "lang.h"
#include "commandinterpreter.h"
#include "commandbase.h"
#include "playerattributes.h"
#include "objectbehavior.h"
#include "areaquestutils.h"
#include "core/behavior/behavior_utils.h"
#include "room.h"
#include "skillreference.h"
#include "door_utils.h"
#include "websocketrpc.h"
#include "wiznet.h"
#include "act.h"
#include "merc.h"

#include "def.h"
#include "l10n.h"
#include "desire.h"
#include "affecthandler.h"
#include "affect.h"
#include "skill.h"

LIQ(none);
DESIRE(bloodlust);

GSN(berserk);
GSN(frenzy);
GSN(hide);
GSN(fade);
GSN(poison);
GSN(charm_person);
GSN(sleep);

static const unsigned char go_ahead_str[] = { IAC, GA };
static const unsigned char end_of_record_str[] = { IAC, EOR };

/* The client gets IAC EOR or IAC GA right after the prompt. */
static bool marks_prompt_end( Descriptor *d, Character *ch )
{
    return IS_SET( d->oob_proto, OOB_EOR ) || IS_SET( ch->comm, COMM_TELNET_GA );
}

const char * sunlight_ru [4] = { "темно", "светает", "светло", "сумерки" };    

static bool rprog_command( Room *room, Character *actor, const DLString &cmdName, const DLString &cmdArgs )
{
    aquest_trigger(room, actor, "Command", "Css", actor, cmdName.c_str(), cmdArgs.c_str());	
    FENIA_CALL(room, "Command", "Css", actor, cmdName.c_str( ), cmdArgs.c_str( ));
    BEHAVIOR_CALL(room, command, actor, cmdName, cmdArgs);
    return false;
}

static bool mprog_command( Character *ch, Character *actor, const DLString &cmdName, const DLString &cmdArgs )
{
    FENIA_CALL(ch, "Command", "Css", actor, cmdName.c_str( ), cmdArgs.c_str( ));
    FENIA_NDX_CALL(ch->getNPC( ), "Command", "CCss", ch, actor, cmdName.c_str( ), cmdArgs.c_str( ));
    BEHAVIOR_CALL(ch->getNPC( ), command, actor, cmdName, cmdArgs);
    return false;
}

static bool mprog_input( Character *ch, const DLString &line )
{
    FENIA_CALL(ch, "Input", "s", line.c_str());
    FENIA_NDX_CALL(ch->getNPC( ), "Input", "Cs", ch, line.c_str());
    return false;
}

static bool oprog_command( Object *obj, Character *actor, const DLString &cmdName, const DLString &cmdArgs )
{
    FENIA_CALL(obj, "Command", "Css", actor, cmdName.c_str( ), cmdArgs.c_str( ));
    FENIA_NDX_CALL(obj, "Command", "OCss", obj, actor, cmdName.c_str( ), cmdArgs.c_str( ));
    BEHAVIOR_CALL(obj, command, actor, cmdName, cmdArgs);
    return false;
}

static bool omprog_command( Character *actor, const DLString &cmdName, const DLString &cmdArgs )
{
    for (Object *obj = actor->in_room->contents; obj; obj = obj->next_content)
        if (oprog_command( obj, actor, cmdName, cmdArgs ))
            return true;

    for (Character *ch = actor->in_room->people; ch; ch = ch->next_in_room) {
        if (mprog_command( ch, actor, cmdName, cmdArgs ))
            return true;

        for (Object *obj = ch->carrying; obj; obj = obj->next_content)
            if (oprog_command( obj, actor, cmdName, cmdArgs ))
                return true;
    }

    return false;
}

static bool can_see_room_details(Character *ch)
{
    if (ch->getConfig( ).holy
        || (ch->in_room->isDark( ) && ch->seesInDark( ))
        || (!ch->in_room->isDark( ) && !IS_AFFECTED(ch, AFF_BLIND)))
    {
        return true;
    }

    return false;
}

static bool can_see_sunlight(Character *ch)
{
    return !IS_SET(ch->in_room->room_flags, ROOM_INDOORS);
}

static char sector_type_color(int type)
{
    switch (type) {
        case SECT_CITY:
        case SECT_INSIDE:
            return 'W';
        case SECT_AIR: 
            return 'C';
        case SECT_FOREST: 
            return 'g';
        case SECT_FIELD:
        case SECT_HILLS: 
            return 'G';
        case SECT_MOUNTAIN: 
            return 'y';
        case SECT_WATER_SWIM: 
            return 'B';
        case SECT_WATER_NOSWIM:
        case SECT_UNDERWATER: 
            return 'b';            
        case SECT_DESERT: 
            return 'Y';
        default: 
            return 'D';
    }
}

int
InterpretHandler::handle(Descriptor *d, char *arg)
{
    InterpretArguments iargs;
    static int phases[] = {
        CMDP_PREFIX,
        CMDP_SUBST_ALIAS,
        CMDP_LOG_INPUT,
        CMDP_GRAB_WORD,
        CMDP_FIND,
        CMDP_LOG_CMD,
        0
    };

    iargs.d = d;
    iargs.ch = d->character;
    iargs.line = arg;
    iargs.phases = phases;

    if (mprog_input(iargs.ch, iargs.line))
        return 0;

    CommandInterpreter::getThis( )->run( iargs );

    if (!iargs.pCommand) 
        return 0;

    if (iargs.pCommand->dispatch( iargs ) != RC_DISPATCH_OK)
        return 0;

    iargs.cmdName = iargs.pCommand->getName( );

    if (rprog_command( iargs.ch->in_room, iargs.ch, iargs.cmdName, iargs.cmdArgs )
        || omprog_command( iargs.ch, iargs.cmdName, iargs.cmdArgs ))
    {
        take_late_reveal( iargs.ch );
        return 0;
    }

    InterpretActorGuard guard( iargs.ch );
    iargs.pCommand->entryPoint( iargs.ch, iargs.cmdArgs );
    return 0;
}

// Health of a combatant in percent, for the %y/%o/%k prompt codes.
static void prompt_health( ostringstream &out, Character *ch, Character *who )
{
    lang_t lang = ch->getPC( ) ? Player::displayLang( ch ) : LANG_EN;

    if (who == 0)
        out << lmsg(lang, "none", "нет", "немає");
    else if (who->hit >= 0)
        out << HEALTH(who) << "%";
    else
        out << lmsg(lang, "DYING!", "ПРИ СМЕРТИ!", "ПРИ СМЕРТІ!");
}

/*
 * Bust a prompt (player settable prompt)
 * coded by Morgenes for Aldara Mud
 * bust
 */
void InterpretHandler::normalPrompt( Character *ch )
{
    ostringstream out;
    const char *str;
    PCharacter *pch = ch->getPC( );
    Character *victim = ch->fighting;

    if (ch->position == POS_FIGHTING || victim != 0)
        str = ch->batle_prompt.c_str( );        
    else
        str = ch->prompt.c_str( );

    if ( !str || !*str ) {
        ch->send_to( fmt(0, "<%dhp %dm %dmv> ",
                ch->hit.getValue( ), ch->mana.getValue( ), ch->move.getValue( )) );
        return;
    }

    if (IS_SET(ch->comm,COMM_AFK)) {
        ch->send_to(lmsg(viewerLang(ch), "{C<AFK>{x ", "{C<АФК>{x ", "{C<АФК>{x "));
        return;
    }

    while( *str ) {
        ostringstream doors;
        bool handled = false;

        if ( *str != '%' ) {
            out << *str++;
            continue;
        }

        if (*++str == '\0')
            break;

        /*
         * prompt-handling player attributes
         */
        if (!ch->is_npc( )
            && pch->getAttributes( ).handleEvent( PromptArguments( pch, *str, out ) ))
        {
            handled = true;
        }

        if (handled) {
            ++str;
            continue;
        }

        switch( *str )
        {
        default :
            out << " ";
            break;

        case 'd':
        case 'e': {
            lang_t dlang = ch->getPC( ) ? Player::displayLang( ch ) : LANG_EN;
            const char **big_names = dir_name_big;
            const char **small_names = dir_name_small;
            const char *none_word = "none";
            if (dlang == LANG_RU) {
                big_names = ru_dir_name_big;
                small_names = ru_dir_name_small;
                none_word = "нет";
            } else if (dlang == LANG_UA) {
                big_names = ua_dir_name_big;
                small_names = ua_dir_name_small;
                none_word = "немає";
            }

            for (int door = 0; door < DIR_SOMEWHERE; door++) {
                EXIT_DATA *pexit = ch->in_room->exit[door];

                if (!pexit || !ch->can_see( pexit ))
                    continue;

                if (IS_SET(pexit->exit_info, EX_CLOSED))
                    doors << small_names[door];
                else
                    doors << big_names[door];
            }
            if (doors.str( ).empty( ))
                out << none_word;
            else
                out << doors.str( );
            break;
        }

        case 'c' :
            out << endl;
            break;

        case 'n' :
            out << ch->seeName( ch );
            break;

        case 'f' :
            // A vampire's bloodlust meter; nothing for everyone else.
            if (pch && desire_bloodlust->applicable( pch )) {
                int percent = desire_bloodlust->getPercent( pch );
                if (percent >= 0)
                    out << percent << "%";
            }
            break;

        case 'y' :
            prompt_health( out, ch, ch );
            break;

        case 'o' :
            prompt_health( out, ch, victim );
            break;

        case 'k' :
            // The tank: whoever your opponent is hitting.
            prompt_health( out, ch, victim ? victim->fighting : 0 );
            break;

        case 'h' :
            out << ch->hit;
            break;

        case 'H' :
            out << ch->max_hit;
            break;

        case 'm' :
            out << ch->mana;
            break;

        case 'M' :
            out << ch->max_mana;
            break;

        case 'b' :
            out << Char::getCarryWeight( ch ) / 10;
            break;

        case 'B' :
            out << Char::canCarryWeight( ch ) / 10;
            break;

        case 'T':
            if (!IS_SET(ch->in_room->room_flags, ROOM_NO_TIME)) {
                int hour = time_info.hour;
                lang_t tlang = ch->getPC( ) ? Player::displayLang( ch ) : LANG_EN;

                out << ((hour % 12 == 0) ? 12 : hour % 12) << " ";

                if (hour > 16)
                    out << lmsg(tlang, "pm", "вечера", "вечора");
                else if (hour < 4)
                    out << lmsg(tlang, "am", "ночи", "ночі");
                else if (hour < 12)
                    out << lmsg(tlang, "am", "утра", "ранку");
                else
                    out << lmsg(tlang, "pm", "дня", "дня");
            }
            break;

        case 'v' :
            out << ch->move;
            break;

        case 'V' :
            out << ch->max_move;
            break;

        case 'x' :
            out << ch->exp;
            break;

        case 'X' :
            if (!ch->is_npc())
                out << ch->getPC()->getExpToLevel( );
            else
                out << " ";
            break;

        case 'l':
            out << ch->getRealLevel( );
            break;

        case 'L':
            if (ch->in_room && can_see_sunlight(ch)) {
                out << sunlight_ru[weather_info.sunlight];
            } else {
                out << "-";
            }
            break;

        case 'g' :
            out << ch->gold;
            break;

        case 's' :
            out << ch->silver;
            break;

        case 'S':
            if (ch->in_room && can_see_room_details(ch)) {
                int sector = ch->in_room->getSectorType();
                LiquidReference &liq = ch->in_room->getLiquid();

                bool indoors = IS_SET(ch->in_room->room_flags, ROOM_INDOORS);
                out << (indoors ? "(" : "")
                    << "{" << sector_type_color(sector) <<  sector_table.message(sector, '1', Player::displayLang(ch));
                    
                if (liq_none != liq)
                    out << "{D|{x" << liq->getShortDescr(Player::displayLang(ch)).ruscase('1');

                out << "{w"
                    << (indoors ? ")" : "");

            } else {
                out << "";
            }
            break;

        case 'r' :
            if (ch->in_room != 0) {
                if (can_see_room_details(ch)) {
                    out << ch->in_room->getName(viewerLang(ch));
                } else {
                    out << fmt(ch, _("темнота"));
                }
            } else {
                out << " ";
            }
            break;

        case 'W' :
            out << ch->wait << "W" << ch->daze << "D";
            break;

        case 'R' :
            if ( ch->is_immortal() && ch->in_room != 0 )
                out << ch->in_room->vnum;
            else
                out << " ";
            break;

        case 'z' :
            if ( ch->is_immortal() && ch->in_room != 0 )
                out << ch->in_room->areaName(viewerLang(ch));
            else
                out << " ";
            break;

        case '%' :
            out << "%%";
            break;
        }

        ++str;
    }

    DLString result = out.str( );

    // A trailing %c would land the GA/EOR marker on an empty line after the prompt,
    // and Mudlet would treat that empty line as the prompt.
    if (ch->desc && marks_prompt_end( ch->desc, ch ))
        while (!result.empty( ) && (result.back( ) == '\n' || result.back( ) == '\r'))
            result.pop_back( );

    ch->send_to( result );
}


/*
 * The structured prompt: vitals, room, affects, group etc. Web clients get it as
 * the "prompt" frame; telnet clients with GMCP get prompt["args"][0] through the
 * "prompt" out-of-band command (plug-ins/gmcp).
 */
static void build_prompt(Descriptor *d, Character *ch, Json::Value &prompt, bool web)
{
    prompt["command"] = "prompt";
    prompt["args"][0]["hit"] = ch->hit.getValue();
    prompt["args"][0]["max_hit"] = ch->max_hit.getValue();
    prompt["args"][0]["mana"] = ch->mana.getValue();
    prompt["args"][0]["max_mana"] = ch->max_mana.getValue();
    prompt["args"][0]["move"] = ch->move.getValue();
    prompt["args"][0]["max_move"] = ch->max_move.getValue();
    prompt["args"][0]["vnum"] = ch->in_room ? ch->in_room->vnum : 0;
    prompt["args"][0]["area"] = DLString(
            ch->in_room ? ch->in_room->areaIndex()->area_file->file_name : "");
    // Player sex lets the web map resolve gender (flexer) switches in room text to the
    // viewer's own form ("neutral"/"male"/"female"/"either"); see mudjs flexer.js.
    prompt["args"][0]["sex"] = sex_table.name( ch->getSex( ) );
    // Player display language (from 'config language') lets the web map pick room and
    // area names in the viewer's language; mudjs reads b.lang ("en"/"ru"/"ua").
    prompt["args"][0]["lang"] = lang2attr( Player::displayLang( ch ) ).c_str( );
    /* Session resume token (resume.h). Rides the prompt because the prompt is
     * the one thing a web client is guaranteed to receive while playing, so the
     * copy in its tab is never more than one command stale. */
    if (web && ch->getPC( ))
        prompt["args"][0]["resume"] = resume_token_issue( ch->getPC( ) ).c_str( );

    if (ch->fighting) {
        prompt["args"][0]["fight"] = HEALTH(ch->fighting);
    } else {
        prompt["args"][0]["fight"] = 0;
    }

    /* Rage: berserk or frenzy. The affects panel ships localized labels only, so the
     * client cannot tell these two apart from any other buff -- hence a flag of its
     * own. mudjs paints a far heavier blood vignette while it is set (main.css
     * body.mud-rage). */
    prompt["args"][0]["rage"] =
        (ch->isAffected( gsn_berserk ) || ch->isAffected( gsn_frenzy )) ? 1 : 0;

    /* State glows: mudjs paints a coloured inner vignette per state (main.css
     * body[data-glow=...]). The affects panel ships localized labels only, so the
     * client can't tell these states apart from any other buff -- hence a flag each,
     * same as rage above. All flavour, never the only signal: the panel and the
     * in-game messages carry the real state for screen readers.
     *   blind  -> white, heavy (blindness spell, dirt kick -- any AFF_BLIND)
     *   mind   -> purple  (charmed / magically asleep / stunned)
     *   faerie -> pink    (faerie fire -- lit up, easier to hit)
     *   poison -> green
     *   fade   -> heavy grey
     *   hide   -> grey */
    prompt["args"][0]["blind"]  = IS_AFFECTED( ch, AFF_BLIND ) ? 1 : 0;
    prompt["args"][0]["faerie"] = IS_AFFECTED( ch, AFF_FAERIE_FIRE ) ? 1 : 0;
    prompt["args"][0]["hide"]   = ch->isAffected( gsn_hide ) ? 1 : 0;
    prompt["args"][0]["fade"]   = ch->isAffected( gsn_fade ) ? 1 : 0;
    prompt["args"][0]["poison"] = ch->isAffected( gsn_poison ) ? 1 : 0;
    prompt["args"][0]["mind"]   =
        (ch->isAffected( gsn_charm_person )
            || ch->isAffected( gsn_sleep )
            || ch->position == POS_STUNNED) ? 1 : 0;

    // Call various web prompt handlers to write out complex stuff defined in other plugins,
    // such as group information, weather, time etc.
    WebPromptManager::getThis( )->handle( d, ch, prompt );
}

void
InterpretHandler::webPrompt(Descriptor *d, Character *ch)
{
    Json::Value prompt;

    build_prompt( d, ch, prompt, true );
    d->writeWSCommand(prompt);
}

/*
 * Extra prompt lines from affects, e.g. the sailor's "You're sailing on
 * your ship X": the Fenia trigger Prompt of the affect handler, (ch, af),
 * returns a line or "". Each line goes on its own row above the prompt.
 */
static DLString afprog_prompt_one( AffectHandler *ah, Character *ch, Affect *paf )
{
    FENIA_STR_CALL( ah, "Prompt", "CA", ch, paf );
    return DLString::emptyString;
}

static void afprog_prompt( Character *ch )
{
    for (auto &paf: ch->affected.findAllWithHandler( )) {
        AffectHandler::Pointer ah = paf->type->getAffect( );

        if (!ah)
            continue;

        DLString rc = afprog_prompt_one( *ah, ch, paf );

        if (!rc.empty( ))
            ch->send_to( rc + "\n\r" );
    }
}

void
InterpretHandler::prompt(Descriptor *d)
{
    Character *ch;

    if (d->connected != CON_PLAYING)
        return;

    /* XXX after each output, buffer overflow can occur.
     * we must throw an exception and not just close the descriptor
     */
    ch = d->character->getPC( );

    battlePrompt( ch );

    if (is_websock(d))
        webPrompt(d, d->character);
    else if (IS_SET(d->oob_proto, OOB_GMCP)) {
        Json::Value prompt;

        build_prompt( d, d->character, prompt, false );
        outOfBandManager->run( "prompt", PromptArgs( d, prompt["args"][0] ) );
    }

    // 'compact' config option retired -- the blank line before the prompt is always sent.
    d->send("\n\r");

    if (IS_SET( ch->comm, COMM_PROMPT )) {
        afprog_prompt( ch );
        normalPrompt( ch );
    }

    if (!marks_prompt_end( d, ch ))
        return;

    if (IS_SET( d->oob_proto, OOB_EOR ))
        d->sendTelnet(end_of_record_str, sizeof(end_of_record_str));
    else
        d->sendTelnet(go_ahead_str, sizeof(go_ahead_str));
}

/*
 * battle prompt
 */
void InterpretHandler::battlePrompt( Character *ch )
{
    Character *victim;
    int percent;

    victim = ch->fighting;

    if (!victim || !ch->can_see( victim ))
        return;

    if( victim->max_hit > 0 )
        percent = HEALTH(victim);
    else
        percent = -1;

    if( percent >= 100 )
        ch->pecho( _("%1$^C1 {Cв прекрасном состоянии.{x"), victim );
    else if( percent >= 90 )
        ch->pecho( _("%1$^C1 {Bиме%1$nет|ют несколько царапин.{x"), victim );
    else if( percent >= 75 )
        ch->pecho( _("%1$^C1 {Bиме%1$nет|ют несколько небольших синяков и царапин.{x"), victim );
    else if( percent >= 50 )
        ch->pecho( _("%1$^C1 {Gиме%1$nет|ют довольно много ран.{x"), victim );
    else if( percent >= 30 )
        ch->pecho( _("%1$^C1 {Yиме%1$nет|ют несколько больших, опасных ран и царапин.{x"), victim );
    else if( percent >= 15 )
        ch->pecho( _("%1$^C1 {Mвыгляд%1$nит|ят сильно поврежденн%1$Gым|ым|ой|ыми.{x"), victim );
    else if( percent >= 0 )
        ch->pecho( _("%1$^C1 {Rв ужасном состоянии.{x"), victim );
    else
        ch->pecho( _("%1$^C1 {Rистека%1$nет|ют кровью.{x"), victim );
}

void InterpretHandler::close( Descriptor *d )
{
    Character *ch = d->character;

    // A stale descriptor closing after a takeover must not touch the body
    // a newer descriptor now owns.
    if (!ch || ch->desc != d)
        return;

    // A link drop inside a switched body hands the socket back to the player's
    // own body first, so the player goes link-dead as usual instead of leaving
    // the switch stuck on a desc-less mob. If the body already has a newer
    // session, only the switch is broken and that session is left alone.
    NPCharacter *mob = ch->getNPC( );
    if (mob && mob->switchedFrom) {
        PCharacter *pch = mob->switchedFrom;
        if (!char_unswitch( pch ))
            return;
        ch = pch;
    }

    oldact(_("$c1 потеря$gло|л|ла связь с этим миром."), ch, 0, 0, TO_ROOM );
    wiznet( WIZ_LINKS, 0, ch->get_trust( ), "Net death has claimed %C1.", ch );
    ch->desc = 0;
}

/* Same wording as the Fenia nanny's taskReconnect, which covers the telnet login
 * door; the web/mobile/account doors reattach bodies in C++ and call this. */
void InterpretHandler::announceReconnect( Character *ch, bool takeover )
{
    if (!ch)
        return;

    oldact(_("$c1 восстанови$gло|л|ла связь с этим миром."), ch, 0, 0, TO_ROOM );

    if (takeover)
        wiznet( WIZ_LINKS, 0, ch->get_trust( ), "%1$^C1 снова вселил%1$Gось|ся|ась в свое тело.", ch );
    else
        wiznet( WIZ_LINKS, 0, ch->get_trust( ), "%1$^C1 восстанови%1$Gло|л|ла связь.", ch );
}

void InterpretHandler::init( Descriptor *d )
{
    d->connected = CON_PLAYING;
    d->handle_input.clear( );
    d->handle_input.push_front( new InterpretHandler );
    d->incomm[0] = '\0';
    d->inbuf[0] = '\0';
    Descriptor::recordPeak( );
}


