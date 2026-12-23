/* $Id: configs.cpp,v 1.1.2.9.6.8 2009/11/08 17:46:27 rufina Exp $
 *
 * ruffina, 2005
 * command syntax and messages from DreamLand 2.0
 */

#include <ctime>
#include <map>

#include "configs.h"
#include "configweb.h"
#include "jsoncpp/json/json.h"

#include "player_utils.h"
#include "servlet.h"
#include "commandmanager.h"
#include "commandtemplate.h"
#include "commonattributes.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "dreamland.h"
#include "merc.h"
#include "msgformatter.h"
#include "interp.h"
#include "comm.h"
#include "descriptor.h"
#include "rpccommandmanager.h"
#include "websocketrpc.h"
#include "servlet_utils.h"
#include "accountmanager.h"
#include "fenia_utils.h"
#include "math_utils.h"
#include "act.h"
#include "arg_utils.h"
#include "def.h"
#include "l10n.h"

#define MILD(ch)     (IS_SET((ch)->comm, COMM_MILDCOLOR))

#define CLR_HEADER(ch)  (MILD(ch) ? "w" : "W")
#define CLR_NAME(ch)    (MILD(ch) ? "c" : "C")
#define CLR_YES(ch)     (MILD(ch) ? "g" : "R")
#define CLR_NO(ch)      (MILD(ch) ? "G" : "G")

static void config_scroll(PCharacter *ch, const DLString &constArguments);
static void config_scroll_print(PCharacter *ch);
static void config_telegram(PCharacter *ch, const DLString &constArguments);
static void config_telegram_print(PCharacter *ch);
static void config_discord(PCharacter *ch, const DLString &constArguments);
static void config_discord_print(PCharacter *ch);
static void config_lang(PCharacter *ch, const DLString &constArguments);
static void config_lang_print(PCharacter *ch);
static void config_latency_print(PCharacter *ch);
static void config_color(PCharacter *ch, const DLString &constArguments);
static void config_color_print(PCharacter *ch);
static void config_persist(PCharacter *ch, const DLString &key);
static bool config_value_read(PCharacter *ch, const DLString &key, Json::Value &value);
static void config_changed(PCharacter *ch, const DLString &key, bool on);

/** One of the options the command handles by name: read what it is now, hand the
 *  argument to its own handler, and see whether anything actually moved.
 *
 *  Only a real change is worth anything afterwards -- a refused value ('config
 *  lines 5', which the handler turns down) and a value that was already there
 *  are worth neither a frame to an open dialog nor a write to the pfile.
 *
 *  'announce' is false for the one option the dialog does not show: the language
 *  row belongs to the client, and a delta about a key the schema never mentioned
 *  is noise on the wire. The write still happens -- a setting is a setting. */
static void config_value_typed(PCharacter *ch, const DLString &key,
                               void (*handler)(PCharacter *, const DLString &),
                               const DLString &arg, bool announce)
{
    Json::Value before, after;
    config_value_read(ch, key, before);

    handler(ch, arg);

    if (!config_value_read(ch, key, after) || after == before)
        return;

    if (announce)
        web_config_changed(ch, key, after);

    config_persist(ch, key);
}

list<PCMemoryInterface *> who_find_offline(PCharacter *looker);

/*-------------------------------------------------------------------------
 * ConfigElement
 *------------------------------------------------------------------------*/
const DLString & ConfigElement::getName( ) const
{
    return name;
}

const DLString & ConfigElement::getRussianName( ) const
{
    return rname;
}

const DLString & ConfigElement::getUaName( ) const
{
    return uaname;
}

bool ConfigElement::available(PCharacter *ch) const
{
    if (level > ch->get_trust())
        return false;

    return true;
}

bool ConfigElement::handleArgument( PCharacter *ch, const DLString &arg ) const
{
    if (arg.empty( )) {
        bool yes = isSetBit(ch);
        printLine( ch );
        // Each language names the option and the yes/no word its own way. Russian
        // reads the first pair with un-numbered codes (which auto-advance from the
        // first vararg); English and Ukrainian must NUMBER theirs, or they consume
        // that same Russian pair -- that was "Use the command mode спамбой да to
        // change it". The Russian format stays un-numbered on purpose: it is the
        // catalog key, so renumbering it would orphan the English and Ukrainian
        // values until every catalog shard was rewritten in lockstep.
        ch->pecho(_("\nИспользуй команду {hc{yрежим %s %s{x для изменения."),
                      rname.c_str(), yes ? "нет" : "да",
                      name.c_str(), yes ? "no" : "yes",
                      uaname.empty( ) ? rname.c_str( ) : uaname.c_str( ), yes ? "ні" : "так");
        return true;
    }
    
    Flags &field = getField( ch );

    if (arg_is_yes(arg) || arg_is_switch_on(arg))
        field.setBit( bit.getValue( ) );
    else if (arg_is_no(arg) || arg_is_switch_off(arg))
        field.removeBit( bit.getValue( ) );
    else if (arg_is(arg, "toggle"))
        field.toggleBit( bit.getValue( ) );
    else 
        return false;
    
    if (!printText( ch ))
        printLine( ch );

    return true;
}

