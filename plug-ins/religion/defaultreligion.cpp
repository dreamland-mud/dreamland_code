/* $Id$
 *
 * ruffina, 2004
 */
#include "defaultreligion.h"
#include "helpsave.h"
#include "helpmeta.h"
#include "religionattribute.h"
#include "logstream.h"

#include "xmltableloaderplugin.h"
#include "pcharacter.h"
#include "player_utils.h"
#include "race.h"
#include "profession.h"
#include "grammar_entities_impl.h"
#include "clan.h"
#include "liquid.h"
#include "object.h"
#include "skill.h"
#include "skillmanager.h"
#include "skillgroup.h"

#include "religionflags.h"
#include "liquidflags.h"
#include "websocketrpc.h"
#include "l10n.h"
#include "act.h"
#include "stringlist.h"
#include "merc.h"
#include "def.h"

static const DLString LABEL_RELIGION = "religion";

TABLE_LOADER_IMPL(ReligionLoader, "religions", "Religion");

/*-------------------------------------------------------------------
 * ReligionHelp 
 *------------------------------------------------------------------*/
const DLString ReligionHelp::TYPE = "ReligionHelp";

void ReligionHelp::setReligion( DefaultReligion::Pointer religion )
{
    this->religion = religion;
    
    addAutoKeyword( religion->getName( ) );
    addAutoKeyword( religion->getRussianName( ).ruscase( '1' ) );
    if (!religion->nameUa.empty( ))
        addAutoKeyword( religion->nameUa.ruscase( '1' ) );
    // The header now shows only getNameFor(ch); register every form it can return
    // so the shown name always round-trips. EN readers see shortDescr, and a
    // female worshipper of the atheist 'none' religion sees the gendered forms.
    if (!religion->getShortDescr( ).empty( ))
        addAutoKeyword( religion->getShortDescr( ) );
    if (!religion->nameRusFemale.empty( ))
        addAutoKeyword( religion->nameRusFemale.ruscase( '1' ) );
    if (!religion->nameUaFemale.empty( ))
        addAutoKeyword( religion->nameUaFemale.ruscase( '1' ) );
    labels.addTransient(LABEL_RELIGION);

    helpManager->registrate( Pointer( this ) );
}

void ReligionHelp::unsetReligion( )
{
    helpManager->unregistrate( Pointer( this ) );
    religion.clear( );
    keywordsAuto.clear();
    refreshKeywords();
    labels.transient.clear();
    labels.refresh();
}

void ReligionHelp::save() const
{
    if (religion)
        help_save_owner(this, religion.getPointer());

}
DLString ReligionHelp::getTitle(const DLString &label) const
{
    ostringstream buf;

    // Website: right-hand side table of contents
    if (label == "toc") {
        if (religion)
            buf << religion->getRussianName().ruscase('1').upperFirstCharacter();
        return buf.str();
    }

    // Website: article title
    if (label == "title") {
        return DLString::emptyString;
    }

    // Default title if not set explicitly.
    if (title.get(RU).empty() && religion)
        return "Религия {c" + religion->getRussianName().ruscase('1') + "{x";

    return HelpArticle::getTitle(label);
}

/**
 * Same title, composed in the viewer's language.
 *
 * Most articles carry no authored <title> -- theirs is assembled here at
 * display time, and that assembly was Russian for every viewer, including the
 * "toc" form the website's category rail is built from.
 */
static DLString religion_name_for(::Pointer<DefaultReligion> religion, lang_t lang)
{
    if (lang == LANG_EN)
        return religion->getName();

    if (lang == LANG_UA && !religion->getNameUa().empty())
        return religion->getNameUa().ruscase('1');

    return religion->getRussianName().ruscase('1');
}

DLString ReligionHelp::getTitle(const DLString &label, lang_t lang) const
{
    if (!religion || !title.get(RU).empty())
        return HelpArticle::getTitle(label, lang);

    if (label == "title")
        return DLString::emptyString;

    DLString name = religion_name_for(religion, lang);

    if (label == "toc")
        return name.upperFirstCharacter();

    return "{c" + name.upperFirstCharacter() + "{x";
}

// The Path keys a religion lists, with the help article of each Path.
static const struct {
    const char *key;
    int help;
    const char *name;
} religion_paths[] = {
    { "light",   6,    "Свет" },
    { "dark",    7,    "Тьма" },
    { "reason",  8,    "Разум" },
    { "rage",    10,   "Ярость" },
    { "order",   23,   "Порядок" },
    { "chaos",   25,   "Хаос" },
    { "nature",  49,   "Природа" },
    { "society", 52,   "Общество" },
    { "freedom", 1497, "Свобода" },
};

bool DefaultReligion::isPathKey(const DLString &key)
{
    for (auto &p: religion_paths)
        if (key == p.key)
            return true;

    return false;
}

static DLString religion_paths_line(const DefaultReligion *religion, Character *ch)
{
    StringList result;

    for (auto &key: religion->paths.getValue().split(" "))
        for (auto &p: religion_paths)
            if (key == p.key)
                result.push_back(DLString("{hh") + DLString(p.help) + l(ch, p.name) + "{x");

    return result.join(", ");
}

