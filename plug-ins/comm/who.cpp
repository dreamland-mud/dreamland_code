/* $Id: who.cpp,v 1.1.2.26.6.10 2009/08/16 20:28:04 rufina Exp $
 *
 * ruffina, 2003
 */

#include <map>
#include <sstream>

#include "json/json.h"
#include "class.h"
#include "grammar_entities_impl.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "accountmanager.h"
#include "object.h"
#include "pcrace.h"
#include "string_utils.h"
#include "player_utils.h"
#include "commandtemplate.h"
#include "plugininitializer.h"
#include "jsonservlet.h"
#include "commonattributes.h"
#include "servlet_utils.h"
#include "webmanip.h"
#include "webprompt.h"
#include "clanreference.h"
#include "fight.h"
#include "act.h"
#include "skillreference.h"
#include "msgformatter.h"
#include "loadsave.h"
#include "merc.h"
#include "descriptor.h"
#include "def.h"
#include "l10n.h"
#include "dreamland.h"
#include "dlfilestream.h"
#include "screenreader.h"

static const DLString WHO = "who";

GSN(manacles);
GSN(jail);
CLAN(none);

/** Check if profession in 'who/whois' is visible when both belong to the same clan. */
bool can_see_profession( PCharacter *ch, PCMemoryInterface *victim ) 
{
    if (ch->is_immortal( ))
        return true;
    
    if (ch == victim->getPlayer())
        return true;
    
    if (ch->getClan( ) == victim->getClan( ) && !ch->getClan( )->isDispersed( ))
        return true;

    return false;
}

/** Check if level in 'who/whois' is visible because of low charisma or same clan. */
bool can_see_level( PCharacter *ch, PCMemoryInterface *victim ) 
{
    if (victim->isOnline() && victim->getPlayer()->getCurrStat( STAT_CHA ) < 18)
        return true;

    return can_see_profession( ch, victim );
}

/** Get a list of online players excluding gods in wizinvis. */
list<PCharacter *> who_find_online(PCharacter *looker)
{
    list<PCharacter *> result;

    for (Descriptor *d = descriptor_list; d; d = d->next) {
        PCharacter *victim;
        
        if (d->connected != CON_PLAYING || !d->character)
            continue;

        victim = d->character->getPC( );

        if (!can_see_god(looker, victim)) 
            continue;

        XMLAttributes *attrs = &victim->getAttributes( );
        if (attrs->isAvailable("nowho"))
            continue;

        result.push_back(victim);
    }

    return result;
}

/** Get a list of offline players that are online/idle in Discord: one row per
 *  account, its main character (most hours over all lives). An alt in the world
 *  changes nothing here, or the row coming and going would give the alt away. */
list<PCMemoryInterface *> who_find_offline(PCharacter *looker)
{
    list<PCMemoryInterface *> result;
    map<DLString, pair<int, PCMemoryInterface *> > mains;

    for (const auto &kv: PCharacterManager::getPCM()) {
        PCMemoryInterface *pcm = kv.second;
        Json::Value discord;

        if (pcm->getAttributes().isAvailable("nowho"))
            continue;

        if (!get_json_attribute(pcm, "discord", discord) || discord["id"].asString().empty())
            continue;

        // A character without an account goes by the Discord user.
        DLString key = AccountManager::accountOf(pcm->getName());
        if (key.empty())
            key = "discord:" + discord["id"].asString();

        int hours = pc_total_hours(pcm);
        auto m = mains.find(key);
        if (m == mains.end())
            mains[key] = make_pair(hours, pcm);
        else if (hours > m->second.first)
            m->second = make_pair(hours, pcm);
    }

    for (const auto &m: mains) {
        PCMemoryInterface *pcm = m.second.second;
        PCharacter *pch = pcm->getPlayer();
        Json::Value discord;

        // Consider link dead, non-switched people as offline.
        if (pch && (pch->desc || pch->switchedTo))
            continue;

        get_json_attribute(pcm, "discord", discord);
        if (discord["status"].asString() != "offline")
            result.push_back(pcm);
    }

    // The map runs in account id order: list them by name.
    result.sort([](PCMemoryInterface *a, PCMemoryInterface *b) {
        return a->getName() < b->getName();
    });

    return result;
}