bool ConfigElement::isSetBit( PCharacter *ch ) const
{
    return getField( ch ).isSet( bit );
}

bool ConfigElement::printText( PCharacter *ch ) const
{
    lang_t lang = Player::displayLang( ch );
    const DLString &msg = (isSetBit( ch ) ? msgOn.getForLang( lang ) : msgOff.getForLang( lang ) );

    if (!msg.empty( )) {
        ch->pecho( msg );
        return true;
    }

    return false;
}

static void print_line(PCharacter *ch, const DLString &name, const DLString &rname, const DLString &uaname, bool yes, const DLString &msgYes, const DLString &msgNo)
{
    // yes/no word + option name + toggle message all per viewer; RU key "ДА"/"НЕТ"
    // resolves to YES/NO (EN) and ТАК/НІ (UA). UA name falls back to RU if empty.
    DLString status = (yes ? _("ДА") : _("НЕТ")).getMessage(ch);
    lang_t lang = Player::displayLang( ch );

    if (lang == LANG_EN)
        ch->pecho( "  {%s%-12s {%s%5s {x%s",
                        CLR_NAME(ch),
                        name.c_str( ),
                        yes ? CLR_YES(ch) : CLR_NO(ch),
                        status.c_str(),
                        yes ? msgYes.c_str() : msgNo.c_str() );
    else {
        const DLString &nm = (lang == LANG_UA && !uaname.empty( )) ? uaname : rname;
        ch->pecho( "  {%s%-14s {%s%5s {x%s",
                        CLR_NAME(ch),
                        nm.c_str(),
                        yes ? CLR_YES(ch) : CLR_NO(ch),
                        status.c_str(),
                        yes ? msgYes.c_str() : msgNo.c_str() );
    }
}

void ConfigElement::printLine( PCharacter *ch ) const
{
    bool yes = isSetBit( ch );
    lang_t lang = Player::displayLang( ch );
    print_line(ch, name, rname, uaname, yes, msgOn.getForLang( lang ), msgOff.getForLang( lang ));
}

Flags & ConfigElement::getField( PCharacter *ch ) const
{
    static Flags zero;
    const FlagTable *table = bit.getTable( );

    if (table == &config_flags)
        return ch->config;
    
    if (table == &comm_flags)
        return ch->comm;
    
    if (table == &plr_flags)
        return ch->act;

    if (table == &add_comm_flags)
        return ch->add_comm;
    
    return zero;
}

/*-------------------------------------------------------------------------
 * ConfigGroup
 *------------------------------------------------------------------------*/
void ConfigGroup::printHeader( PCharacter *ch ) const
{
    ch->pecho( "\r\n{%s%s{x",
                    CLR_HEADER(ch),
                    name.getForLang( Player::displayLang( ch ) ).c_str( ) );
}

/*-------------------------------------------------------------------------
 * ConfigCommand
 *------------------------------------------------------------------------*/
ConfigCommand * ConfigCommand::thisClass = NULL;

void ConfigCommand::initialization( )
{
    thisClass = this;
    Class::regMoc<ConfigElement>( );
    Class::regMoc<ConfigGroup>( );
    Class::regMoc<ConfigCommand>( );
    CommandPlugin::initialization( );
}

void ConfigCommand::destruction( )
{
    CommandPlugin::destruction( );
    Class::unregMoc<ConfigCommand>( );
    Class::unregMoc<ConfigGroup>( );
    Class::unregMoc<ConfigElement>( );
    thisClass = NULL;
}