// Races, classes and clans the god looks after, each in the reader's language.
static DLString religion_patrons_line(const DefaultReligion *religion, Character *ch)
{
    lang_t lang = Player::displayLang(ch);
    StringList result;

    for (auto i: religion->patronsRaces.toArray()) {
        Race *race = raceManager->find(i);
        if (lang == LANG_EN)
            result.push_back(race->getName());
        else if (lang == LANG_UA && !race->getMaleNameUa().empty())
            result.push_back(race->getMaleNameUa().ruscase('1'));
        else
            result.push_back(race->getMaleName().ruscase('1'));
    }

    for (auto i: religion->patronsClasses.toArray())
        result.push_back(professionManager->find(i)->getNameFor(ch, Grammar::Case('1')));

    for (auto i: religion->patronsClans.toArray())
        result.push_back(fmt(ch, _("клан %1$s"), clanManager->find(i)->getNameFor(lang).ruscase('2').c_str()));

    return result.join(", ");
}

// The website and the public help MCP dump what a fresh level-1 character sees,
// so a hidden god's article stays out of both with no exporter of its own.
bool ReligionHelp::visible( Character *ch ) const
{
    if (!HelpArticle::visible(ch))
        return false;

    if (!religion || !religion->flags.isSet(RELIG_HIDDEN))
        return true;

    return ch->is_immortal() || religion->knownBy(ch);
}

void ReligionHelp::getRawText( Character *ch, ostringstream &in ) const
{
    // One name, the reader's own. Drops the always-English shortDescr in parens:
    // it only added a second alphabet, and for an English reader getNameFor(ch)
    // already returns shortDescr, so the header printed the name twice. Every form
    // getNameFor can return is a registered keyword (see setReligion), so the shown
    // name still round-trips to this article.
    in << l(ch, "Религия") << " {C" << religion->getNameFor(ch).ruscase('1') << "{x "
       << "%PAUSE% " << web_edit_button(ch, "reledit", religion->getName()) << "%RESUME%" << endl;

    // Whether you may take it is the one fact the article states about the
    // religion rather than about its god; it used to trail off the header line
    // as a comma clause. Nobody but a playing character has an answer.
    // %PAUSE%d like every other metadata block -- the help formatter reads a
    // bare `*` as its bold marker and would swallow the bullet.
    if (ch && ch->desc)
        in << "%PAUSE%"
           << help_meta_line(l(ch, "Доступ"),
                             religion->available(ch)
                                 ? DLString("{g") + l(ch, "открыт") + "{x"
                                 : DLString("{r") + l(ch, "закрыт") + "{x")
           << "%RESUME%" << endl;

    // Facts about the god, the same for every reader, so the website shows them too.
    DLString paths = religion_paths_line(religion.getPointer(), ch);
    if (!paths.empty())
        in << "%PAUSE%" << help_meta_line(l(ch, "Пути"), paths) << "%RESUME%" << endl;

    DLString patrons = religion_patrons_line(religion.getPointer(), ch);
    if (!patrons.empty())
        in << "%PAUSE%" << help_meta_line(l(ch, "Подопечные"), patrons) << "%RESUME%" << endl;

    in << endl << text.getForLang(Player::displayLang(ch));
}

/*----------------------------------------------------------------------
 * DefaultReligion 
 *---------------------------------------------------------------------*/
DefaultReligion::DefaultReligion( )
                : align( 0, &align_flags ),
                  ethos( 0, &ethos_flags ),
                  races( raceManager ),
                  classes( professionManager ),
                  sex( SEX_MALE, &sex_table ),
                  followerSex( SEX_EITHER, &sex_table ),
                  flags( 0, &religion_flags ),
                  minstat(&stat_table), maxstat(&stat_table),
                  clans(clanManager),
                  patronsRaces(raceManager),
                  patronsClasses(professionManager),
                  patronsClans(clanManager)

{
}


const DLString & DefaultReligion::getName( ) const
{
    return Religion::getName( );
}

void DefaultReligion::setName( const DLString &name ) 
{
    this->name = name;
}

bool DefaultReligion::isValid( ) const
{
    return true;
}

bool DefaultReligion::available( Character *ch ) const
{
    return reasonWhy(ch).empty();
}

bool DefaultReligion::knownBy(Character *ch) const
{
    // Followers keep their god even without the attribute: marks and patron
    // checks call available() on them.
    if (ch->getReligion() == *this)
        return true;

    return !ch->is_npc() && ch->getPC()->getAttributes().isAvailable("knows_" + getName());
}