// Player files touched in the last week, online ones included.
static int who_count_week_uniques()
{
    time_t cutoff = time(0) - 7 * 24 * 60 * 60;
    int count = 0;

    for (const auto &i: PCharacterManager::getPCM())
        if (i.second->isOnline() || i.second->getLastAccessTime().getTime() >= cutoff)
            count++;

    // Characters deleted this week, which have left the list above
    // (written by pfDelete in loadsave).
    try {
        ostringstream buf;
        DLFileStream(dreamland->getMiscDir(), "who_deleted.json").toStream(buf);

        Json::Value deleted;
        Json::Reader reader;
        if (reader.parse(buf.str(), deleted) && deleted.isObject())
            for (const auto &key: deleted.getMemberNames()) {
                const Json::Value &when = deleted[key];
                if (when.isIntegral() && when.asInt64() >= cutoff)
                    count++;
            }
    } catch (const std::exception &) {
        // No deletions recorded yet.
    }

    return count;
}

// One immortal/coder rank cell for the 'who' left column: the rank word in the
// viewer's language and the victim's gender, centred in the 13-wide column and
// wrapped in its colour. RU is as authored; EN follows the Anatolia lineage level
// names (merc.h), UA mirrors that granularity. Male form covers neuter too, as the
// old GET_SEX calls did.
static DLString who_rank_cell( PCharacter *viewer, PCharacter *vict, const char *colour,
                               const char *en_m, const char *en_f,
                               const char *ru_m, const char *ru_f,
                               const char *ua_m, const char *ua_f )
{
    lang_t lang = Player::displayLang( viewer );
    bool female = vict->getSex( ) == SEX_FEMALE;
    const char *word;
    if (lang == LANG_EN)      word = female ? en_f : en_m;
    else if (lang == LANG_UA) word = female ? ua_f : ua_m;
    else                      word = female ? ru_f : ru_m;

    // Colour codes are zero-width; the KOI8 runtime is one byte per glyph, so the
    // byte length is the visible width to centre within the 13-char cell.
    int visible = (int) DLString( word ).size( );
    int left  = (13 - visible) / 2;   if (left  < 0) left  = 0;
    int right = 13 - visible - left;  if (right < 0) right = 0;

    std::basic_ostringstream<char> buf;
    buf << colour << std::string( left, ' ' ) << word << std::string( right, ' ' ) << "{x";
    return buf.str( );
}

