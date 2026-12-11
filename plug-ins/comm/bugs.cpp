#include <jsoncpp/json/json.h>
#include "servlet.h"
#include "servlet_utils.h"
#include "commandtemplate.h"
#include "bugtracker.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "merc.h"
#include "commonattributes.h"
#include "room.h"
#include "messengers.h"
#include "act.h"
#include "l10n.h"
#include "websocketrpc.h"

CMDRUNP( nohelp )
{
    if (ch->is_npc())
        return;

    DLString txt = argument;
    txt.stripWhiteSpace( );
    if (txt.empty( )) {
        ch->pecho(_("Об отсутствии какого раздела справки ты хочешь сообщить?"));
        return;
    }

    bugTracker->reportMessage(getName(), ch->getPC(), txt);
    ch->pecho(_("Записано."));
}

CMDRUNP( bug )
{
    if (ch->is_npc())
        return;

    DLString txt = argument;
    txt.stripWhiteSpace( );
    if (txt.empty( )) {
        ch->pecho(_("О какой именно ошибке ты хочешь сообщить?"));
        return;
    }

    // A nobug penalty, or the WAI gate (bugtracker.h): one bug per day while
    // most answers to this player's bugs were "working as intended".
    if (!ch->is_immortal()) {
        long wait = bug_gate_wait(ch->getPC());

        if (wait < 0) {
            ch->pecho(_("Боги запретили тебе сообщать об ошибках."));
            return;
        }

        if (wait > 0) {
            DLString helpCmd = fmt(ch, _("помощь"));
            DLString changeCmd = fmt(ch, _("изменение список -1"));
            int hours = (int)((wait + 3599) / 3600);
            ch->pecho(_("Слишком многие твои сообщения об ошибках оказались задумкой, поэтому пока -- одно сообщение в сутки. "
                        "Следующее можно будет отправить через %1$d час%1$I|а|ов. А пока загляни в справку ({y%2$s{x) "
                        "и в последнее изменение ({y%3$s{x)."),
                      hours, web_cmd(ch, helpCmd, helpCmd).c_str(), web_cmd(ch, changeCmd, changeCmd).c_str());
            return;
        }
    }

    // BUG_WAI_NUDGE_THRESHOLD (3) or more "working as intended" answers within
    // BUG_WAI_WINDOW_DAYS (30): point at the docs first, then file it anyway.
    if (bug_wai_count(ch->getPC()) >= BUG_WAI_NUDGE_THRESHOLD) {
        DLString helpCmd = fmt(ch, _("помощь"));
        DLString changeCmd = fmt(ch, _("изменение список -1"));
        ch->pecho(_("Несколько твоих недавних сообщений об ошибках оказались задумкой, а не ошибкой. "
                    "Прежде чем писать следующее, загляни в справку ({y%1$s{x и название навыка или команды) "
                    "и в последнее изменение ({y%2$s{x) -- ответ часто уже там."),
                  web_cmd(ch, helpCmd, helpCmd).c_str(), web_cmd(ch, changeCmd, changeCmd).c_str());
    }

    bugTracker->reportMessage(getName(), ch->getPC(), txt);
    bug_gate_filed(ch->getPC());
    ch->pecho( _("Ошибка записана."));
}

CMDRUNP( typo )
{
    if (ch->is_npc())
        return;

    DLString txt = argument;
    txt.stripWhiteSpace( );
    if (txt.empty( )) {
        ch->pecho(_("О какой именно опечатке ты хочешь сообщить?"));
        return;
    }

    bugTracker->reportMessage(getName(), ch->getPC(), txt);
    ch->pecho( _("Опечатка записана."));
}

CMDRUNP( idea )
{
    // Minimum idea length, to filter out accidental triggers and one-word noise.
    static const DLString::size_type IDEA_MIN_LENGTH = 15;

    if (ch->is_npc())
        return;

    DLString txt = argument;
    txt.stripWhiteSpace( );
    if (txt.empty( )) {
        ch->pecho(_("Какой именно идейкой ты хочешь поделиться?"));
        return;
    }

    if (txt.size( ) < IDEA_MIN_LENGTH) {
        ch->pecho(_("Идейка слишком коротка -- опиши ее подробнее (хотя бы %d символов)."),
                  (int)IDEA_MIN_LENGTH);
        return;
    }

    DLString idea = txt;
    txt = fmt(0, _("от %1$C2]: %2$s"), ch, idea.c_str());
    // Let's experiment and see if this will be abused -- can always mute abusers
    // Discord relay is English (the idea text itself stays in the author's language).
    send_to_discord_stream(":bulb: [**Idea** " + fmtLang(LANG_EN, _("от %1$C2]: %2$s"), ch, idea.c_str()));
    send_telegram("[Идейка " + txt);

    bugTracker->reportMessage("idea", ch->getPC(), txt);
    ch->pecho( _("Идейка записана."));

    // Players not linked to Telegram won't see any reply from the devs, so
    // point them at the public chat where ideas get discussed.
    if (get_string_attribute(ch->getPC(), "telegram").empty())
        ch->pecho(_("Ты не привязан к Telegram -- ответ на идейку ищи в нашем чате: "
                  "{y{hlhttps://t.me/dreamland_rocks{x"));
}

/** 
 * Common servlet for /typo etc API, does the same as 'typo' command 
 * on behalf of the author id.
 */
static void bugtracker_servlet(HttpRequest &request, HttpResponse &response)
{
    Json::Value params;
    DLString message;

    if (!servlet_parse_params(request, response, params))
        return;

    if (!servlet_auth_bot(params, response)) 
        return;

    // Ensure the TG/Discord user is linked to a real player.
    PCMemoryInterface *player = servlet_find_player(params, response);
    if (!player)
        return;

    // Grab the message.
    if (!servlet_get_arg(params, response, "message", message))
        return;

    DLString msgType = request.uri.substr(1);

    // Same bug gate as the 'bug' command. The bot words the refusal itself:
    // "nobug", or "wait <seconds>".
    if (msgType == "bug" && player->getLevel() < LEVEL_IMMORTAL) {
        long wait = bug_gate_wait(player);

        if (wait != 0) {
            response.status = 403;
            response.message = "Forbidden";
            if (wait < 0)
                response.body = "nobug";
            else {
                DLString body;
                body << "wait " << wait;
                response.body = body;
            }
            return;
        }
    }

    // Log bug/typo the usual way, using URI to determine message type.
    bugTracker->reportMessage(msgType, player->getName(), message);

    if (msgType == "bug") {
        bug_gate_filed(player);
        if (!player->isOnline())
            PCharacterManager::saveMemory(player);
    }

    servlet_response_200(response, "Message logged");
}

/**
 * Telegram: /typo <message>, /bug <message>, /idea <message>, /nohelp <message>
 * Auth: bottype=telegram, token=<discord secret>
 * Args: id, message
 */
SERVLET_HANDLE(cmd_typo, "/typo")
{
    bugtracker_servlet(request, response);
}
SERVLET_HANDLE(cmd_bug, "/bug")
{
    bugtracker_servlet(request, response);
}
SERVLET_HANDLE(cmd_idea, "/idea")
{
    bugtracker_servlet(request, response);
}
SERVLET_HANDLE(cmd_nohelp, "/nohelp")
{
    bugtracker_servlet(request, response);
}

