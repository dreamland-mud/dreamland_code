/* $Id: cskills.cpp,v 1.1.2.3.6.2 2008/02/23 13:41:24 rufina Exp $
 *
 * ruffina, 2004
 */

#include "commandtemplate.h"
#include "stringlist.h"
#include "pcharacter.h"
#include "skill.h"
#include "skillgroup.h"
#include "spell.h"
#include "skillmanager.h"
#include "interp.h"
#include "comm.h"
#include "act.h"
#include "loadsave.h"
#include "merc.h"
#include "websocketrpc.h"
#include "screenreader.h"

#include "def.h"
#include "l10n.h"

PROF(vampire);

// Why a practiced, available skill rolls 0 right now (Skill::usable failed).
enum {
    BLOCK_NONE = 0,
    BLOCK_VAMPIRE,  // vampire spells need vampire form, GenericSkill::usable
    BLOCK_OTHER     // any other usable() veto, e.g. a clan without its item
};

// Exactly 4 visible chars: it replaces the 3-digit effective percent and the
// cell's leading pad, so the table grid keeps its width.
static const char * blocked_tag( Character *ch, int blocked )
{
    if (blocked == BLOCK_VAMPIRE)
        return lmsg(viewerLang(ch), "vamp", "вамп", "вамп");
    return lmsg(viewerLang(ch), " off", "выкл", "вимк");
}

static const char * blocked_text( Character *ch, int blocked )
{
    if (blocked == BLOCK_VAMPIRE)
        return lmsg(viewerLang(ch), "only in vampire form", "только в облике вампира", "лише в подобі вампіра");
    return lmsg(viewerLang(ch), "not working right now", "сейчас не работает", "зараз не діє");
}

struct SkillInfo
{
    DLString name;
    DLString id;
    int learned;
    int real;
    int level; 
    int mana;
    int moves;
    int adept;
    int maximum;
    int help_id;
    int blocked;
    bool spell;
    bool active;
    bool passive;
    bool available;

    static bool cmp_by_name( SkillInfo a, SkillInfo b )
    {
        return a.name.compareRussian(b.name) < 0;
    }
    static bool cmp_by_level( SkillInfo a, SkillInfo b )
    {
        return a.level < b.level;
    }
    static bool cmp_by_learned( SkillInfo a, SkillInfo b )
    {
        return a.learned < b.learned;
    }

    const char * colorLearned( );
    const char * colorReal( );
    const char * color( int );
};

const char * SkillInfo::colorLearned( )
{
    return color( learned );
}
const char * SkillInfo::colorReal( )
{
    return color( real );
}
const char * SkillInfo::color( int x )
{
    if (x <= 1)
        return "{R";
    else if (x >= maximum)
        return "{C";
    else if (x >= adept)
        return "{c";
    else 
        return "{x";
}

struct AllSkillsList : public std::list<SkillInfo> {
    bool parse( DLString &, std::ostream &, Character * );
    void make( Character *ch );
    void display( std::ostream & );
    
    DLString mycmd;
    int levHigh, levLow;
    bool fActive, fPassive, fSpell;
    SkillGroup *group;
    bool (*criteria) ( SkillInfo, SkillInfo );
    Character *ch;
};