/** Immortal and coder ranks for the 'who' left column, or an empty string. */
static DLString who_cmd_rank(PCharacter *ch, PCharacter *vict)
{
    bool coder = vict->getAttributes().isAvailable("coder");

    if (coder && ch->isCoder( ) && vict->getLevel( ) >= LEVEL_HERO)
        /* visible only to each other, like vampires >8) */
        return who_rank_cell( ch, vict, "{C", "Coder", "Coder", "КОДЕР", "КОДЕРША", "Кодер", "Кодерка" );

    switch (vict->getLevel( )) {
    case MAX_LEVEL - 0: return who_rank_cell( ch, vict, "{W", "Implementor", "Implementor", "ДЕМИУРГ", "ДЕМИУРГИНЯ", "Деміург", "Деміургиня" );
    case MAX_LEVEL - 1: return who_rank_cell( ch, vict, "{C", "Creator", "Creator", "ТВОРЯЩИЙ", "ТВОРЯЩАЯ", "Творець", "Творчиня" );
    case MAX_LEVEL - 2: return who_rank_cell( ch, vict, "{C", "Supreme", "Supreme", "ТВОРЯЩИЙ", "ТВОРЯЩАЯ", "Верховний", "Верховна" );
    case MAX_LEVEL - 3: return who_rank_cell( ch, vict, "{C", "Deity", "Deity", "ТВОРЯЩИЙ", "ТВОРЯЩАЯ", "Божество", "Божество" );
    case MAX_LEVEL - 4: return who_rank_cell( ch, vict, "{C", "God", "Goddess", "БОГ", "БОГИНЯ", "Бог", "Богиня" );
    case MAX_LEVEL - 5: return who_rank_cell( ch, vict, "{G", "Immortal", "Immortal", "БЕССМЕРТНЫЙ", "БЕССМЕРТНАЯ", "Безсмертний", "Безсмертна" );
    case MAX_LEVEL - 6: return who_rank_cell( ch, vict, "{G", "Demigod", "Demigod", "ПОЛУБОГ", "ПОЛУБОГИНЯ", "Напівбог", "Напівбогиня" );
    case MAX_LEVEL - 7: return who_rank_cell( ch, vict, "{G", "Angel", "Angel", "АНГЕЛ", "АНГЕЛ", "Янгол", "Янгол" );
    case MAX_LEVEL - 8: return who_rank_cell( ch, vict, "{G", "Avatar", "Avatar", "АВАТАР", "АВАТАР", "Аватар", "Аватар" );
    case MAX_LEVEL - 9: return who_rank_cell( ch, vict, vict->getSex( ) == SEX_FEMALE ? "{y" : "{G", "Legendary", "Legendary", "ЛЕГЕНДАРНЫЙ", "ЛЕГЕНДАРНАЯ", "Легендарний", "Легендарна" );
    }

    return DLString::emptyString;
}

/** Format left column of the 'who' output, with race/class/clan. */
static DLString who_cmd_left_column(PCharacter *ch, PCharacter *vict)
{
    std::basic_ostringstream<char> buf, tmp;

    DLString rank = who_cmd_rank( ch, vict );
    if (!rank.empty( ))
        return rank;

    /* Level */
    if (can_see_level(ch, vict)) {
        if (!can_see_profession(ch, vict))
            tmp << "{c";

        tmp << vict->getLevel() << "{x";
    }

    buf << fmt(0, "%3s", tmp.str( ).c_str( ) );
    tmp.str( "" );

    /* Race */
    tmp << vict->getRace( )->getPC( )->getWhoNameFor( ch );

    if (tmp.str( ).size( ) < 4)
        buf << "  " << fmt(0, "%-4s", tmp.str( ).c_str( ) );
    else
        buf << " " << fmt(0, "%-5s", tmp.str( ).c_str( ) );

    tmp.str( "" );

    /* Class */
    if (can_see_profession(ch, vict))
        tmp << "{Y" << vict->getProfession( )->getWhoNameFor( ch );

    buf << " " << fmt(0, "%3s", tmp.str( ).c_str( ) );
    return buf.str( );
}

/** One flag near the player name: the table's coloured letter, and the words
 *  a screen reader gets instead. */
struct WhoFlag {
    const char *code;
    const char *en, *ru, *ua;
};

