#include "subprofession.h"
#include "helpsave.h"
#include "craft_utils.h"
#include "craftattribute.h"
#include "logstream.h"
#include "grammar_entities_impl.h"
#include "pcharacter.h"
#include "player_utils.h"
#include "player_exp.h"
#include "alignment.h"
#include "infonet.h"
#include "messengers.h"
#include "act.h"
#include "wiznet.h"
#include "room.h"
#include "race.h"
#include "merc.h"
#include "dl_strings.h"
#include "def.h"
#include "l10n.h"

static const DLString LABEL_CRAFT = "craft";

/*-------------------------------------------------------------------
 * CraftProfessionHelp 
 *------------------------------------------------------------------*/
const DLString CraftProfessionHelp::TYPE = "CraftProfessionHelp";

void CraftProfessionHelp::save() const
{
    if (prof)
        help_save_owner(this, prof.getPointer());
}

DLString CraftProfessionHelp::getTitle(const DLString &label) const
{
    ostringstream buf;
    
    // Website: right-hand side table of contents
    if (label == "toc") {
        if (prof)
            buf << prof->getRusName().ruscase('1').upperFirstCharacter();
        return buf.str();
    }

    // Website: article title
    if (label == "title") {
        return DLString::emptyString;
    }

    // Default title if not set explicitly.
    if (title.get(RU).empty() && prof)
        return "Профессия {c" + prof->getRusName().ruscase('1') + "{x";    
    
    return HelpArticle::getTitle(label);
}

/**
 * Same title, composed in the viewer's language. See AreaHelp for the why:
 * a composed title used to be Russian for every viewer, "toc" included.
 */
DLString CraftProfessionHelp::getTitle(const DLString &label, lang_t lang) const
{
    if (!prof || !title.get(RU).empty())
        return HelpArticle::getTitle(label, lang);

    if (label == "title")
        return DLString::emptyString;

    DLString name;
    if (lang == LANG_EN)
        name = prof->getName();
    else if (lang == LANG_UA && !prof->getUaName().empty())
        name = prof->getUaName().ruscase('1');
    else
        name = prof->getRusName().ruscase('1');

    if (label == "toc")
        return name.upperFirstCharacter();

    return "{c" + name.upperFirstCharacter() + "{x";
}
    
void CraftProfessionHelp::setProfession( CraftProfession::Pointer prof )
{
    this->prof = prof;
    
    addAutoKeyword( prof->getName( ) );
    addAutoKeyword( prof->getRusName( ).ruscase( '1' ) );
    addAutoKeyword( prof->getMltName( ).ruscase( '1' ) );
    if (!prof->getUaName( ).empty( ))
        addAutoKeyword( prof->getUaName( ).ruscase( '1' ) );
    labels.addTransient(LABEL_CRAFT);

    helpManager->registrate( Pointer( this ) );
}

void CraftProfessionHelp::unsetProfession( )
{
    helpManager->unregistrate( Pointer( this ) );
    prof.clear( );
    keywordsAuto.clear();
    refreshKeywords();
    labels.transient.clear();
    labels.refresh();
}

void CraftProfessionHelp::getRawText( Character *ch, ostringstream &in ) const
{
    lang_t lang = Player::displayLang(ch);

    // Header in the viewer's language. The old code hardcoded
    // "Дополнительная профессия <ru> или <en>" for everyone, leaking Russian
    // into every EN/UA craft-profession help. Name selection mirrors
    // getTitle(label, lang) above; the profession does carry a UA form.
    DLString name;
    if (lang == LANG_EN)
        name = prof->getName( );
    else if (lang == LANG_UA && !prof->getUaName( ).empty( ))
        name = prof->getUaName( ).ruscase( '1' );
    else
        name = prof->getRusName( ).ruscase( '1' );

    DLString label;
    if (lang == LANG_EN)
        label = "Additional profession: ";
    else if (lang == LANG_UA)
        label = "Додаткова професія: ";
    else
        label = "Дополнительная профессия ";

    in << label << "{C" << name << "{x" << endl << endl;

    in << text.getForLang(lang) << endl;
}

/*-------------------------------------------------------------------
 * CraftProfession
 *------------------------------------------------------------------*/
CraftProfession::CraftProfession( )
{
}