bool AllSkillsList::parse( DLString &argument, std::ostream &buf, Character *ch )
{
    StringList tokens(argument);

    group = NULL;
    criteria = 0;
    fSpell = fActive = fPassive = false;
    int num1 = 0, num2 = 0;
    bool fAll = false;

    // Analyse all arguments one by one for keywords.
    for (unsigned int i = 0; i < tokens.size(); ) {
        DLString t = tokens[i];

        // May be <level> or one of <level1> <level2>?
        if (t.isNumber()) {
            if (fAll) {
                buf << fmt(ch, _("Диапазон уровней нельзя задать одновременно со словом все.")) << endl;
                return false;
            }

            if (!num1)
                num1 = t.toInt();
            else if (!num2)
                num2 = t.toInt();
            else {
                buf << fmt(ch, _("Укажи уровень (например, 15) или диапазон уровней (например, 10 42)")) << endl;
                return false;
            }

            i++;
            continue;
        }

        // 'all' argument cannot be mixed with levels. 
        if (arg_is_all(t)) {
            if (num1 || num2) {
                buf << fmt(ch, _("Диапазон уровней нельзя задать одновременно со словом {yвсе{x.")) << endl;
                return false;                        
            }
            fAll = true;
            i++;
            continue;
        }

        // Found "sortby" argument, check if it's "sortby <criteria>".
        if (arg_is(t, "sortby")) {
            if (criteria) {
                buf << fmt(ch, _("Критерий сортировки не может быть задан дважды.")) << endl;
                return false;
            }

            if (i != tokens.size() - 1) {
                DLString nextToken = tokens[i+1];
                if (arg_is(nextToken, "name"))
                    criteria = SkillInfo::cmp_by_name;
                else if (arg_is(nextToken, "level"))
                    criteria = SkillInfo::cmp_by_level;
                else if (arg_is(nextToken, "learned"))
                    criteria = SkillInfo::cmp_by_learned;
                else {
                    buf << fmt(ch, _("Неправильный критерий сортировки '%1$s', допустимые значения: 'имя', 'уровень' или 'изучено'"), nextToken.c_str()) << endl;
                    return false;
                }

                i += 2;
                continue;
            }

            buf << fmt(ch, _("Укажите критерий сортировки ('имя', 'уровень' или 'изучено').")) << endl;
            return false;
        }

        // Skill type specifiers:
        if (arg_is(t, "skills")) {
            fPassive = fActive = true;
            i++;
            continue;
        }
        if (arg_is(t, "spells")) {
            fSpell = true;
            i++;
            continue;
        }
        if (arg_is(t, "passive")) {
            fPassive = true;
            i++;
            continue;
        }
        if (arg_is(t, "active")) {
            fActive = true;
            i++;
            continue;
        }

        // May be a group name?
        if ((group = skillGroupManager->findUnstrict(t))) {
            i++;
            continue;
        }

        // Unknown garbage.
        buf << fmt(ch,
            _("Неверный параметр '%1$s', подходящие фильтры: "
            "заклинания, навыки, пассивные, "
            "активные, название группы умений, диапазон уровней.\r\n"), t.c_str());
        return false;
    }

    // Fill in reasonable defaults.
    if (fAll) {
        levLow = 1;
        levHigh = MAX_LEVEL;
    } else if (num1 && !num2) {
        levLow = levHigh = num1; // Strict level is specified.
    } else { // Either no levels or a level range is specified.
        levLow = num1 ? num1 : 1;
        levHigh = num2 ? num2 : ch->getRealLevel(); 
    }

    if (!criteria)
        criteria = &SkillInfo::cmp_by_level;

    if (!fActive && !fPassive && !fSpell)
        fActive = fPassive = fSpell = true; // Display all skill types unless specified explicitly

    return true;
}

void AllSkillsList::make( Character *ch )
{
    this->ch = ch;

    SkillInfo info;

    // Collate all displayable skills into a list.
    for (int sn = 0; sn < SkillManager::getThis( )->size( ); sn++) {
        Skill *skill = SkillManager::getThis( )->find( sn );
        Spell::Pointer spell = skill->getSpell( );                

        // Hide skills that will never become available for this player on any level.
        if (!skill->visible( ch ))
            continue;

        // Start collecting skill details.
        info.name = skill->getNameFor( ch ).ruscase('1');
        info.id = skill->getName( );
        info.real = skill->getEffective( ch );
        info.spell = spell && spell->isCasted();
        info.passive = skill->isPassive();
        info.active = !info.spell && !info.passive;

        // Apply skill type filters.
        if (!fSpell && info.spell)
            continue;

        if (!fActive && info.active)
            continue;

        if (!fPassive && info.passive)
            continue;

        // Apply group filter.
        if (group && !skill->hasGroup(group->getIndex()))
            continue;

        // Apply level filters.
        info.level = skill->getLevel( ch );

        if (info.level > levHigh || info.level < levLow)
            continue;

        // Collect all other skill details.
        info.available = skill->available( ch );
        info.maximum = skill->getMaximum( ch );

        if (ch->is_npc( )) {
            info.learned = skill->getLearned( ch );
            info.adept = info.learned;
        }
        else {
            PCSkillData &data = ch->getPC( )->getSkillData( sn );
            info.learned = data.learned;
            info.adept = skill->getAdept( ch->getPC( ) );
        }

        // A practiced skill that can't fire right now says why instead of a bare 0.
        info.blocked = BLOCK_NONE;
        if (info.available && info.learned > 0 && !skill->usable( ch, false )) {
            if (!ch->is_npc( ) && ch->getProfession( ) == prof_vampire
                    && spell && !IS_VAMPIRE(ch))
                info.blocked = BLOCK_VAMPIRE;
            else
                info.blocked = BLOCK_OTHER;
        }

        info.mana = skill->getMana(ch);
        info.moves = skill->getMoves(ch);

        // -1: the skill has a help the viewer may not read (a Guild trick
        // stub), so neither a link nor a help button goes out for it.
        if (skill->getSkillHelp() && skill->getSkillHelp()->getID() > 0)
            info.help_id = skill->getSkillHelp()->visible(ch)
                ? (int)skill->getSkillHelp()->getID() : -1;
        else
            info.help_id = 0;

        push_back( info );
    }

    // Apply sorting criteria.
    sort( criteria );
}