COMMAND(ConfigCommand, "config")
{
    PCharacter *pch;
    DLString arguments, arg1, arg2;
    Groups::iterator g;
    ConfigGroup::iterator c;

    if (ch->is_npc( ))
        return;
    
    pch = ch->getPC( );

    arguments = constArguments;
    arg1 = arguments.getOneArgument( );
    arg2 = arguments.getOneArgument( );

    if (arg1.empty( )) {
        for (g = groups.begin( ); g != groups.end( ); g++) {
            g->printHeader( pch );
            
            for (c = g->begin( ); c != g->end( ); c++) 
                if ((*c)->available(pch))
                    (*c)->printLine( pch );
        }

        config_color_print(pch);
        config_scroll_print(pch);
        config_telegram_print(pch);
        config_discord_print(pch);
        config_lang_print(pch);
        config_latency_print(pch);

        ch->pecho(_("\r\nПодробнее смотри по команде {yрежим {Dнастройка{w."));
        return;
    }

    // The options the command handles by name rather than by bit. All five have
    // the same shape -- read what it is, let the handler have the argument, and
    // see whether anything moved -- so they share one line each rather than five
    // copies of it.
    if (arg_is(arg1, "lang")) {
        // No delta: the dialog has no language row of its own, that one belongs
        // to the client, and a frame about a key the schema never mentioned is
        // noise on the wire.
        config_value_typed(pch, "lang", config_lang, arg2, false);
        return;
    }

    if (arg_is(arg1, "color")) {
        config_value_typed(pch, "color", config_color, arg2, true);
        return;
    }

    if (arg_is(arg1, "lines")) {
        config_value_typed(pch, "lines", config_scroll, arg2, true);
        return;
    }

    if (arg_is(arg1, "telegram")) {
        config_value_typed(pch, "telegram", config_telegram, arg2, true);
        return;
    }

    if (arg_is(arg1, "discord")) {
        // Asking about discord can change it: with no live token the handler
        // mints one, and that token is what the dialog shows. The before/after
        // comparison covers that on its own.
        config_value_typed(pch, "discord", config_discord, arg2, true);
        return;
    }

    // Exact pass before the abbreviation pass, so a fully typed option name wins
    // over a longer option that the argument merely abbreviates. Otherwise the
    // first declared option swallows the shorter name for good: RU 'кратко'
    // (brief) is a prefix of 'краткофлаги' (shortflags), declared earlier, which
    // left 'brief' unreachable for RU players however they spelled it.
    for (int exactPass = 1; exactPass >= 0; exactPass--)
        for (g = groups.begin( ); g != groups.end( ); g++)
            for (c = g->begin( ); c != g->end( ); c++) {
                if (!(*c)->available(pch))
                    continue;

                // Synonym-aware match on EN/RU/UA names (+ old names via synonyms.json).
                bool hit;
                if (exactPass)
                    hit = arg_is_strict_soft(arg1, (*c)->getName())
                          || arg_is_strict_soft(arg1, (*c)->getRussianName())
                          || arg_is_strict_soft(arg1, (*c)->getUaName());
                else
                    hit = arg_is_soft(arg1, (*c)->getName())
                          || arg_is_soft(arg1, (*c)->getRussianName())
                          || arg_is_soft(arg1, (*c)->getUaName());

                if (!hit)
                    continue;

                // Read before the handler runs, so that 'config brief yes' on
                // an option that is already yes can be told apart from a real
                // change: it deserves neither a delta nor a pfile write.
                bool was = (*c)->isSetBit(pch);

                if (!(*c)->handleArgument( pch, arg2 ))
                    pch->pecho(_("Неправильный переключатель. См. {W? режим{x."));
                // Sync only on an actual change: an empty value arg is a view
                // (handleArgument prints and still returns true), not a set.
                else if (!arg2.empty()) {
                    bool now = (*c)->isSetBit(pch);

                    // The account write-through stays on every explicit set,
                    // even one that changes nothing here: typing the command is
                    // also how a player re-asserts the value onto an account
                    // that has drifted from it.
                    if (AccountManager::isAccountWideConfig((*c)->getName()))
                        AccountManager::writeConfigThrough(pch, (*c)->getName(),
                                                       Json::Value(now));

                    if (now != was) {
                        // Typed at the keyboard with the dialog open: the switch
                        // in the window follows the command instead of going
                        // stale.
                        web_config_changed(pch, (*c)->getName(), Json::Value(now ? 1 : 0));

                        // And it is written out, exactly as the dialog's change
                        // is: one setting must not be more durable for being
                        // clicked than for being typed.
                        config_persist(pch, (*c)->getName());
                        config_changed(pch, (*c)->getName(), now);
                    }
                }

                return;
            }

    pch->pecho(_("Опция не найдена. Используй {hc{yрежим{x для списка."));
}


/*-------------------------------------------------------------------------
 * 'config lang'  
 *------------------------------------------------------------------------*/
static void config_lang(PCharacter *ch, const DLString &constArguments)
{
    DLString args = constArguments;
    DLString arg = args.getOneArgument();
    DLString lang; 

    // TODO improve
    if (arg_is(arg, "en"))
        lang = "en";
    else if (arg_is(arg, "ua"))
        lang = "ua";
    else if (arg_is(arg, "ru"))
        lang = "ru";
    else {
        ch->pecho(_("Укажи язык: англ, укр или рус."));
        return;
    }

    ch->getAttributes().getAttr<XMLStringAttribute>("lang")->setValue(lang);
    AccountManager::writeConfigThrough(ch, "lang", Json::Value(lang));
    ch->pecho(_("Ок."));
}

static void config_lang_print(PCharacter *ch)
{
    lang_t lang = Player::lang(ch);
    // langname = the SELECTED language's name, rendered in the viewer's language.
    DLString langname = lang == EN ? l(ch, "англ") : lang == UA ? l(ch, "укр") : l(ch, "рус");

    ch->pecho( _("  {%s%-14s {%s%5s {xнабери {y{hcрежим язык{x для установки"),
                    CLR_NAME(ch),
                    l(ch, "язык"),
                    CLR_YES(ch),
                    langname.c_str());
}

/*-------------------------------------------------------------------------
 * How fast the game answers the web client. Only the client can measure it: it
 * times its own pings and reports the summary here every 20 seconds or so.
 * Kept in memory only, read-only in 'config', absent for telnet.
 *------------------------------------------------------------------------*/
struct ConfigLatency {
    int average;
    int worst;
    time_t reported;
};

static const int LATENCY_MAX_MS = 15000;
static const int LATENCY_FRESH_SECONDS = 180;
static std::map<long long, ConfigLatency> config_latencies;