/** Flags of a player in 'who', in the order the table shows them. */
static list<WhoFlag> who_flags(PCharacter *victim)
{
    list<WhoFlag> flags;
    XMLAttributes *attrs = &victim->getAttributes( );

    if (IS_SET( victim->comm, COMM_AFK ))  flags.push_back({ "{CA", "AFK", "AFK", "AFK" });
    if (victim->incog_level >= LEVEL_HERO) flags.push_back({ "{DI", "incognito", "инкогнито", "інкогніто" });
    if (victim->invis_level >= LEVEL_HERO) flags.push_back({ "{DW", "invisibility", "невидимость", "невидимість" });
    if (IS_KILLER( victim ))               flags.push_back({ "{RK", "killer", "убийца", "вбивця" });
    if (IS_THIEF( victim ))                flags.push_back({ "{RT", "thief", "вор", "злодій" });
    if (IS_SLAIN( victim ))                flags.push_back({ "{DS", "slain by a player", "смерть от игрока", "смерть від гравця" });
    if (IS_GHOST( victim ))                flags.push_back({ "{DG", "ghost", "призрак", "привид" });
    if (IS_DEATH_TIME( victim ))           flags.push_back({ "{DP", "protected by the gods", "под защитой богов", "під захистом богів" });
    if (IS_VIOLENT( victim ))              flags.push_back({ "{BV", "attacked a player", "нападение на игрока", "напад на гравця" });
    if (IS_SET( victim->act, PLR_WANTED))  flags.push_back({ "{RW", "wanted", "в розыске", "у розшуку" });
    if (victim->isAffected(gsn_manacles)) flags.push_back({ "{mM", "in manacles", "в кандалах", "у кайданах" });
    if (victim->isAffected(gsn_jail ))   flags.push_back({ "{mJ", "in prison", "в тюрьме", "у в'язниці" });
    if (!IS_SET( victim->act, PLR_CONFIRMED ) && victim->getRemorts( ).size( ) == 0)
        flags.push_back({ "{gU", "description not confirmed", "описание не подтверждено", "опис не підтверджено" });
    if (attrs->isAvailable("nochannel"))   flags.push_back({ "{mN", "no right to speak", "без права голоса", "без права голосу" });
    if (attrs->isAvailable( "nopost" ))    flags.push_back({ "{mP", "no right to write", "без права писать", "без права писати" });
    if (attrs->isAvailable( "nobug" ))     flags.push_back({ "{mB", "no right to report bugs", "без права сообщать об ошибках", "без права повідомляти про помилки" });
    if (attrs->isAvailable( "teacher" ))   flags.push_back({ "{gT", "teacher", "учитель", "вчитель" });

    return flags;
}

/** Format flags near the player name in 'who' command. */
static DLString who_cmd_flags(PCharacter *victim)
{
    std::basic_ostringstream<char> buf, result;

    for (auto &f: who_flags( victim ))
        buf << f.code;

    if (!buf.str( ).empty( ))
        result << "{x(" << buf.str( ) << "{x)";

    return result.str( );
}

/** Whether 'who' marks the victim (PK) for this viewer. */
static bool who_is_pk_target(PCharacter *ch, PCharacter *victim)
{
    // Report [553]: neither yourself nor an immortal is ever a real PK target
    // (is_safe(ch,ch) is false by definition, and gods can't be attacked), so
    // don't tag them (PK) here, and drop them from the 'who pk' filter.
    return victim != ch
        && !victim->is_immortal( )
        && victim->getModifyLevel( ) >= PK_MIN_LEVEL
        && !is_safe_nomessage( ch, victim );
}

/** The clan 'who' shows for the victim, or 0 when it is hidden. */
static const Clan * who_visible_clan(PCharacter *victim)
{
    if (victim->getClan( )->isHidden( ) || victim->get_trust() >= LEVEL_IMMORTAL)
        return 0;

    return &*victim->getClan( );
}

/** Pretitle, name and title, coloured as in the table, without a line end.
 *  Compact form (screen reader) trims the title and drops it when empty. */
static DLString who_name_title(PCharacter *ch, PCharacter *victim, const DLString &arg1, const DLString &arg2, bool compact = false)
{
    std::basic_ostringstream<char> buf;

    bool coder = victim->getAttributes().isAvailable("coder");
    if (victim->getLevel( ) > LEVEL_HERO
            || (coder && ch->isCoder( ) && victim->getLevel( ) >= LEVEL_HERO))
        buf << "{C";
    else
        buf << "{W";

    DLString descr = ch->seeName( victim );
    if (arg_is_strict(arg1, "nopretitle") || arg_is_strict(arg2, "nopretitle"))
        descr = victim->toNoun( ch )->decline('1');

    webManipManager->decorateCharacter( buf, descr, victim, ch );
    DLString title = Player::title(victim, Player::displayLang(ch));
    if (!compact)
        buf << "{x " << title << "{x";
    else {
        title.stripWhiteSpace( );
        buf << "{x";
        if (!title.colourStrip( ).stripWhiteSpace( ).empty( ))
            buf << " " << title << "{x";
    }
    return buf.str( );
}