DLString DefaultReligion::reasonWhy(Character *ch) const
{
    static const DLString OK = DLString::emptyString;

    if (flags.isSet(RELIG_SYSTEM))
        return "hidden";

    if (flags.isSet(RELIG_HIDDEN) && !knownBy(ch))
        return "hidden";

    if (!clans.empty() && !clans.isSet(ch->getClan()))
        return "clan";

    if (!minstat.empty()) 
        for (int i = 0; i < stat_table.size; i++)
            if (ch->getCurrStat(i) < minstat[i])
                return "minstat";
    
    if (!maxstat.empty())
        for (int i = 0; i < stat_table.size; i++)
            if (maxstat[i] > 0 && ch->getCurrStat(i) > maxstat[i])
                return "maxstat";

    if (minage > 0 && !ch->is_npc() && ch->getPC()->age.getYears() < minage)
        return "too_young";
    
    if (maxage > 0 && !ch->is_npc() && ch->getPC()->age.getYears() > maxage)
        return "too_old";

    if (ethos.getValue() > 0 && !ethos.isSetBitNumber(ch->ethos))
        return "ethos";

    if (align.getValue() > 0 && !align.isSetBitNumber(ALIGNMENT(ch)))
        return "align";

    if (followerSex.getValue() != SEX_EITHER && ch->getSex() != followerSex.getValue())
        return "sex";

    if (races.empty() && classes.empty())
        return OK;
        
    bool myRace = races.isSet(ch->getRace());
    bool myClass = classes.isSet(ch->getProfession());

    // Allow "thief OR kender" restriction if both race and class are set in religion profile.
    if (!races.empty() && !classes.empty()) {
        if (myRace || myClass)
            return OK;
        else if (!myRace)
            return "race";
        else
            return "class";
    }

    // Allow "vampire only" restriction if race is not set.
    if (races.empty())
        return myClass ? OK : "class";
    else
        return myRace ? OK : "race";
}

const DLString &DefaultReligion::getRussianName( ) const
{
    return nameRus;
}
const DLString &DefaultReligion::getNameUa( ) const
{
    return nameUa;
}

const DLString& DefaultReligion::getNameFor( Character *looker ) const
{
    lang_t lang = looker ? Player::displayLang( looker ) : LANG_EN;

    // Worshipper-gendered title (only the atheist 'none' religion uses these).
    // Prefer the UA female form for a UA viewer, otherwise the RU female form.
    // Applies regardless of language, matching the legacy behavior.
    if (looker && looker->getSex( ) == SEX_FEMALE) {
        if (lang == LANG_UA && !nameUaFemale.empty( ))
            return nameUaFemale;
        if (!nameRusFemale.empty( ))
            return nameRusFemale;
    }

    return getNameFor( lang );
}

const DLString& DefaultReligion::getNameFor( lang_t lang ) const
{
    // UA: own name when present, else fall back to the RU name below.
    if (lang == LANG_UA && !nameUa.empty( ))
        return nameUa;

    // RU (and UA fallback) get the declinable russian name; EN gets the latin one.
    if (lang != LANG_EN)
        return nameRus;

    return shortDescr;
}

void DefaultReligion::loaded( )
{
    religionManager->registrate( Pointer( this ) );
    if (help)
        help->setReligion(Pointer(this));
}

void DefaultReligion::unloaded( )
{
    if (help)
        help->unsetReligion();

    religionManager->unregistrate( Pointer( this ) );
}

const DLString & DefaultReligion::getShortDescr( ) const
{
    return shortDescr.getValue( );
}

const DLString & DefaultReligion::getDescription( lang_t lang ) const
{
    return description.getForLang( lang );
}

int DefaultReligion::getSex() const
{
    return sex;
}


bool DefaultReligion::likesSpell(Skill *skill) const
{
    if (likes.skills.isSet(skill))
        return true;
    if (likes.skillGroups.isSetAny(skill->getGroups()))
        return true;
    return false;
}

bool DefaultReligion::likesDrink(const Liquid *liq) const
{
    if (likes.liquids.isSet(liq))    
        return true;
    if (liq->getFlags().isSet(likes.liquidFlags.getValue()))
        return true;
    return false;
}

bool DefaultReligion::likesItem(Object *obj) const
{
    if (likes.items.isSetBitNumber(obj->item_type))
        return true;
    
    return false;
}

bool DefaultReligion::likesBook(Object *obj) const
{
    return likes.books;
}

/**
 * Return true if an item should be ignored totally and not included
 * in any sacrifice cost calculations. Currently supports deities that
 * only prefer stolen items: items that can in theory be stolen need
 * to be marked as such.
 */
bool DefaultReligion::ignoresItem(Object *obj) const
{
    if (!likes.stolen)
        return false;

    switch (obj->item_type) {
    case ITEM_MONEY:
    case ITEM_CORPSE_PC:
    case ITEM_CORPSE_NPC:
        return false;
    }    

    return !likesStolen(obj);
}

bool DefaultReligion::likesStolen(Object *obj) const
{
    if (!likes.stolen)
        return false;

    return obj->getProperty("stolen") != "";
}

GodLikes::GodLikes()
            : skills(skillManager), skillGroups(skillGroupManager),
              items(0, &item_table), liquids(liquidManager),
              liquidFlags(0, &liquid_flags), books(false), stolen(false)
{
}


