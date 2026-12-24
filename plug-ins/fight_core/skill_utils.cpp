#include <string.h>

#include "skill_utils.h"
#include "skilllevelhook.h"
#include "clanownshook.h"
#include "skillreference.h"
#include "skillgroup.h"
#include "spell.h"
#include "religion.h"
#include "affect.h"
#include "pcharacter.h"
#include "player_utils.h"
#include "core/object.h"
#include "calendar_utils.h"
#include "skill.h"
#include "l10n.h"
#include "bonus.h"
#include "affectflags.h"
#include "damageflags.h"
#include "dreamland.h"
#include "act.h"
#include "merc.h"


const char SKILL_HEADER_BG = 'W';
const char SKILL_HEADER_FG = 'Y';
const char *SKILL_INFO_PAD = "  {W*{x ";

GROUP(none);
GROUP(fightmaster);
GROUP(defensive);
GSN(none);
GSN(turlok_fury);
GSN(athena_wisdom);
GSN(scrolls);
GSN(staff);
GSN(wands);
RELIG(none);

bool temporary_skill_active( const Skill *skill, CharacterMemoryInterface *mem )
{
    if (!mem->getPCM())
        return false;
    
    PCSkillData &data = mem->getPCM()->getSkills().get(skill->getIndex());
    return temporary_skill_active(data);
}

bool temporary_skill_active( const PCSkillData &data )
{
    if (!data.isTemporary())
        return false;

    long today = day_of_epoch(time_info);
    long start = data.start.getValue();
    if (start > today)
        return false;

    long end = data.end.getValue();
    if (end == PCSkillData::END_NEVER)
        return true;

    return today <= end;
}

DLString spell_utterance(Skill *skill)
{
    char buf  [MAX_STRING_LENGTH];
    char spellName [MAX_STRING_LENGTH];
    char *pName;
    int iSyl;
    int length;

    struct syl_type
    {
        const char *        old;
        const char *        _new;
    };

    static const struct syl_type syl_table[] =
    {
        { " ",                " "                },
        { "ar",                "abra"                },
        { "au",                "kada"                },
        { "bless",        "fido"                },
        { "blind",        "nose"                },
        { "bur",        "mosa"                },
        { "cu",                "judi"                },
        { "de",                "oculo"                },
        { "en",                "unso"                },
        { "light",        "dies"                },
        { "lo",                "hi"                    },
        { "mor",        "zak"                },
        { "move",        "sido"                },
        { "ness",        "lacri"                },
        { "ning",        "illa"                },
        { "per",        "duda"                },
        { "ra",                "gru"                },
        { "fresh",        "ima"                },
        { "re",                "candus"        },
        { "son",        "sabru"                },
        { "tect",        "infra"                },
        { "tri",        "cula"                },
        { "ven",        "nofo"                },
        { "ust",        "lon"           },
        { "a", "a" }, { "b", "b" }, { "c", "q" }, { "d", "e" },
        { "e", "z" }, { "f", "y" }, { "g", "o" }, { "h", "p" },
        { "i", "u" }, { "j", "y" }, { "k", "t" }, { "l", "r" },
        { "m", "w" }, { "n", "i" }, { "o", "a" }, { "p", "s" },
        { "q", "d" }, { "r", "f" }, { "s", "g" }, { "t", "h" },
        { "u", "j" }, { "v", "z" }, { "w", "x" }, { "x", "n" },
        { "y", "l" }, { "z", "k" },
        { "", "" }
    };

    buf[0]        = '\0';
    strcpy( spellName, skill->getName( ).c_str( ) );

    for ( pName = spellName; *pName != '\0'; pName += length ) {
        for ( iSyl = 0; (length = strlen(syl_table[iSyl].old)) != 0; iSyl++ ) {
            if ( !str_prefix( syl_table[iSyl].old, pName ) ) {
                strcat( buf, syl_table[iSyl]._new );
                break;
            }
        }

        if ( length == 0 )
            length = 1;
    }

    return buf;
}

Skill * skillref_to_pointer(const XMLSkillReference &ref)
{
    Skill *skill = const_cast<Skill *>(const_cast<XMLSkillReference *>(&ref)->getElement());
    return skill;
}