/** Format offline players for the 'who' command. */
static DLString who_cmd_format_offline( PCharacter *ch, PCMemoryInterface *victim )
{
    ostringstream buf;
    Json::Value discord;

    get_json_attribute(victim, "discord", discord);

    DLString status = discord["status"].asString();
    DLString name = Player::displayLang(ch) != LANG_EN && !victim->getRussianName().getFullForm().empty()
        ? victim->getRussianName().decline('1') : victim->getName();

    // A screen reader can't see the star's colour: say the status in words.
    if (uses_screenreader(ch)) {
        lang_t lang = Player::displayLang(ch);
        const char *word = status == "online" ? lmsg(lang, "online", "в сети", "у мережі")
                         : status == "idle" ? lmsg(lang, "away", "не на месте", "не на місці")
                         : lmsg(lang, "busy", "занят", "зайнятий");
        return fmt(0, "{W%s{x (Discord, %s)\r\n", name.c_str(), word);
    }

    DLString color = status == "online" ? "G" : (status == "idle" ? "Y" : "R");
    buf << " {" << color << "*{x ";
    buf << "{W" << name << "  {D(Discord){x" << endl;

    return buf.str();
}

/** Format one line of 'who' command. */
static DLString who_cmd_format_char( PCharacter *ch, PCharacter *victim, DLString arg)
{
    DLString arg1 = arg.getOneArgument( );
    DLString arg2 = arg.getOneArgument( );
    std::basic_ostringstream<char> buf, tmp;

    /* Level, Race, Class */
    buf << "{x|" << who_cmd_left_column( ch, victim ) << "{x|";

    /* PK */
    if (who_is_pk_target( ch, victim ))
        tmp << "{x({rPK{x)";
    else if (arg_is_pk( arg1 ) || arg_is_pk( arg2 ))
        return "";

    buf << fmt(0, "%4s", tmp.str( ).c_str( ) );
    tmp.str( "" );

    /* Clan, (R) (L) */
    if (const Clan *clan = who_visible_clan( victim )) {
        tmp << "{x[{" << clan->getColor( ) << clan->getShortName( ).at( 0 ) << "{x]";

        if (clan->isLeader( victim ))
            tmp << "{R({CL{R){x";
        else if (clan->isRecruiter( victim ))
            tmp << "{R({CR{R){x";
        else
            tmp << "   ";
    }

    buf << fmt(0, "%6s", tmp.str( ).c_str( ) );
    tmp.str( "" );

    /* Remorts */
    int remorts = victim->getRemorts( ).size( );
    if (remorts) {
        if (remorts < 10)
                tmp << " {W({M" + DLString(remorts) + "{W)";
        else
                tmp << "{W({M" + DLString(remorts) + "{W)";
    }

    buf << fmt(0, "%4s", tmp.str( ).c_str( ) );
    tmp.str( "" );

    /* Flags */
    buf << fmt(0, "%9s", who_cmd_flags(victim).c_str( ) );

    /* Pretitle, Name, Title */
    buf << who_name_title( ch, victim, arg1, arg2 ) << endl;

    return buf.str( );
}

/** One line of 'who' for a screen reader: name and title first, then the same
 *  details as the table in words, separated by commas. What the table hides
 *  from this viewer stays hidden. */