RPCRUN(latency)
{
    PCharacter *pch = ch->getPC();
    if (!pch || args.size() < 2)
        return;

    // atoi, not toInteger: the frame is client input and must never throw.
    ConfigLatency report;
    report.average = URANGE(0, atoi(args[0].c_str()), LATENCY_MAX_MS);
    report.worst = URANGE(report.average, atoi(args[1].c_str()), LATENCY_MAX_MS);
    report.reported = dreamland->getCurrentTime();

    // Players who left would pile up otherwise.
    for (auto it = config_latencies.begin(); it != config_latencies.end(); )
        if (report.reported - it->second.reported > LATENCY_FRESH_SECONDS)
            it = config_latencies.erase(it);
        else
            ++it;

    config_latencies[pch->getID()] = report;
}

static void config_latency_print(PCharacter *ch)
{
    if (!is_websock(ch))
        return;

    auto it = config_latencies.find(ch->getID());
    if (it == config_latencies.end()
        || dreamland->getCurrentTime() - it->second.reported > LATENCY_FRESH_SECONDS)
        return;

    ch->pecho( _("  {%s%-14s {%s%5d {xмс в среднем отвечает игра, самый медленный ответ %d мс"),
                    CLR_NAME(ch),
                    l(ch, "связь"),
                    CLR_YES(ch),
                    it->second.average,
                    it->second.worst);
}

/*-------------------------------------------------------------------------
 * 'config color'  -- merged on/off/mild (replaces the old color + mildcolor
 * boolean options; a tri-state value handler like 'config lang'/'config scroll').
 *------------------------------------------------------------------------*/
static void config_color_print(PCharacter *ch)
{
    DLString state;
    if (!IS_SET(ch->act, PLR_COLOR))
        state = l(ch, "выкл");
    else if (IS_SET(ch->comm, COMM_MILDCOLOR))
        state = l(ch, "мягкий");
    else
        state = l(ch, "вкл");

    ch->pecho( _("  {%s%-14s {%s%6s {xнабери {y{hcрежим цвет{x вкл, выкл или мягкий"),
                    CLR_NAME(ch),
                    l(ch, "цвет"),
                    CLR_YES(ch),
                    state.c_str());
}

static void config_color(PCharacter *ch, const DLString &constArguments)
{
    DLString arg = constArguments;
    arg = arg.getOneArgument( );

    if (arg.empty( )) {
        config_color_print(ch);
        return;
    }

    if (arg_is_yes(arg) || arg_is_switch_on(arg)) {
        SET_BIT(ch->act, PLR_COLOR);
        REMOVE_BIT(ch->comm, COMM_MILDCOLOR);
        ch->pecho(_("Ты используешь стандартную (яркую) цветовую схему."));
    }
    else if (arg_is_no(arg) || arg_is_switch_off(arg)) {
        REMOVE_BIT(ch->act, PLR_COLOR);
        REMOVE_BIT(ch->comm, COMM_MILDCOLOR);
        ch->pecho(_("Цвета отключены."));
    }
    else if (arg_is(arg, "mild")) {
        SET_BIT(ch->act, PLR_COLOR);
        SET_BIT(ch->comm, COMM_MILDCOLOR);
        ch->pecho(_("Ты используешь 'мягкую' цветовую схему."));
    }
    else {
        ch->pecho(_("Укажи: вкл, выкл или мягкий."));
        return;
    }

    // A successful colour change on a linked char syncs to the account (tri-state).
    DLString colorState;
    if (!IS_SET(ch->act, PLR_COLOR))
        colorState = "off";
    else if (IS_SET(ch->comm, COMM_MILDCOLOR))
        colorState = "mild";
    else
        colorState = "on";
    AccountManager::writeConfigThrough(ch, "color", Json::Value(colorState));
}

/*-------------------------------------------------------------------------
 * 'config scroll'
 *------------------------------------------------------------------------*/
static void config_scroll_print(PCharacter *ch)
{
    DLString lines(ch->lines);
    bool yes = ch->lines > 0;
    DLString msgNo = l(ch, "Ты получаешь длинные сообщения без буферизации.");
    DLString msgYes = fmt(ch, _("Тебе непрерывно выводится %1$d лин%1$Iия|ии|ий текста."),
                       ch->lines.getValue( ) );

    print_line(ch, "lines", "строк", "рядки", yes, msgYes, msgNo);
}

static void config_scroll(PCharacter *ch, const DLString &constArguments)
{
    int lines;
    DLString arg;

    arg = constArguments;
    arg = arg.getOneArgument( );

    if (arg.empty( ))
    {
        config_scroll_print(ch);
        ch->pecho(_("Для изменения используй {yрежим строк{x число."));
        return;
    }

    // 'no'/'off' disables buffering (was: "Ты должен ввести количество линий.")
    if (arg_is_no(arg) || arg_is_switch_off(arg)) {
        ch->lines = 0;
        ch->pecho(_("Буферизация вывода отключена."));
        return;
    }

    if (!arg.isNumber( )) {
        ch->pecho(_("Ты должен ввести количество линий."));
        return;
    }

    try {
        lines = arg.toInt( );
    }
    catch (const ExceptionBadType& ) {
        ch->pecho(_("Неправильное число."));
        return;
    }

    if (lines == 0)
    {
        ch->pecho(_("Буферизация вывода отключена."));
        ch->lines = 0;
        return;
    }

    if (lines < 10 || lines > 200)
    {
        ch->pecho(_("Введи значение между 10 и 200."));
        return;
    }

    ch->lines = lines;
    ch->pecho( _("Вывод установлен на %1$d лин%1$Iию|ии|ий."), lines );
}