char skill_learned_colour(const Skill *skill, PCharacter *ch)
{
    int percent = ch->getSkillData(
                        skill->getIndex()).learned;

    if (percent == 1)
        return 'R';
    if (percent >= skill->getMaximum( ch ))
        return 'C';
    if (percent > skill->getAdept( ch ))
        return 'c';
    return 'x';
}

/* The one name a skill header shows: the reader's own. It used to append a
 * second, always-English name on the theory that English was the only form
 * every client could type -- so a Ukrainian reader saw the Ukrainian name
 * paired with the English one, two alphabets in one line. But skill_lookup
 * resolves a skill by its name in ANY language (XMLMultiString::matchesStrict
 * iterates every lang), so the reader's own name is already typable; the other
 * names stay matchable keywords, they just no longer clutter the header.
 * getNameFor() falls back to RU for a skill with no <name l="ua">, so those
 * read exactly as before. */
DLString print_names_for(const Skill *skill, Character *ch)
{
    DLString name = skill->getNameFor(Player::displayLang(ch));

    return fmt(0, "'{%c%N1{%c'",
        SKILL_HEADER_FG, name.c_str(), SKILL_HEADER_BG);
}

/* The word a skill help opens with. It used to be the Russian noun declined
 * through the Flexer, with no language branch at all, so an English reader's
 * fireball help started "Заклинание 'fireball'". RU resolves to the same word
 * the Flexer produced, so Russian output is unchanged. */
DLString print_what(const Skill *skill, Character *ch)
{
    ostringstream buf;

    buf << "{" << SKILL_HEADER_BG
        << l(ch, skill_is_spell(skill) ? "Заклинание" : "Умение");

    return buf.str();
}

/* The group used to be a clause tacked onto the opening sentence, which made a
 * header that already carried two names and a kind run to three lines. It is a
 * property of the skill like its lag and its mana cost, so it now joins them in
 * the bullet list underneath, and returns a whole line of its own. */
DLString print_group_for(const Skill *skill, Character *ch)
{
    vector<int> groups = const_cast<Skill *>(skill)->getGroups().toArray();    
    if (groups.empty())
        return DLString::emptyString;

    ostringstream buf;
    buf << SKILL_INFO_PAD
        << (groups.size() == 1 ? l(ch, "Группа: ") : l(ch, "Группы: "));

    for (unsigned int g = 0; g < groups.size(); g++) {
        if (g > 0)
            buf << ", ";

        buf << "'{hg{" << SKILL_HEADER_FG 
            << skillGroupManager->find(groups[g])->getNameFor(ch) << "{hx"
            << "{x'";
    }

    buf << "." << endl;
    return buf.str();
}

bool skill_is_spell(const Skill *skill)
{
    return skill->getSpell( ) && skill->getSpell( )->isCasted( );
}
 
DLString skill_what(const Skill *skill)
{
    return skill_is_spell(skill) ? "заклинани|е|я|ю|е|ем|и" : "умени|е|я|ю|е|ем|и";
} 

DLString skill_what_plural(const Skill *skill)
{
    return skill_is_spell(skill) ? "заклинания" : "умения";
}
 
int skill_learned_from_affects(const Skill *skill, PCharacter *ch)
{    
    int learned = 0;

    for (auto group: const_cast<Skill *>(skill)->getGroups().toArray())
        learned += ch->mod_skill_groups[group];

    learned += ch->mod_skills[skill->getIndex()];
    learned += ch->mod_skill_all;
    return learned;
}

// An account this old (all lives of all its chars) is a seasoned veteran.
static const int VETERAN_ACCOUNT_HOURS = 5000;
// The veteran's edge on every skill they actually have, before the 100 clamp.
static const int VETERAN_SKILL_BONUS = 2;

int skill_lasting_bonus(const Skill *skill, PCharacter *ch)
{
    int bonus = skill_learned_from_affects(skill, ch);

    if (pc_account_hours(ch) >= VETERAN_ACCOUNT_HOURS)
        bonus += VETERAN_SKILL_BONUS;

    return bonus;
}

int skill_lasting_percent(const Skill *skill, Character *ch)
{
    int percent = skill->getLearned(ch);

    // No bonus for a skill ch can't use, as in BasicSkill::getEffective.
    if (percent >= 1 && !ch->is_npc())
        percent += skill_lasting_bonus(skill, ch->getPC());

    return URANGE(0, percent, 100);
}