static DLString who_cmd_format_char_sr( PCharacter *ch, PCharacter *victim, DLString arg )
{
    DLString arg1 = arg.getOneArgument( );
    DLString arg2 = arg.getOneArgument( );
    std::basic_ostringstream<char> buf;
    lang_t lang = Player::displayLang( ch );

    bool pk = who_is_pk_target( ch, victim );
    if (!pk && (arg_is_pk( arg1 ) || arg_is_pk( arg2 )))
        return "";

    buf << who_name_title( ch, victim, arg1, arg2, true );

    /* Rank, or level, race and class in full */
    DLString rank = who_cmd_rank( ch, victim );
    if (!rank.empty( )) {
        // The rank cell is padded to the column width: drop the padding.
        DLString word;
        for (char c: rank)
            if (c != ' ')
                word += c;
        buf << ", " << word;
    } else {
        buf << ", ";
        if (can_see_level( ch, victim ))
            buf << fmt(0, lmsg(lang, "level %d", "уровень %d", "рівень %d"), victim->getLevel( )) << " ";
        buf << victim->getRace( )->getNameFor( ch, victim ).ruscase('1');
        if (can_see_profession( ch, victim ))
            buf << " " << victim->getProfession( )->getNameFor( ch ).ruscase('1');
    }

    if (pk)
        buf << ", {rPK{x";

    if (const Clan *clan = who_visible_clan( victim )) {
        buf << ", " << lmsg(lang, "clan", "клан", "клан") << " {" << clan->getColor( ) << clan->getNameFor( lang ).ruscase('1') << "{x";
        if (clan->isLeader( victim ))
            buf << " " << lmsg(lang, "leader", "лидер", "лідер");
        else if (clan->isRecruiter( victim ))
            buf << " " << lmsg(lang, "recruiter", "вербовщик", "вербувальник");
    }

    int remorts = victim->getRemorts( ).size( );
    if (remorts)
        buf << ", " << fmt(0, lmsg(lang, "remorts %d", "перерождений %d", "перероджень %d"), remorts);

    for (auto &f: who_flags( victim ))
        buf << ", " << lmsg(lang, f.en, f.ru, f.ua);

    buf << endl;
    return buf.str( );
}


/*-------------------------------------------------------------------------
 * 'who' command.
 *------------------------------------------------------------------------*/
CMDRUN(who)
{
    ostringstream buf;
    DLString arguments = constArguments.toLower( );
    
    if (ch->getPC( ) == 0)
        return;

    PCharacter *pch = ch->getPC();
    list<PCharacter *> online = who_find_online(pch);
    int online_count = online.size();
    list<PCMemoryInterface *> offline = who_find_offline(pch);
    int offline_count = offline.size();
    int total = online_count + offline_count;

    // Refresh offline player count, just in case.
    Descriptor::setOfflineCount(offline_count);
    int week_peak = Descriptor::getWeekPeak();
    int week_uniques = who_count_week_uniques();

    // 'who summary' (called on every login by the nanny) prints only the head
    // count, so a newcomer sees right away who else is around.
    if (arguments == "summary") {
        ch->pecho(_("Сейчас в мире {W%1$d{w игрок%1$I|а|ов, еще {W%2$d{w в Discord. Всего {W%3$d{w, максимум за неделю {W%4$d{w, за неделю заходил%5$I|и|о {W%5$d{w персонаж%5$I|а|ей."),
                  online_count, offline_count, total, week_peak, week_uniques);
        return;
    }

    if (online_count > 0)
        buf << fmt(ch, _("Сейчас в мире {W%1$d{w игрок%1$I|а|ов:"), online_count) << endl;
    bool screenreader = uses_screenreader(ch);
    for (const auto &victim: online)
        buf << (screenreader ? who_cmd_format_char_sr(pch, victim, arguments)
                             : who_cmd_format_char(pch, victim, arguments));

    if (offline_count > 0)
        buf << endl << fmt(ch, _("Еще {W%1$d{w игрок%1$I|а|ов слыш%1$Iит|ат|ат общие каналы:"), offline_count) << endl;
    for (const auto &victim: offline)
        buf << who_cmd_format_offline(pch, victim);

    buf << endl;

    buf << fmt(ch, _("Всего {W%1$d{w, максимум за неделю {W%2$d{w, за неделю заходил%3$I|и|о {W%3$d{w персонаж%3$I|а|ей."),
               total, week_peak, week_uniques) << endl;

    if (!IS_SET( ch->act, PLR_CONFIRMED ) && pch->getRemorts( ).size( ) == 0) 
        buf << fmt(ch, _("Буква (U) рядом с твоим именем означает, что твое описание еще не одобрено богами.")) << endl
            << fmt(ch, _("Подробнее читай {y{hcсправка подтверждение{x.")) << endl;
    ch->send_to( buf );
}