/**
 * Print Telegram handle.
 */
static void config_telegram_print(PCharacter *ch)
{
    const DLString &user = get_string_attribute(ch, "telegram");
    bool yes = !user.empty();
    DLString msgYes = fmt(ch, _("Пользователь Telegram {C%s{x."), user.c_str());
    DLString msgNo = l(ch, "Твой персонаж не связан с пользователями Telegram, набери {y{hcрежим телеграм{x.");
    print_line(ch, "telegram", "телеграм", "телеграм", yes, msgYes, msgNo);
}

/**
 * Link your character to a Telegram handle.
 */
static void config_telegram(PCharacter *ch, const DLString &constArguments)
{
    DLString arg = constArguments;
    XMLStringAttribute::Pointer user = ch->getAttributes().getAttr<XMLStringAttribute>("telegram");

    if (arg.empty()) {
        if (!user->empty())
            ch->pecho(_("Твой персонаж связан с пользователем Telegram {C%s{x."
                       "Используй {hc{yрежим телеграм очистить{x для очистки.\r\n"), 
                       user->getValue().c_str());
        else
            ch->pecho(_("Твой персонаж не связан с пользователями Telegram.\r\n"
                        "Используй {yрежим телеграм @имя{x для установки."));        
        return;
    }

    if (arg_is_clear(arg)) {
        if (user->empty()) 
            ch->pecho(_("Нечего очищать."));
        else {
            ch->pecho(_("Связь с пользователем {C%s{x очищена."), user->getValue().c_str());
            user->clear();
            PCharacterManager::save(ch);
        }
        return;
    }

    if (arg.at(0) != '@') {
        ch->pecho(_("Задай имя пользователя начиная с @."));
        return;
    }

    user->setValue(arg);
    PCharacterManager::save(ch);
    ch->pecho(_("Теперь {C%s{x привязан к твоему персонажу."), arg.c_str());
}

/**
 *  Print Discord username and status.
 */
static void config_discord_print(PCharacter *ch)
{
    Json::Value discord;
    get_json_attribute(ch, "discord", discord);
    bool yes = !discord["id"].asString().empty();

    // username/status are free-text relayed from Discord -- escape before the mudtag
    // renderer so a crafted display name can't inject colour/invis tags. id is numeric.
    DLString msgYes = fmt(ch, _("Пользователь Discord {C%s{w ({C%s{w), статус %s"),
                          AccountManager::echoSafe(discord["username"].asString()).c_str(),
                          discord["id"].asString().c_str(),
                          AccountManager::echoSafe(discord["status"].asString()).c_str());
    DLString msgNo = l(ch, "Твой персонаж не связан с пользователем Discord, набери {y{hcрежим дискорд{x");
    print_line(ch, "discord", "дискорд", "дискорд", yes, msgYes, msgNo);
}

// The Discord link token gates who may bind a Discord id to this character, and the
// account adopt path later TRUSTS that id (account.cpp account_adopt_discord). So the
// token must be unguessable and short-lived: a predictable or never-expiring one lets
// an attacker bind their own Discord id to a victim's char and, once accounts are
// public, chain it to /account/resetpw. CSPRNG alphabet + a 10-minute TTL, mirroring
// the account linking code (LinkingCode::TTL_SECONDS).
static const long DISCORD_TOKEN_TTL = 600;

static void discord_token_mint(Json::Value &discord)
{
    discord["token"] = create_secure_nonce(8);
    discord["token_ts"] = Json::Int64(time(0));
}

// A token is usable only while non-empty AND minted within the TTL. A token with no
// token_ts is a legacy rand()-based one -- treated as expired so it can never link.
static bool discord_token_live(const Json::Value &discord)
{
    if (discord["token"].asString().empty())
        return false;
    if (!discord.isMember("token_ts"))
        return false;
    return (long)time(0) - (long)discord["token_ts"].asLargestInt() < DISCORD_TOKEN_TTL;
}

/**
 * Print Discord linking instructions, regenerate token, clear user.
 */