CraftProfession::~CraftProfession( )
{
}

void CraftProfession::loaded( )
{
    craftProfessionManager->load( Pointer( this ) );

    if (help)
        help->setProfession( Pointer( this ) );
}

void CraftProfession::unloaded( )
{
    if (help)
        help->unsetProfession( );

    craftProfessionManager->load( Pointer( this ) );
}

DLString CraftProfession::getNameFor( Character *ch, const Grammar::Case &c ) const
{
    if (!ch || Player::displayLang(ch) == LANG_EN)
        return getName( );
    // UA players get the Ukrainian name when it's authored; otherwise fall back
    // to the Russian pad (byte-identical to the previous behaviour).
    if (Player::displayLang(ch) == LANG_UA && !uaName.empty())
        return getUaName( ).ruscase( c );
    return getRusName( ).ruscase( c );
}

int ExperienceCalculator::expPerLevel(int level_) const
{
    throw Exception("not implemented");
}
int ExperienceCalculator::expThisLevel() const
{
    throw Exception("not implemented");
}
int ExperienceCalculator::expToLevel(int level_) const
{
    throw Exception("not implemented");
}
int ExperienceCalculator::totalExp() const
{
    throw Exception("not implemented");
}

struct DefaultExperienceCalculator : public ExperienceCalculator {
    typedef ::Pointer<DefaultExperienceCalculator> Pointer;

    DefaultExperienceCalculator(PCharacter *ch, const CraftProfession *profession) 
    {
        XMLAttributeCraft::Pointer attr = craft_attr(ch);
        level = attr->proficiencyLevel(profession->getName());
        totalExp_ = attr->exp(profession->getName());
        baseExp = profession->getBaseExp();
        maxLevel = profession->getMaxLevel();
        hardFrom = profession->getHardFrom();
        hardStepPct = profession->getHardStepPct();
    }
    
    /**
     * Return total amount of experience you needed to gain from level 1 to reach this particular level.
     * If level is unspecified, current one is assumed.
     */
    virtual int expPerLevel(int level_ = -1) const
    {
        if (level_ < 0)
            level_ = level;
            
        // Summ[x=1..lvl] (base + maxLevel * x)
        // TNL: base + maxLevel * maxLevel * (level + 1)
        int total = baseExp * level_ + maxLevel * maxLevel * level_ * (level_ + 1) / 2;

        // Top levels get progressively harder (Kit 2026-10-15): the step up to
        // level n > hardFrom costs hardStepPct% more for each level past it.
        if (hardFrom > 0 && hardStepPct > 0)
            for (int n = hardFrom + 1; n <= level_; n++)
                total += (baseExp + maxLevel * maxLevel * n) * hardStepPct * (n - hardFrom) / 100;

        return total;
    }

    /**
     * Return total amount of experience you need to gain at your current proficiency
     * level, in order to progress to the next one.
     */
    virtual int expThisLevel() const
    {
        return expPerLevel(level + 1) - expPerLevel(level);
    }

    /**
     * Return how much exp is left to gain to reach next level after this particular one.
     * If level is unspecified, current one is assumed.
     */
    virtual int expToLevel(int level_ = -1) const
    {
        if (level_ < 0)
            level_ = level;

        int totalExpForNextLevel = expPerLevel(level_ + 1);
        return max(0, totalExpForNextLevel - totalExp_);
    }
    
    /**
     * Return total amount of experience gained so far.
     */
    virtual int totalExp() const
    {
        return totalExp_;
    }

protected:
    int level;
    int totalExp_;
    int baseExp;
    int maxLevel;
    int hardFrom;
    int hardStepPct;
};

int CraftProfession::getLevel( PCharacter *ch ) const
{
    return craft_attr(ch)->proficiencyLevel(getName());
}

void CraftProfession::setLevel( PCharacter *ch, int level ) const
{
    XMLAttributeCraft::Pointer attr = craft_attr(ch);
    // Set the new level.
    attr->setProficiencyLevel(getName(), level);

    // Update exp so that remaining tnl is never greater than total exp to next level.
    ExperienceCalculator::Pointer calc = getCalculator(ch);
    int totalForNextLevel = calc->expThisLevel();
    int remainingForNextLevel = calc->expToLevel();
    if (remainingForNextLevel > totalForNextLevel)
        attr->gainExp(getName(), remainingForNextLevel - totalForNextLevel);
}

