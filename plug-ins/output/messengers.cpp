#include "jsoncpp/json/json.h"
#include "logstream.h"
#include "grammar_entities_impl.h"
#include "string_utils.h"

#include "messengers.h"
#include "iconvmap.h"
#include "dlfileop.h"
#include "dlfilestream.h"
#include "dldirectory.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "dreamland.h"
#include "act.h"
#include "mudtags.h"
#include "merc.h"

#include "def.h"
#include "l10n.h"

static IconvMap koi2utf("koi8-u", "utf-8");

DLString messenger_text(const DLString &source)
{
    ostringstream outBuf;

    mudtags_convert(source.c_str(), outBuf, TAGS_CONVERT_VIS);
    DLString dest = outBuf.str();
    dest.colourstrip();
    return dest;
}

/**
 * Write one JSON file into a spool dir under var/misc, for the drainer that
 * watches it. True if the file was written.
 */
static bool spool_json(const DLString &dirName, const Json::Value &body, const char *what)
{
    try {
        Json::FastWriter writer;
        DLDirectory dir( dreamland->getMiscDir( ), dirName );
        DLFileStream( dir.tempEntry( ) ).fromString(
            writer.write(body)
        );
        return true;

    } catch (const Exception &e) {
        LogStream::sendError() << what << ": " << e.what() << endl;
        return false;
    }
}

/** Strip mud-tags from the string. Escape characters that are part of Markdown syntax. */
static DLString telegram_string(const DLString &source)
{
    DLString dest = messenger_text(source);

    dest.replaces("_", "\\_");
    dest.replaces("*", "\\*");
    dest.replaces("`", "\\`");
    dest.replaces("[", "\\[");

    return dest;
}

/** Save one file with Telegram JSON markup to disk. Assume all strings are already escaped and converted to UTF-8. */
static void send_to_telegram(const DLString &content)
{
    Json::Value body;
    body["chat_id"] = "@dreamland_rocks";
    body["parse_mode"] = "Markdown";
    body["text"] = content;
    spool_json("telegram", body, "Send to telegram");
}

/** A Telegram or Discord user id: digits only, so a spool file cannot address anything else. */
static bool messenger_id_valid(const DLString &id)
{
    return !id.empty() && id.size() <= 32 && id.find_first_not_of("0123456789") == DLString::npos;
}

bool send_telegram_dm(const DLString &chatId, const DLString &utfText)
{
    if (!messenger_id_valid(chatId)) {
        LogStream::sendError() << "Telegram DM: refused a non-numeric chat id" << endl;
        return false;
    }

    // Same spool and drainer as the channel posts: the bot that posts there is
    // the one players link their accounts with. No parse_mode: plain text.
    Json::Value body;
    body["chat_id"] = chatId;
    body["text"] = utfText;
    return spool_json("telegram", body, "Telegram DM");
}

bool send_discord_dm(const DLString &userId, const DLString &utfText)
{
    if (!messenger_id_valid(userId)) {
        LogStream::sendError() << "Discord DM: refused a non-numeric user id" << endl;
        return false;
    }

    Json::Value body;
    body["user_id"] = userId;
    body["content"] = utfText;
    return spool_json("discord-dm", body, "Discord DM");
}