static void config_discord(PCharacter *ch, const DLString &constArguments)
{
    DLString arg = constArguments;
    ostringstream buf;
    Json::Value discord;
    get_json_attribute(ch, "discord", discord);

    if (arg_is_clear(arg)) {
        // Clear out all user data and regenerate token.
        bool linked = !discord["id"].asString().empty();
        discord.clear();
        discord_token_mint(discord);
        set_json_attribute(ch, "discord", discord);
        PCharacterManager::save(ch);

        if (linked)
            ch->pecho(_("Связь с пользователем Discord очищена. "));

        ch->pecho(_("Новое секретное слово: {W%s{x."),
                   discord["token"].asString().c_str());
        return;
    }

    // Mint a fresh secret token if there is none, or the current one has expired /
    // is a legacy weak token -- so the player always sees a live, secure code.
    if (!discord_token_live(discord)) {
        discord_token_mint(discord);
        set_json_attribute(ch, "discord", discord);
        PCharacterManager::save(ch);
    }

    if (discord["id"].asString().empty()) {
        buf << l(ch, "Для связи этого персонажа с пользователем Discord: ") << endl
            << l(ch, "  {W*{x зайди на сервер {hlhttps://discord.gg/fVtaeePyey{x") << endl
            << l(ch, "  {W*{x зайди на канал {W#дрим-чат{x или открой приват с ботом {WВалькирия{x") << endl
            << fmt(ch, _("  {W*{x набери {W/link %s{x"), discord["token"].asString().c_str()) << endl
            << l(ch, "Для смены секретного слова набери {hc{yрежим дискорд очистить{x.") << endl;
    } else {
        buf << fmt(ch, _("Твой персонаж связан с пользователем {C%s{w ({C%s{w), статус %s"),
                   AccountManager::echoSafe(discord["username"].asString()).c_str(),
                   discord["id"].asString().c_str(),
                   AccountManager::echoSafe(discord["status"].asString()).c_str()) << endl;
        buf << fmt(ch, _("Для повторной линковки набери {W/link %s{x в привате с ботом {WВалькирия{x"),
                   discord["token"].asString().c_str()) << endl
            << l(ch, "Для очистки и смены секретного слова набери {hc{yрежим дискорд очистить{x.") << endl;
    }

    ch->send_to(buf);
}


/**
 * Discord: /link <token>
 * Auth: bottype=discord, token=<discord secret>
 * Args: link, id, username, status
 */
SERVLET_HANDLE(cmd_link, "/link")
{
    Json::Value params;
    if (!servlet_parse_params(request, response, params))
        return;

    if (!servlet_auth_bot(params, response)) 
        return;

    DLString linkToken, discordId, discordUsername, discordStatus;
    if (!servlet_get_arg(params, response, "link", linkToken)
        || !servlet_get_arg(params, response, "id", discordId)
        || !servlet_get_arg(params, response, "username", discordUsername)
        || !servlet_get_arg(params, response, "status", discordStatus))
        return;

    list<PCMemoryInterface *> players = find_players_by_json_attribute("discord", "token", linkToken);
    if (players.empty()) {
        servlet_response_404(response, "Player with this token not found");
        return;
    }

    PCMemoryInterface *player = players.front();
    Json::Value discord;
    get_json_attribute(player, "discord", discord);

    // Reject an expired or legacy (no timestamp) token even though it still sits in the
    // pfile: it gates a Discord id the account adopt path trusts, so a stale token must
    // never link. The player re-mints a fresh secure token via `режим дискорд`.
    if (!discord_token_live(discord)) {
        servlet_response_404(response, "Link token expired or invalid");
        return;
    }

    DLString currentId = discord["id"].asString();
    if (currentId == discordId) {
        servlet_response_200(response, "Already linked");
        return;
    }

    if (!currentId.empty()) {
        notice("Change Discord id from %s(%s) to %s(%s) for player %s.",
                currentId.c_str(), discord["username"].asString().c_str(),
                discordId.c_str(), discordUsername.c_str(), player->getName().c_str());
    } else {
        notice("Set Discord id to %s(%s) for player %s.",
                discordId.c_str(), discordUsername.c_str(), player->getName().c_str());
    }

    // Clean up alt players linked to the same id.
    for (const auto &alt: find_players_by_json_attribute("discord", "id", discordId)) {
        alt->getAttributes().eraseAttribute("discord");
        notice("Clear Discord info from %s for id %s.", alt->getName().c_str(), discordId.c_str());
    }

    discord["id"] = discordId;
    discord["username"] = discordUsername;
    discord["status"] = discordStatus;
    discord["token"] = DLString::emptyString;
    set_json_attribute(player, "discord", discord);
    PCharacterManager::saveMemory(player);

    // Fold into the account: if this character is on one, the verified id becomes an
    // account identity and mirrors onto every member character (setMessengerIdentity) --
    // so a bot /link folds the same as `account link`, and the who-list sees every
    // account character. A character with no account yet stays a per-char bridge link;
    // it folds when the player runs `account link`. The fresh status set above is kept
    // (applyMessengersToChar preserves an existing status on the mirror).
    DLString acct = AccountManager::accountOf(player->getName());
    if (!acct.empty())
        AccountManager::setMessengerIdentity(acct, "discord", discordId, discordUsername);

    servlet_response_200(response, "Link successful");
}


/**
 * Update player Discord status on bot logon.
 * Auth: bottype=discord, token=<discord secret>
 * Args: array of {id, username, status}
 */