ExperienceCalculator::Pointer CraftProfession::getCalculator(PCharacter *ch) const
{
    return DefaultExperienceCalculator::Pointer(NEW, ch, this);
}

void CraftProfession::gainExp( PCharacter *ch, int xp ) const
{
    XMLAttributeCraft::Pointer attr = craft_attr(ch);
    int level = attr->proficiencyLevel(getName());

    // A maxed profession has nothing left to learn: no XP, no message.
    if (level >= maxLevel)
        return;

    attr->gainExp(getName(), xp);

    // Profession name pad in the recipient's language so %N declines it for
    // EN/UA players instead of leaking the Russian name. pecho targets ch only.
    const DLString &profName =
        Player::displayLang(ch) == LANG_EN ? getName()
        : (Player::displayLang(ch) == LANG_UA && !uaName.empty()) ? getUaName()
        : getRusName();

    ch->pecho(_("Ты получаешь %1$d очк%1$Iо|а|ов опыта в профессии %2$N2."), xp, profName.c_str());

    ExperienceCalculator::Pointer calc = getCalculator(ch);
 
    while (calc->expToLevel(level) <= 0) {
        level++;
        attr->setProficiencyLevel(getName(), level);
        ch->pecho(_("{CТы достигаешь {Y%1$dго{C уровня мастерства в профессии {Y%2$N2{C!{x"),
                   level, profName.c_str());

        // One name per language: RU reads arg 2, EN arg 3, UA arg 4.
        infonet(ch, 0, _("{CВести: {W%1$#C1 дости%1$#Gгло|г|гла нового уровня в профессии %2$N2.{x"),
                ch, getRusName().c_str(), getName().c_str(),
                (uaName.empty() ? getRusName() : getUaName()).c_str());
        wiznet(WIZ_LEVELS, 0, 0, 
                  "%1$#C1 дости%1$#Gгло|г|гла %2$d уровня в профессии %3$N2!", 
                  ch, level, getRusName().c_str());
        // Discord relay in English; getName() is the profession's English name
        // (%s), so no %N russian-case declension -- that only works for RU.
        send_discord_orb(":tools: " + fmtLang(LANG_EN, _("%1$#C1 reached a new level of mastery as a %2$s."),
                            ch, getName().c_str()));

        // Same character XP as mastering a rating-1 skill (BasicSkill::improve: 2 + 98).
        Player::gainExp(ch, 100);
    }

    ch->updateSkills();
    ch->save();
}

/*-------------------------------------------------------------------
 * CraftProfessionManager
 *------------------------------------------------------------------*/
CraftProfessionManager * craftProfessionManager = 0;

CraftProfessionManager::CraftProfessionManager( )
{
    checkDuplicate( craftProfessionManager );
    craftProfessionManager = this;
}

CraftProfessionManager::~CraftProfessionManager( )
{
    craftProfessionManager = 0;
}

void CraftProfessionManager::load( CraftProfession::Pointer prof )
{
    profs[prof->getName()] = prof;
}

void CraftProfessionManager::unload( CraftProfession::Pointer prof )
{
    Professions::iterator p = profs.find(prof->getName());
    profs.erase(p);
}

CraftProfession::Pointer CraftProfessionManager::get( const DLString &name ) const
{
    Professions::const_iterator p = profs.find(name);
    if (p == profs.end())
        return CraftProfession::Pointer();
    else
        return p->second;
}

CraftProfession::Pointer CraftProfessionManager::lookup( const DLString &arg ) const
{
    Professions::const_iterator p;
    for (p = profs.begin(); p != profs.end(); p++)
        if (is_name(arg.c_str(), p->first.c_str()))
            return p->second;
    return CraftProfession::Pointer();
}

list<CraftProfession::Pointer> CraftProfessionManager::getProfessions() const
{
    list<CraftProfession::Pointer> result;
    Professions::const_iterator p;
    for (p = profs.begin(); p != profs.end(); p++)
        result.push_back(p->second);
    return result;
}

void CraftProfessionManager::initialization( ) 
{
}

void CraftProfessionManager::destruction( ) 
{
}