/** Paste news or note to Telegram. */
void send_telegram_note(const DLString &thread, const DLString &author, const DLString &title, const DLString &text)
{
    const int max_content_size = 4096; // Message limit imposed by Telegram API.
    const int text_chunk_size = 2000; // How to split the text block (in koi8-u) if message exceeds the max.

    ostringstream header_koi;
    header_koi  
        << "*" << telegram_string(thread).upperFirstCharacter() << "* " << endl
        << "*Автор*: " << telegram_string(author) << endl
        << "*Тема*: " << telegram_string(title);

    DLString header_utf = koi2utf(header_koi.str());
    DLString text_koi = telegram_string(text);
    DLString text_utf = koi2utf(text_koi);
    DLString content_utf = header_utf + "\n\n" + text_utf;

    // Message will go through as a whole, just send it.    
    if (content_utf.size() <= max_content_size) {
        send_to_telegram(content_utf);
        return;
    }

    // Split the text into 2k chunks, add "[part 1]" remark to the header.
    // Standard string operations don't work well with utf strings, so will split koi8 original instead.

    size_t current_size = 0;
    int part_num = 1;
    size_t last_pos = text_koi.size() - 1;
    
    while (current_size < last_pos) {
        size_t part_begins = current_size;
        size_t part_could_end = part_begins + text_chunk_size;
        // Unless it's the last part, don't cut mid-word, but look for the nearest space.
        size_t part_ends = part_could_end >= last_pos ? part_could_end : text_koi.find_last_of(' ', part_could_end);
        DLString part_koi = text_koi.substr(part_begins, part_ends - part_begins);
        
        DLString header_ext_koi = " [часть ";
        header_ext_koi << part_num << "]\n\n";
        
        DLString chunk_koi = header_koi.str() + header_ext_koi + part_koi;
        DLString chunk_utf = koi2utf(chunk_koi);
        send_to_telegram(chunk_utf);

        part_num++;
        current_size = part_ends;
    }
}

void send_telegram_level(PCharacter *ch)
{   
    if (ch->getLevel() == LEVEL_MORTAL)
        send_to_telegram(koi2utf( fmt(0, _("%1$^C1 достиг%1$Gло||ла уровня героя!"), ch) ));
}

void send_telegram_gquest(const DLString &gqName, const DLString &msg)
{
    DLString gqName_koi = telegram_string(gqName);
    DLString msg_koi = telegram_string(msg);
    
    send_to_telegram("*" + koi2utf(gqName_koi) + ":* " + koi2utf(msg_koi));
}

/** Send arbitrary string as Telegram message. Convert to UTF8 and escape. */
void send_telegram(const DLString &content)
{
    DLString escaped = telegram_string(content);
    send_to_telegram(koi2utf(escaped));
}

/**
 * Discord-style icon shortcodes that Fenia may put into a raw Telegram line
 * (death and penalty notices), turned into real emoji. Fenia strings are
 * KOI8 and cannot carry an emoji, and Telegram Markdown would read the
 * underscores as italics.
 */
static DLString telegram_icons(DLString utf)
{
    static const char *icons[][2] = {
        { ":drop_of_blood:",    "\xF0\x9F\xA9\xB8" },
        { ":skull_crossbones:", "\xE2\x98\xA0\xEF\xB8\x8F" },
        { ":dragon:",           "\xF0\x9F\x90\x89" },
        { ":japanese_ogre:",    "\xF0\x9F\x91\xB9" },
        { ":no_entry:",         "\xE2\x9B\x94" },
        { ":no_entry_sign:",    "\xF0\x9F\x9A\xAB" },
        { ":mute:",             "\xF0\x9F\x94\x87" },
        { ":ice_cube:",         "\xF0\x9F\xA7\x8A" },
    };

    for (auto &icon: icons)
        utf.replaces(icon[0], icon[1]);

    return utf;
}

/** Send arbitrary string as Telegram message. Convert to UTF8, no escaping for special characters. */
void send_telegram_no_escape(const DLString &content)
{
    send_to_telegram(telegram_icons(koi2utf(content)));
}

// A line break in a header makes the drainer (bin/iemail) die on this file at
// every run, and every mail queued behind it stops.
static DLString one_line(const DLString &source)
{
    DLString dest = source;
    for (auto &c: dest)
        if (c == '\r' || c == '\n')
            c = ' ';
    return dest;
}

/**
 * Queue one email for the iemail spool drainer (runtime/bin/iemail, cron-driven).
 * `to` is a plain address (ASCII, unconverted); subject and body are engine KOI8
 * strings, converted to UTF-8 for the queue file. Line breaks in `to` and the
 * subject become spaces.
 */