void AllSkillsList::display( std::ostream & buf )
{
    int prevLevel = 0, firstColumn = true;
    bool seenVampire = false, seenOther = false;

    if (empty( )) {
        buf << fmt(ch, _("Не найдено ни одного умения.")) << endl;
        return;
    }

    // Deside if we should display two columns or just one, for wider skill names.
    int tmp_max = 0;
    int tmp_len;
    for (iterator i = begin( ); i != end( ); i++) {
        SkillInfo info = *i;
        tmp_len = info.name.size();
        if ( tmp_len > tmp_max ) tmp_max = tmp_len;
    }    
    int bool_long_name = 0;
    if ( tmp_max > 19 ) bool_long_name = 1;

    // A screen reader gets one skill per line under its level, no table.
    bool screenreader = uses_screenreader( ch );

    // Draw the header. 
    if (!screenreader)
    buf << "{W=========================================================="
        << (bool_long_name ? "{x" : "====================={x")
        << endl
        << fmt(0, (bool_long_name ?
                       "%7s| %-30s| %-7s |%4s{W|{x " :
                       "%7s| %-18s| %-7s |%4s{W|{x "),
                      l(ch, "Уровень"), l(ch, "Умение"), l(ch, "Изучено"), l(ch, "Цена") )
        << fmt(0, (bool_long_name ?
                       "" : "%-18s| %-7s |%4s"),
                     l(ch, "Умение"), l(ch, "Изучено"), l(ch, "Цена"))
        << endl
        << (bool_long_name ?
            "{W-------+----------------------------------+---------+----+{x" : 
            "{W-------+--------------------+---------+----+--------------------+---------+----{x")
        << endl;

    WebList web(ch, "skills");

    // Draw the skill table.
    for (iterator i = begin( ); i != end( ); i++) {
        SkillInfo info = *i;

        if (info.available && info.blocked == BLOCK_VAMPIRE)
            seenVampire = true;
        else if (info.available && info.blocked == BLOCK_OTHER)
            seenOther = true;

        if (web.active( )) {
            DLString label = !info.available
                ? fmt(0, lmsg(viewerLang(ch), "%s, not available yet", "%s, пока недоступно", "%s, поки недоступно"),
                      info.name.c_str( ))
                : info.blocked != BLOCK_NONE
                ? fmt(0, "%s, %d%%, %s", info.name.c_str( ), info.learned, blocked_text(ch, info.blocked))
                : info.real != info.learned
                ? fmt(0, "%s, %d%% (%d%%)", info.name.c_str( ), info.learned, info.real)
                : fmt(0, "%s, %d%%", info.name.c_str( ), info.learned);
            int row = web.row(label, info.id, DLString(info.level));
            web.data(row, "level", info.level);
            web.data(row, "available", info.available);
            if (info.available) {
                web.data(row, "learned", info.learned);
                web.data(row, "real", info.real);
                if (info.blocked != BLOCK_NONE)
                    web.data(row, "blocked", DLString(blocked_text(ch, info.blocked)));
                if (info.mana > 0)
                    web.data(row, "mana", info.mana);
                else if (info.moves > 0)
                    web.data(row, "moves", info.moves);
            }
            DLString quoted = info.id.find(' ') == DLString::npos ? info.id : "'" + info.id + "'";
            web.action(row, "practice", "practice " + quoted);
            if (info.help_id >= 0)
                web.action(row, "help", info.help_id > 0 ? "help " + DLString(info.help_id) : "help " + info.id);
        }

        if (screenreader) {
            if (info.level != prevLevel)
                buf << fmt(0, "%s %d:", l(ch, "Уровень"), info.level) << endl;

            if (info.help_id > 0)
                buf << "{hh" << info.help_id << " ";
            buf << "{c" << info.name << "{x";

            if (!info.available)
                buf << lmsg(viewerLang(ch), ", not available yet", ", пока недоступно", ", поки недоступно");
            else if (info.blocked != BLOCK_NONE)
                buf << fmt(0, ", %d%%, %s", info.learned, blocked_text(ch, info.blocked));
            else if (info.real != info.learned)
                buf << fmt(0, ", %d%% (%d%%)", info.learned, info.real);
            else
                buf << fmt(0, ", %d%%", info.learned);

            if (info.mana > 0 && info.available)
                buf << fmt(0, lmsg(viewerLang(ch), ", %d mana", ", мана %d", ", мана %d"), info.mana);
            else if (info.moves > 0 && info.available)
                buf << fmt(0, lmsg(viewerLang(ch), ", %d moves", ", шаги %d", ", кроки %d"), info.moves);

            buf << endl;
            prevLevel = info.level;
            continue;
        }

        if (info.level != prevLevel) {
            if (!firstColumn) {
                firstColumn = true;
                buf << "                   |         |" << endl;
            }

            buf << fmt(0, "  %3d  |", info.level );
        }
        else if (firstColumn)
            buf << "       |";

        if (info.help_id > 0)
            buf << "{hh" << info.help_id << " ";
        else
            buf << " ";
            
        if (bool_long_name)
            buf << fmt(0, "{c%-30s{x|", info.name.c_str( ) );
        else
            buf << fmt(0, "{c%-18s{x|", info.name.c_str( ) );

        if (info.available && info.blocked != BLOCK_NONE)
            buf << fmt(0, "%s%3d{x({R%s{x)|",
                              info.colorLearned( ), info.learned,
                              blocked_tag(ch, info.blocked) );
        else if (info.available)
            buf << fmt(0, " %s%3d{x(%s%3d{x)|",
                              info.colorLearned( ), info.learned, 
                              info.colorReal( ), info.real );
        else
            buf << "   n/a   |";

        // One 4-wide cost cell: mana, or moves marked with a letter (warrior
        // skills cost moves, up to 200).
        if (info.mana > 0 && info.available)
            buf << fmt(0, bool_long_name ? " %3d" : " %-3d", info.mana );
        else if (info.moves > 0 && info.available)
            buf << fmt(0, info.moves < 100 ? " %2d%s" : "%3d%s", info.moves, l(ch, "ш"));
        else
            buf << "    ";

        if (firstColumn)
            buf << "{W|{x";
        else 
            buf << endl;

        prevLevel = info.level;

        if (!bool_long_name)
            firstColumn = !firstColumn;
        else
            buf << endl;
    }

    if (!firstColumn) 
        buf << "                   |         |" << endl;

    web.send( );

    if (!screenreader)
        buf << fmt(ch, _("Цена -- мана, или шаги с пометкой %1$s.\r\n"), l(ch, "ш"));

    // One legend line for the tags that replaced a 0 in the table above.
    if (!screenreader && (seenVampire || seenOther)) {
        DLString legend;
        if (seenVampire)
            legend << DLString(blocked_tag(ch, BLOCK_VAMPIRE)).stripWhiteSpace( )
                   << " -- " << blocked_text(ch, BLOCK_VAMPIRE);
        if (seenOther)
            legend << (legend.empty( ) ? "" : ", ")
                   << DLString(blocked_tag(ch, BLOCK_OTHER)).stripWhiteSpace( )
                   << " -- " << blocked_text(ch, BLOCK_OTHER);
        buf << "{R" << legend << "{x." << endl;
    }

    buf << fmt(ch,
        _("Также используй фильтры "
        "{y{hc%1$s заклинания{x, {y{hc%1$s навыки{x, {y{hc%1$s пассивные{x, "
        "{y{hc%1$s активные{x, группа умений и диапазон уровней (например, 10 или 10 42)\r\n"), mycmd.c_str());

    buf << endl << fmt(ch, _("См. также {y{hc%1$s ?{x."), mycmd.c_str()) << endl;
}

/*
 * Skill command arguments, a combination of ANY of the following:
 * 
 * skills|навыки
 * spells|заклинания
 * active|активные
 * passive|пассивные
 * sortby name|level|learned
 * <skill group>
 * 
 * A level filter can be specified as well, one of:
 * 
 * all|все -- show skills from 1 to 100
 * <level1> <level2> -- show skills from given level range
 * <level> -- show skills only for the given level
 * If ommitted, show all skills from 1 to current player level.
 */
CMDRUN( skills )
{
    DLString argument = constArguments;

    if (arg_is_help(argument)) {
        interpret_raw(ch, "help", "%s", DLString(getHelp()->getID()).c_str());
        return;
    }

    AllSkillsList slist;
    std::basic_ostringstream<char> buf;
    
    // The usage hints below name the command back to the reader, so it has to
    // be the spelling their own language accepts, not always the Russian one.
    slist.mycmd = getNameFor(viewerLang(ch));

    if (!slist.parse( argument, buf, ch )) {
        ch->send_to( buf );
        return;
    }
    
    slist.make( ch );
    slist.display( buf );

    page_to_char( buf.str( ).c_str( ), ch );
}