SERVLET_HANDLE(cmd_update_all, "/update/all")
{
    Json::Value params;
    if (!servlet_parse_params(request, response, params))
        return;

    if (!servlet_auth_bot(params, response)) 
        return;

    DLString botType = params["bottype"].asString();
    botType.toLower();

    // Transform request payload into a map by id for quicker access.
    map<DLString, Json::Value> statuses;
    for (const auto &status: params["args"]) {
        DLString id = status["id"].asString();
        if (!id.empty()) 
            statuses[id] = status;
    }

    // Update all players linked to Discord. If their status is not mentioned
    // in the payload, assume they're offline.
    for (const auto &pcm: PCharacterManager::getPCM()) {
        Json::Value discord;

        if (get_json_attribute(pcm.second, botType, discord)) {
            DLString myDiscordId = discord["id"].asString();
            const auto &d = statuses.find(myDiscordId);
            if (d != statuses.end()) {
                discord["username"] = d->second["username"];
                discord["status"] = d->second["status"];
            } else {
                discord["status"] = "offline";
            }

            set_json_attribute(pcm.second, botType, discord);
            PCharacterManager::saveMemory(pcm.second);
            LogStream::sendNotice() << "Discord: update " << pcm.first << " status to " << discord["status"] << endl;
        }
    }

    servlet_response_200(response, "Success");

    Descriptor::setOfflineCount(who_find_offline(0).size());
}

/**
 * Update player status when their presence in Discord changes.
 * Auth: bottype=discord, token=<discord secret>
 * Args: id, username, status
 */
SERVLET_HANDLE(cmd_update_one, "/update/one")
{
   Json::Value params;
    if (!servlet_parse_params(request, response, params))
        return;

    if (!servlet_auth_bot(params, response)) 
        return;

    PCMemoryInterface *player = servlet_find_player(params, response);
    if (!player)
        return;

    DLString discordUsername, discordStatus;
    if (!servlet_get_arg(params, response, "username", discordUsername)
        || !servlet_get_arg(params, response, "status", discordStatus))
        return;

    Json::Value discord;
    DLString botType = DLString(params["bottype"].asString()).toLower();

    // Only write status back onto an existing object attribute. A player reachable by discord
    // id always has one, so this never no-ops the real Discord flow; but a bare-string attr
    // (e.g. a raw telegram id) returns false, and writing through it would clobber the raw id
    // with a status blob and orphan the player from every id lookup. Mirrors cmd_update_all.
    if (!get_json_attribute(player, botType, discord)) {
        servlet_response_200(response, "No status object for this player");
        return;
    }

    // One id sits on every character of an account: update them all, or the rest
    // keep a stale status in 'who' until the bot's next /update/all.
    DLString myId = params["args"]["id"].asString();
    for (PCMemoryInterface *pcm: find_players_by_json_attribute(botType, "id", myId)) {
        Json::Value mine;
        if (!get_json_attribute(pcm, botType, mine))
            continue;

        if (mine["username"].asString() == discordUsername && mine["status"].asString() == discordStatus)
            continue;

        mine["username"] = discordUsername;
        mine["status"] = discordStatus;
        set_json_attribute(pcm, botType, mine);
        PCharacterManager::saveMemory(pcm);
        LogStream::sendNotice() << "Discord: update " << pcm->getName() << " status to " << mine["status"] << endl;
    }

    servlet_response_200(response, "Success");

    Descriptor::setOfflineCount(who_find_offline(0).size());
}


/*-------------------------------------------------------------------------
 * Account-wide config apply-on-login
 *------------------------------------------------------------------------*/
// On every transition into the game (fresh login or reconnect), push the account's
// account-wide config onto the entering character. Unlinked chars are a no-op inside
// applyConfigToChar (accountOf == ""). Per-char config stays on the pfile untouched.
void AccountConfigLoginListener::run( int, int newState, Descriptor *d )
{
    if (newState != CON_PLAYING)
        return;
    if (d == 0 || d->character == 0 || d->character->is_npc())
        return;

    AccountManager::applyConfigToChar(d->character->getPC());
}

/*-------------------------------------------------------------------------
 * The same options, reached without a command line
 *
 * The web dialog names an option the way the world file names it -- the
 * canonical EN key -- and hands over a value. Nothing here parses an argument
 * line, so a renamed command, another display language or a localised on/off
 * word cannot reach these two functions at all. What the player sees in the
 * terminal is unchanged: every path below ends in the same handler the keyboard
 * uses, and that handler prints its usual line.
 *------------------------------------------------------------------------*/

/** The colour scheme as one word, the way 'config color' takes it. */
static DLString config_color_state(PCharacter *ch)
{
    if (!IS_SET(ch->act, PLR_COLOR))
        return "off";
    if (IS_SET(ch->comm, COMM_MILDCOLOR))
        return "mild";
    return "on";
}

/** The four options the command handles by name rather than by bit. Their value
 *  is read from where each one actually keeps it -- the character field, the
 *  string attribute, the json attribute -- so what comes back is what the server
 *  has, not what somebody asked for. Returns false for anything else. */
static bool config_value_read(PCharacter *ch, const DLString &key, Json::Value &value)
{
    if (key == "color") {
        value = config_color_state(ch);
        return true;
    }

    if (key == "lines") {
        value = ch->lines.getValue( );
        return true;
    }

    if (key == "telegram") {
        value = get_string_attribute(ch, "telegram");
        return true;
    }

    // Not an option of the dialog -- the client owns that row -- but it is a
    // setting like the others, and the command path compares it before and
    // after for the same reasons: no delta and no pfile write for a language
    // that was refused, or that was already the one asked for.
    if (key == "lang") {
        value = get_string_attribute(ch, "lang");
        return true;
    }

    if (key == "discord") {
        // Only the parts the dialog draws. The linking token is the player's own
        // secret and travels on their own descriptor; id and status are not the
        // dialog's business.
        Json::Value discord;
        get_json_attribute(ch, "discord", discord);

        value = Json::Value(Json::objectValue);
        value["username"] = discord["username"].asString();
        value["token"] = discord["token"].asString();
        return true;
    }

    return false;
}