bool send_email(const DLString &to, const DLString &subject, const DLString &body)
{
    Json::Value msg;
    msg["to"] = one_line(to);
    msg["subject"] = koi2utf(one_line(subject));
    msg["body"] = koi2utf(body);
    return spool_json("email", msg, "Send email");
}

// The gods' inbox. Same Gmail account the drainer (bin/iemail) sends from.
static const char *ADMIN_EMAIL = "dreamland.mud@gmail.com";
static const int ADMIN_EMAIL_PER_HOUR = 30;

bool send_admin_email(const DLString &subject, const DLString &body)
{
    static time_t windowStart = 0;
    static int sentInWindow = 0;

    DLString oneLine = one_line(subject);

    time_t now = dreamland->getCurrentTime();
    if (now - windowStart >= 3600) {
        windowStart = now;
        sentInWindow = 0;
    }

    if (sentInWindow >= ADMIN_EMAIL_PER_HOUR) {
        LogStream::sendWarning() << "Admin email dropped (hourly cap): " << oneLine << endl;
        return false;
    }

    sentInWindow++;
    return send_email(ADMIN_EMAIL, "[DreamLand] " + oneLine, body);
}

void send_admin_alert(const DLString &subject, const DLString &body)
{
    send_discord_wiznet(subject);
    send_admin_email(subject, body);
}

/** Prepare string to use inside Discord JSON field. Strip tags and colors and trim to size. */
static DLString discord_string(const DLString &source)
{
    DLString dest = messenger_text(source);

    // Discord 'description' field has a limit of 2000 characters (in UTF encoding).
    if (dest.size() > 1000) {
        dest = String::truncate(dest, 995);
        dest << "\n...";
    }

    return koi2utf(dest);
}

/** Save one file with Discord JSON markup to disk. Assume all strings are already trimmed and converted to UTF-8. */
static void send_to_discord(Json::Value &body, const DLString &dirName)
{
    // The relays (runtime/bin/idiscord*) post the file to the webhook as it
    // is. Player text rides in it (channels, login echoes, notes), so no
    // @everyone, @here, role or user mention in it may ping anyone.
    body["allowed_mentions"]["parse"] = Json::Value(Json::arrayValue);
    spool_json(dirName, body, "Send to discord");
}

/** Send one message to the main discussion channel. */
static void send_to_discord_chat(Json::Value &body)
{
    send_to_discord(body, "discord");
}

/** Send one message to the stream channel. */
void send_to_discord_stream(const DLString &content)
{
    Json::Value body;
    body["content"] = discord_string(content);
    send_to_discord(body, "discord-stream");
}

/** Send one message to the SCREAM Discord private channel. */
static void send_to_discord_scream(Json::Value &body)
{
    send_to_discord(body, "discord-scream");
}

void send_discord_wiznet(const DLString &content)
{
    Json::Value body;
    body["content"] = discord_string(content);
    send_to_discord_scream(body);
}

/**
 * Send out-of-character channel messages with real usernames.
 */
void send_discord_ooc(Character *ch, const DLString &format, const DLString &msg)
{
    // Discord is English-only: render names in EN too.
    ForcedViewerLang scope(LANG_EN);
    DLString description = fmt(0, format.c_str(), ch, msg.c_str(), 0);
    send_to_discord_stream(":speech_left: `" + description + "`");
}

/** 
 * Send in-char channel message, with speaker name seen from p.o.v. of someone
 * w/o any detects. 
 */
void send_discord_ic(Character *ch, const DLString &format, const DLString &msg)
{
    // Create a pseudo-player, with just enough parameters in order not to crash.
    PCharacter vict;
    vict.in_room = get_room_instance(2);
    // Discord is English-only: force EN for the names this viewer sees. The
    // pseudo-viewer still decides visibility (no detects -> 'someone').
    ForcedViewerLang scope(LANG_EN);
    DLString description = fmt(&vict, format.c_str(), ch, msg.c_str(), 0);
    send_to_discord_stream(":speech_left: `" + description + "`");
}

void send_discord_note_notify(const DLString &thread, const DLString &from, const DLString &subj)
{
    send_to_discord_stream(":envelope: " + thread.upperFirstCharacter() + " from " + from + " re: " + subj);
}