DLString skill_effective_bonus(const Skill *skill, PCharacter *ch)
{
    int learned = ch->getSkillData(skill->getIndex()).learned;
    int eff = skill->getEffective(ch);

    if (eff == learned)
        return DLString::emptyString;

    return fmt(ch, _(", работает на {C%1$d%%{x"), eff);
}

SkillLevelBonusHook skill_level_bonus_hook = 0;
ClanOwnsHook clan_owns_hook = 0;

bool clan_char_owns( Character *ch, const DLString &id )
{
    return ch && clan_owns_hook && clan_owns_hook( ch, id );
}

ClanPowerHook clan_power_hook = 0;

int clan_char_power( Character *ch )
{
    return ch && clan_power_hook ? clan_power_hook( ch ) : -1;
}

int skill_level(Skill &skill, Character *ch)
{
    return skill_level_bonus(skill, ch) + ch->getModifyLevel();
}

int skill_level_bonus(Skill &skill, Character *ch)
{
    int slevel = 0;

    if (skill.getIndex() == gsn_none)
        return slevel;

    if (!ch->is_npc()) {
        for (auto group: skill.getGroups().toArray())
            slevel += ch->getPC()->mod_level_groups[group];

        slevel += ch->getPC()->mod_level_skills[skill.getIndex()];
        slevel += ch->getPC()->mod_level_all;

        if (skill.getSpell() && skill.getSpell()->isCasted())
            slevel += ch->getPC()->mod_level_spell;
    }

    if (skill.hasGroup(group_fightmaster) && ch->isAffected(gsn_turlok_fury) && chance(50)) {
        slevel += number_range(1, 5);
    }

    if (skill.hasGroup(group_defensive) && ch->isAffected(gsn_athena_wisdom) && chance(50)) {
        slevel += number_range(1, 5);
    }

    if (skill_level_bonus_hook)
        slevel += skill_level_bonus_hook(skill, ch);
    
    return slevel;
}

// Returns which skill governs the usage of a given item, e.g. 'scrolls' for ITEM_SCROLL.
static Skill & skill_for_item_type(Object *obj)
{
    switch (obj->item_type) {
        case ITEM_SCROLL: return *gsn_scrolls;
        case ITEM_WAND:   return *gsn_wands;
        case ITEM_STAFF:  return *gsn_staff;
        default:          return *gsn_none;
    }
}

short get_wear_level( Character *ch, Object *obj ) 
{
    int wear_mod, level_diff, itemtype_bonus;
    
    wear_mod = ch->getProfession( )->getWearModifier( obj->item_type );
    level_diff = ch->getModifyLevel( ) - ch->getRealLevel( );
    itemtype_bonus = skill_level_bonus(
        skill_for_item_type(obj), ch
    );
            
    return max( 1, obj->level - wear_mod - level_diff - itemtype_bonus );
}

int skill_lookup(const DLString &constName, Character *ch)
{
    int i;
    const Skill *skill;
    DLString name = constName.toLower().quote().getOneArgument(); // support skill name like 'cure p' with explicit quotes

    if (name.empty( ))
        return -1;
    
    // Strict lookup: always return an exact match available for ch.
    for (i = 0; i < skillManager->size(); i++) {
        skill = skillManager->find(i);
        if (skill->matchesStrict(name))
            if (!ch || skill->available(ch))
                return i;
    }

    // Unstrict lookup by partial name , e.g. 'cur po' for 'cure poison'.
    for (i = 0; i < skillManager->size(); i++) {
        skill = skillManager->find(i);
        if (skill->matchesUnstrict(name))
            if (!ch || skill->available(ch))
                return i;
    }

    // Nothing found for ch, try again without specifying target character.
    if (ch)
        return skill_lookup(constName, 0);

    return -1;
}

bool bonus_check_and_report(Bonus &bonus, Character *ch)
{
    if (ch->is_npc())
        return false;

    if (!bonus.isActive(ch->getPC(), time_info))
        return false;

    ostringstream buf;
    bonus.reportAction(ch->getPC(), buf);
    ch->send_to(buf);
    
    return true;
}