/*-------------------------------------------------------------------------
 * WhoWebPromptListener
 *------------------------------------------------------------------------*/
class WhoWebPromptListener : public WebPromptListener {
public:
        typedef ::Pointer<WhoWebPromptListener> Pointer;

        virtual void run( Descriptor *, Character *, Json::Value &json );

        static Json::Value jsonPlayer( PCharacter *ch, PCharacter *wch );
        static Json::Value jsonWho( PCharacter *ch );
};

void WhoWebPromptListener::run( Descriptor *d, Character *ch, Json::Value &json )
{
    WebPromptAttribute::Pointer attr = ch->getPC( )->getAttributes( ).getAttr<WebPromptAttribute>( "webprompt" );
    Json::Value &prompt = json["args"][0];

    attr->updateIfNew( WHO, jsonWho( ch->getPC() ), prompt ); 
}    

Json::Value WhoWebPromptListener::jsonPlayer( PCharacter *ch, PCharacter *wch )
{
    Json::Value player;
    
    // Player name and sex.
    DLString name = wch->toNoun(ch)->decline('1');
    player["n"] = String::truncate(name, 10);
    player["s"] = wch->getSex( ) == SEX_MALE ? "m" : "f";

    // First 2 letters of player race.
    player["r"] = wch->getRace( )->getName( ).substr(0, 2);

    // Clan name (first letter) and colour. A hidden clan shows only to its
    // own members and immortals.
    const Clan *clan = &*wch->getClan( );
    if (clan->isHidden( ) && !ch->is_immortal( ) && ch->getClan( ) != wch->getClan( ))
        clan = &*clan_none;

    player["cn"] = clan->getName( ).substr(0, 1);
    
    DLString clr = clan->getColor( );
    if (!clr.empty( )) {
        player["cc"] = DLString(dl_isupper(clr.at(0)) ? "b" : "d") + dl_tolower(clr.at(0));
    }

    return player;
}

Json::Value WhoWebPromptListener::jsonWho( PCharacter *ch )
{
    Json::Value who;
    list<PCharacter *> players = who_find_online(ch);
    list<PCharacter *>::iterator p;

    // Populate player list.
    int pc = 0;
    for (p = players.begin( ); p != players.end( ); p++) {
        who["p"][pc++] = jsonPlayer( ch, *p );
    }

    // Total player count.
    who["t"] = DLString(players.size());
    return who;
}

PluginInitializer<WhoWebPromptListener> initWhoWebPromptListener;

/*-------------------------------------------------------------------------
 * /who and '/who <name>' public servlet
 *------------------------------------------------------------------------*/