// Removed emoji from here to make other messages stand out more amidst in/out spam
void send_discord_orb(const DLString &msg)
{
    send_to_discord_stream(msg);
}

void send_discord_clan(const DLString &msg)
{
    send_to_discord_stream(":crossed_swords: " + msg);
}

void send_discord_gquest(const DLString &gqName, const DLString &msg)
{
    send_to_discord_stream(":gem: **" + gqName + "** " + msg);
}

// TODO use it for sub-prof
void send_discord_level(PCharacter *ch)
{   
    DLString msg;

    // Discord is English-only (Telegram stays Russian, see send_telegram_level).
    if (ch->getLevel() == LEVEL_MORTAL)
        msg = fmtLang(LANG_EN, _("%1$^C1 достиг%1$Gло||ла уровня героя!"), ch);
    else
        msg = fmtLang(LANG_EN, _("%1$^C1 достиг%1$Gло||ла следующей ступени мастерства."), ch);

    send_to_discord_stream(":zap: " + msg);
}

void send_discord_bonus(const DLString &msg)
{
    send_to_discord_stream(":calendar_spiral: " + msg);
}

void send_discord_death(const DLString &msg)
{
    send_to_discord_stream(":skull_crossbones: " + msg);
}

static const DLString COLOR_PINK = "14132165";
static const DLString COLOR_CYAN = "2088924";
static const DLString COLOR_GOLDEN = "16640598";
static const DLString COLOR_GREEN = "4485139";
static const DLString COLOR_CRIMSON = "14824462";
static const DLString COLOR_BLUE = "4514034";

/** Send Fenia exception notifications, similar to 'Fenia orb'. */
void send_discord_fenia(const DLString &header, const DLString &exception)
{
    Json::Value body;
    body["username"] = "Fener's Crystal Orb";
    body["embeds"][0]["title"] = discord_string(header);
    body["embeds"][0]["description"] = discord_string(exception);
    body["embeds"][0]["color"] = COLOR_CRIMSON;

    send_to_discord_scream(body);
}

/** Notify imms about character description changes. */
void send_discord_confirm(PCharacter *ch)
{
    ostringstream d;

    d << ch->getName( ) << ", " << ch->getRussianName().decline('1') << endl
        << "level " << ch->getLevel( ) << ", "
        << sex_table.name( ch->getSex( ) ) << " "
        << ch->getRace( )->getName( ) << " "
        << ch->getProfession( )->getName( )
        << ", clan " << ch->getClan( )->getShortName( )
        << endl
        << ch->getDescription(LANG_DEFAULT) << endl;

    Json::Value body;
    body["username"] = "Ruffina's All-Seeing Eye";
    body["embeds"][0]["title"] = "Description changed";
    body["embeds"][0]["description"] = discord_string(d.str());
    body["embeds"][0]["color"] = COLOR_GREEN;
    body["embeds"][0]["author"]["name"] = discord_string(ch->getName());

    send_to_discord_scream(body);
}


void send_discord_note(const DLString &thread, const DLString &author, const DLString &title, const DLString &description)
{
    Json::Value body;
    body["username"] = thread;
    body["embeds"][0]["title"] = discord_string(title);
    body["embeds"][0]["description"] = discord_string(description);
    body["embeds"][0]["color"] = COLOR_GREEN;
    body["embeds"][0]["author"]["name"] = discord_string(author);

    send_to_discord_chat(body);
}

void send_discord_news(const DLString &thread, const DLString &author, const DLString &title, const DLString &description)
{
    Json::Value body;
    body["username"] = thread;
    body["embeds"][0]["title"] = discord_string(title);
    body["embeds"][0]["description"] = discord_string(description);
    body["embeds"][0]["url"] = "https://dreamland.rocks/news.html";
    body["embeds"][0]["color"] = COLOR_BLUE;
    body["embeds"][0]["author"]["name"] = discord_string(author);

    send_to_discord_chat(body);
}