/** The same four, changed. The value arrives already checked against the world
 *  file, so this only routes it to the handler the keyboard would have reached. */
static bool config_value_write(PCharacter *ch, const DLString &key, const DLString &value)
{
    if (key == "color") {
        config_color(ch, value);
        return true;
    }

    if (key == "lines") {
        config_scroll(ch, value);
        return true;
    }

    if (key == "telegram") {
        // An empty box in the dialog means the player wants the handle gone.
        // Typed at the keyboard an empty argument means 'tell me what it is
        // now', which is no use to a dialog that can already see it.
        config_telegram(ch, value.empty() ? DLString("clear") : value);
        return true;
    }

    if (key == "discord") {
        config_discord(ch, value);
        return true;
    }

    return false;
}

/** A setting that has just changed is written out at once.
 *
 *  Left in memory until the character leaves properly, it was lost whenever the
 *  server went down in between -- and to a player who changed a setting and
 *  watched it change, that reads as the game forgetting on purpose. Both hands
 *  go through here, the dialog and the keyboard, so the two cannot differ in how
 *  durable the same setting is.
 *
 *  Telegram and discord save inside their own handlers, where the write is part
 *  of what they do; saving again here would be a second pfile write for one
 *  change. */
static void config_persist(PCharacter *ch, const DLString &key)
{
    if (key == "telegram" || key == "discord")
        return;

    PCharacterManager::save(ch);
}

/** A switch that really moved, by either hand, goes to the global trigger
 *  onConfigChange(ch, option name, on): Fenia acts on an opt-out the moment it
 *  is made (the chronicle forgets the account), not at the next nightly read.
 *  The option name is the EN one, the same key the account stores. */
static void config_changed(PCharacter *ch, const DLString &key, bool on)
{
    if (!gprog_registered("onConfigChange"))
        return;

    gprog("onConfigChange", "Csi", static_cast<Character *>(ch), key.c_str(), (int)on);
}

void ConfigCommand::webValues( PCharacter *ch, Json::Value &values )
{
    for (Groups::iterator g = groups.begin( ); g != groups.end( ); g++)
        for (ConfigGroup::iterator c = g->begin( ); c != g->end( ); c++)
            if ((*c)->available(ch))
                values[(*c)->getName().c_str()] = (*c)->isSetBit(ch) ? 1 : 0;

    static const char *VALUE_KEYS[] = { "color", "lines", "telegram", "discord" };
    for (auto &key: VALUE_KEYS) {
        Json::Value value;
        if (config_value_read(ch, key, value))
            values[key] = value;
    }
}

bool ConfigCommand::webApply( PCharacter *ch, const DLString &key, const DLString &value, Json::Value &stored )
{
    for (Groups::iterator g = groups.begin( ); g != groups.end( ); g++)
        for (ConfigGroup::iterator c = g->begin( ); c != g->end( ); c++) {
            if ((*c)->getName() != key)
                continue;

            if (!(*c)->available(ch))
                return false;

            // Exactly on or off, and nothing else: a word that got past the
            // world file must not quietly count as 'off' here.
            //
            // The synonym tables (grammar/synonyms.json) hold the words a
            // player types -- yes/да/так, on/вкл/увімк and their opposites --
            // and nothing else: neither 1/0 nor true/false is in them. Those
            // two pairs are what travels over the socket, so they are spelled
            // out here rather than left to whoever calls this to know that the
            // only safe spelling is the one the script happens to normalise to.
            bool wanted = arg_is_yes(value) || arg_is_switch_on(value)
                          || value == "1" || value.toLower() == "true";
            bool refused = arg_is_no(value) || arg_is_switch_off(value)
                          || value == "0" || value.toLower() == "false";

            if (!wanted && !refused)
                return false;

            // 'toggle' is the one argument no language spells its own way, and
            // the bit is read again afterwards rather than assumed: an option
            // that refuses to change must not answer as though it had.
            bool was = (*c)->isSetBit(ch);
            if (was != wanted)
                (*c)->handleArgument(ch, "toggle");

            bool now = (*c)->isSetBit(ch);
            stored = now ? 1 : 0;

            // The same write-through the command body runs, on the same keys.
            if (AccountManager::isAccountWideConfig(key))
                AccountManager::writeConfigThrough(ch, key, Json::Value(now));

            // Clicking a switch that is already where it was asked to be is not
            // a change, and a pfile write for it is a write for nothing.
            if (now != was) {
                config_persist(ch, key);
                config_changed(ch, key, now);
            }

            return true;
        }

    Json::Value before;
    config_value_read(ch, key, before);

    if (config_value_write(ch, key, value)) {
        // The same question the typed path asks: did anything actually move?
        // config_value_write answers yes for finding the key at all, and the
        // handler may have turned the value down -- or taken the one it had.
        if (config_value_read(ch, key, stored) && stored != before)
            config_persist(ch, key);

        return true;
    }

    return false;
}