JSONSERVLET_HANDLE(cmd_who, "/who")
{
    PCharacter dummy;
    dummy.getAttributes( ).getAttr<XMLStringAttribute>( "lang" )->setValue( "ru" );
    PCharacter dummyUa;
    dummyUa.getAttributes( ).getAttr<XMLStringAttribute>( "lang" )->setValue( "ua" );
    DLString playerName;
    
    servlet_get_arg(params, "message", playerName);

    // 'who' syntax, show all players
    if (playerName.empty()) {
        list<PCharacter *> online = who_find_online(0);
        list<PCMemoryInterface *> offline = who_find_offline(0);

        for (const auto &victim: online) {
            Json::Value wch;

            wch["name"]["en"] = victim->getName();
            wch["name"]["ru"] = victim->getRussianName().decline('1');
            wch["race"]["en"] = victim->getRace()->getName();
            wch["race"]["ru"] = victim->getRace()->getNameFor(&dummy, victim).ruscase('1');
            wch["race"]["ua"] = victim->getRace()->getNameFor(&dummyUa, victim).ruscase('1');

            if (victim->getClan() != clan_none && victim->getClan()->isValid()
                && !victim->getClan()->isHidden()) {
                // The "en" slot used to hold the Russian ceremonial name -- the
                // clan was the one field on this list with no English form.
                wch["clan"]["en"] = victim->getClan()->getNameFor(LANG_EN).colourStrip();
                wch["clan"]["ru"] = victim->getClan()->getRussianName().ruscase('1').colourStrip();
                wch["clan"]["ua"] = victim->getClan()->getNameFor(LANG_UA).ruscase('1').colourStrip();
            }

            if (!victim->getPretitle().empty())
                wch["pretitle"]["en"] = victim->getPretitle().colourStrip();

            if (!victim->getRussianPretitle().empty())
                wch["pretitle"]["ru"] = victim->getRussianPretitle().colourStrip();

            wch["title"] = Player::title(victim).colourStrip();
            wch["remorts"] = DLString(victim->getRemorts().size());

            body["people"].append(wch);
        }

        for (const auto &victim: offline) {
            Json::Value wch;

            wch["name"]["en"] = victim->getName();
            wch["name"]["ru"] = victim->getRussianName().decline('1');
            body["discord"].append(wch);
        }

        body["total"] = (int)(online.size() + offline.size());

        Descriptor::setOfflineCount(offline.size());
        body["weekPeak"] = Descriptor::getWeekPeak();
        body["weekUniques"] = who_count_week_uniques();
    }
    // 'whois <name>' syntax, lookup player details
    else {        
        PCMemoryInterface *player = PCharacterManager::find(playerName);

        if (!player) {
            body["error"] = "player not found";
            return;
        }

        body["name"]["en"] = player->getName();
        body["name"]["ru"] = player->getRussianName().decline('1');
        
        // "race" and "clan.name" stay Russian for older bot builds; the
        // per-language variants sit next to them.
        const Race &race = *player->getRace();
        bool female = player->getSex() == SEX_FEMALE;
        DLString raceName = female ? race.getFemaleName() : race.getMaleName();
        DLString raceNameUa = female ? race.getFemaleNameUa() : race.getMaleNameUa();
        if (raceNameUa.empty())
            raceNameUa = raceName;
        body["race"] = raceName.ruscase('1');
        body["raceEn"] = race.getName();
        body["raceUa"] = raceNameUa.ruscase('1');

        if (!player->getClan( )->isHidden()) {
            const Clan &clan = *player->getClan( );

            body["clan"]["name"] = clan.getRussianName().colourStrip().ruscase('1');
            body["clan"]["nameEn"] = clan.getNameFor(LANG_EN).colourStrip();
            body["clan"]["nameUa"] = clan.getNameFor(LANG_UA).ruscase('1').colourStrip();
            body["clan"]["level"] = player->getClanLevel();
            body["clan"]["title"] = clan.getTitle(player);
            body["clan"]["titleEn"] = clan.getTitle(player, LANG_EN);
            body["clan"]["titleUa"] = clan.getTitle(player, LANG_UA);
            body["clan"]["leader"] = clan.isLeader(player) ? "true" : "false";
            body["clan"]["recruiter"] = clan.isRecruiter(player) ? "true" : "false";
        }

        body["remorts"] = DLString(player->getRemorts().size());
    }
}

