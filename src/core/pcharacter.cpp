/* $Id$
 *
 * ruffina, 2004
 */
/***************************************************************************
                          pcharacter.cpp  -  description
                             -------------------
    begin                : Thu May 3 2001
    copyright            : (C) 2001 by Igor S. Petrenko
    email                : nofate@europe.com
 ***************************************************************************/

#include <fstream>

#include "class.h"
#include "logstream.h"
#include "string_utils.h"
#include "grammar_entities_impl.h"
#include "ru_pronouns.h"

#include "skill.h"
#include "skillmanager.h"
#include "skillreference.h"
#include "skillgroup.h"
#include "clanreference.h"

#include "pcharacter.h"
#include "profession.h"
#include "npcharacter.h"
#include "pcharactermemory.h"
#include "xmlstring.h"
#include "pcrace.h"
#include "affect.h"
#include "object.h"
#include "room.h"
#include "desire.h"

#include "dreamland.h"
#include "merc.h"

#include "def.h"

CLAN(none);
PROF(none);
HOMETOWN(none);


/**************************************************************************
 * PlayerAge 
 **************************************************************************/
const int PlayerAge::BASE_AGE = 17;
const int PlayerAge::HOURS_PER_YEAR = 20;

PlayerAge::PlayerAge( )
{
    clear( );
}

void PlayerAge::clear( )
{
    logon = dreamland->getCurrentTime( );
    true_played = played = 0;
}

Date PlayerAge::getLogon( ) const
{
    return Date( logon );
}

void PlayerAge::setLogon( time_t l )
{
    logon = l;
}

void PlayerAge::setTruePlayed( int t )
{
    played = true_played = t;
}

void PlayerAge::modifyYears( int mod )
{
    played += mod * HOURS_PER_YEAR * Date::SECOND_IN_HOUR;
}

int PlayerAge::getTime( ) const
{
    // An APPLY_AGE item can drive displayed play-time negative (age below the
    // base 17). Clamp the display; 'played' itself stays intact so removing the
    // item restores the real value. getTrueTime() is deliberately unclamped --
    // it feeds exp/level/remort and is never touched by APPLY_AGE.
    int t = played + (int)(dreamland->getCurrentTime( ) - logon);
    return t < 0 ? 0 : t;
}

int PlayerAge::getTrueTime( ) const
{
    return true_played + (int)(dreamland->getCurrentTime( ) - logon);
}

int PlayerAge::getYears( ) const
{
    return BASE_AGE + getHours( ) / HOURS_PER_YEAR;
}

int PlayerAge::getTrueYears( ) const
{
    return BASE_AGE + getTrueHours( ) / HOURS_PER_YEAR;
}

int PlayerAge::getHours( ) const
{
    return getTime( ) / Date::SECOND_IN_HOUR;
}

int PlayerAge::getTrueHours( ) const
{
    return getTrueTime( ) / Date::SECOND_IN_HOUR;
}

/**************************************************************************
 * XMLPlayerAge 
 **************************************************************************/
bool XMLPlayerAge::toXML( XMLNode::Pointer &parent ) const
{
    return XMLInteger( getTrueTime( ) ).toXML( parent );
}

void XMLPlayerAge::fromXML( const XMLNode::Pointer &parent ) 
{
    XMLInteger t;

    t.fromXML( parent );
    setTruePlayed( t );
}

/**************************************************************************
 * CachedNoun 
 **************************************************************************/
void CachedNoun::clear( )
{
    name.clear( );
    vampire.clear( );
    vampire2.clear( );
    immortal.clear( );
    pretitle.clear( );
    allForms.clear();
}

void CachedNoun::updateVampire( PCharacter *ch, lang_t lang )
{
    static map<lang_t, DLString> defaultNames = {
        {LANG_EN, "Child of the Night"},
        {LANG_RU, "Создани|е|я|ю|е|ем|и ночи"},
        {LANG_UA, "Створінн|я|я|ю|я|ям|і ночі"}
    };
    DLString form;
    MultiGender mg;

    if (!ch->getProfession( )->formNoun( ch, lang, form, mg )) {
        form = defaultNames[lang];
        /* "Создание ночи" is a neuter noun: verbs agree with it, not with the
           hidden char ("Создание ночи улетело"). EN keeps the char's gender. */
        mg = (lang == LANG_EN) ? MultiGender( ch->getSex( ), Number::SINGULAR )
                               : MultiGender( MultiGender::NEUTER );
    }

    /* as visible to non-vampires */
    DLString full = "{D" + form + "{x";
    /* as visible to immortals */
    DLString full2 = full + " [" + name[lang]->getFullForm( ) + "]";

    if (vampire.find( lang ) == vampire.end( ))
        vampire[lang] = InflectedString::Pointer( NEW, full, mg );
    else {
        if (vampire[lang]->getFullForm( ) != full)
            vampire[lang]->setFullForm( full );
        vampire[lang]->setGender( mg );
    }

    if (vampire2.find( lang ) == vampire2.end( ))
        vampire2[lang] = InflectedString::Pointer( NEW, full2, mg );
    else {
        if (vampire2[lang]->getFullForm( ) != full2)
            vampire2[lang]->setFullForm( full2 );
        vampire2[lang]->setGender( mg );
    }
}

void CachedNoun::update( PCharacter *ch )
{
    // TODO externalise translations
    map<lang_t, DLString> immortalNames = {
        {LANG_EN, "{CImmortal{x"},
        {LANG_RU, "{CБожеств|о{x|а{x|у{x|о{x|ом{x|е{x"},
        {LANG_UA, "{CБожеств|о{x|а{x|у{x|о{x|ом{x|і{x"}        
    };
    MultiGender mg( ch->getSex( ), Number::SINGULAR );

    /* plain english name: the player's own English form if they set one (T8
       editor), otherwise romanise the login so a Cyrillic name doesn't leak to
       English viewers. A Latin login romanises to itself (byte-identical). */
    DLString ename = ch->getEnglishName( );
    if (ename.empty( ))
        ename = String::translitToLatin( ch->getName( ) );

    if (name.find(LANG_EN) == name.end())
        name[LANG_EN] = InflectedString::Pointer( NEW, ename, mg );
    else {
        name[LANG_EN]->setFullForm( ename );
        name[LANG_EN]->setGender( mg );
    }

    /* russian name if set. defaults to english */
    DLString rname = ch->getRussianName( ).getFullForm( );
    if (rname.empty( ))
        rname = ch->getName( );
    
    if (name.find(LANG_RU) == name.end())
        name[LANG_RU] = InflectedString::Pointer( NEW, rname, mg );
    else {
        name[LANG_RU]->setFullForm( rname );
        name[LANG_RU]->setGender( mg );
    }

    /* UA name: the player's own declinable Ukrainian form if they set one (T8
       editor), otherwise fall back to the Russian form. */
    DLString uaname = ch->getUkrainianName( ).getFullForm( );
    if (uaname.empty( ))
        uaname = rname;
    if (name.find(LANG_UA) == name.end())
        name[LANG_UA] = InflectedString::Pointer( NEW, uaname, mg );
    else {
        name[LANG_UA]->setFullForm( uaname );
        name[LANG_UA]->setGender( mg );
    }

    for (int l = LANG_MIN; l < LANG_MAX; l++) {
        lang_t lang = (lang_t)l;
        /* "Божество" is a neuter noun: verbs agree with it, not with the
           hidden char. EN keeps the char's gender. */
        MultiGender nounMg = (lang == LANG_EN) ? mg : MultiGender( MultiGender::NEUTER );

        updateVampire( ch, lang );
        
        /* immortals under wizinvis */
        if (immortal.find(lang) == immortal.end()) {
            immortal[lang] = InflectedString::Pointer( NEW, immortalNames[lang], nounMg );
        }
        else {
            immortal[lang]->setGender( nounMg );
        }
    }

    /* names with pretitles: colour for the old remort purchase (kept forever)
       or a pretitle saved while the account supported the game on Ko-fi */
    bool colored = ch->getRemorts( ).pretitle
                   || ch->getAttributes( ).isAvailable( "pretitle_color" );
    map<lang_t, DLString> pretitles;

    pretitles[LANG_EN] = colored ? ch->getPretitle() : ch->getPretitle().colourStrip();
    pretitles[LANG_RU] = colored ? ch->getRussianPretitle() : ch->getRussianPretitle().colourStrip();
    pretitles[LANG_RU] = pretitles[LANG_RU].empty() ? pretitles[LANG_EN] : pretitles[LANG_RU];
    // TODO add a way to set UA pretitle, get rid of separate getPretitle, getRusPretitle calls
    pretitles[LANG_UA] = pretitles[LANG_RU];

    for (int l = LANG_MIN; l < LANG_MAX; l++) {
        lang_t lang = (lang_t)l;
        DLString nameAndPretitle;

        if (pretitles[lang].empty())
            nameAndPretitle = name[lang]->getFullForm();
        else
            nameAndPretitle = pretitles[lang] + " " + name[lang]->getFullForm();

        if (pretitle.find(lang) == pretitle.end()) 
            pretitle[lang] = InflectedString::Pointer( NEW, nameAndPretitle, mg );
        else {
            pretitle[lang]->setFullForm(nameAndPretitle);
            pretitle[lang]->setGender(mg);
        }
    }

    /* set form with all cases */
    StringList forms;

    for (int l = LANG_MIN; l < LANG_MAX; l++) {
        lang_t lang = (lang_t)l;
        DLString allCases = name[lang]->decline('7');
        if (!allCases.empty())
            forms.push_back(allCases);
    }

    allForms = forms.join(" ");
}

/**************************************************************************
 * PCharacter 
 **************************************************************************/

PCharacter::PCharacter( )
        :       desires( desireManager ),
                mod_skills(skillManager),
                mod_skill_groups(skillGroupManager),
                mod_level_skills(skillManager),
                mod_level_groups(skillGroupManager),
                config( 0, &config_flags )
{
    init( );
}

PCharacter::~PCharacter( )
{
}

/**************************************************************************
 * recycle
 **************************************************************************/
void PCharacter::init( )
{
    Character::init( );

    name = "";
    password = "";
    lastAccessTime.setTime( 0 );
    lastAccessHost = "";
    created.setValue( 0 );
    petition.assign( clan_none );
    clanLevel = 0;
    hometown.assign( home_none );
    profession.assign( prof_none );

    attributes.clear( );
    remorts.clear( );
    trust = 0;
    russianName.setFullForm( DLString::emptyString );
    cachedNoun.clear( );

    title.setValue( "" );
    pretitle.setValue( "" );
    russianPretitle.setValue( "" );
    description.clearValues();
    skills.clear( );
    bonuses.clear();
    security = 0;

    desires.clear( );        
    for (int i = 0; i < desireManager->size( ); i++)
        desireManager->find( i )->reset( this );
    
    bamfin.setValue( "" );
    bamfout.setValue( "" );
    wiznet = 0;
    
    age.clear( );

    last_death_time = 0;
    ghost_time = 0;
    PK_time_v = 0;
    PK_time_sk = 0;
    PK_time_t = 0;
    PK_flag = 0;
    death = 0;
    anti_killed = 0;
    has_killed = 0;

    perm_hit = max_hit;
    perm_mana = max_mana;
    perm_move = max_move;

    practice = 0;
    train = 0;
    loyalty = 0;
    mod_skills.clear();
    mod_skill_groups.clear();
    mod_skill_all = 0;
    mod_level_all = 0;
    mod_level_spell = 0;
    accountHours = 0;
    accountHoursAt = 0;
    mod_level_skills.clear();
    mod_level_groups.clear();

    bank_s = 0;
    bank_g = 0;

    questpoints = 0;

    pet = 0;
    guarding = 0;
    guarded_by = 0;
    shadow = -1;

    config = 0;
    confirm_delete = false;

    switchedTo = 0;

    start_room = 0;
}

/**************************************************************************
 * gate to pc/npc info 
 **************************************************************************/
PCharacter *PCharacter::getPC()
{
    return this;
}

NPCharacter *PCharacter::getNPC()
{
    return 0;
}

const PCharacter *PCharacter::getPC() const
{
    return this;
}

const NPCharacter *PCharacter::getNPC() const
{
    return 0;
}

bool PCharacter::is_npc( ) const
{
    return false;
}


Character *PCharacter::body()
{
    if (switchedTo)
        return switchedTo;
    else
        return this;
}


/**************************************************************************
 * pc memory update 
 **************************************************************************/
PCharacterMemory* PCharacter::getMemory( )
{
        PCharacterMemory* mem = dallocate( PCharacterMemory );
        mem->setName( getName( ) );
        mem->setPassword( getPassword( ) );
        mem->setLastAccessTime( getLastAccessTime( ) );
        mem->setLastAccessHost( getLastAccessHost( ) );
        mem->setLevel( getLevel( ) );
        mem->setTrust( getTrust( ) );
        mem->setSecurity( getSecurity( ) );
        mem->setQuestPoints(getQuestPoints());
        mem->setClan( getClan( ) );
        mem->setPetition( getPetition( ) );
        mem->setProfession( getProfession( ) );
        mem->setRace( getRace( ) );
        mem->setClanLevel( getClanLevel( ) );
        mem->setSex( getSex( ) );
        mem->setEthos(getEthos());
        mem->setAlignment(getAlignment());
        mem->setHometown( getHometown( ) );
        mem->setAttributes( getAttributes( ) );
        mem->setRemorts( getRemorts( ) );
        mem->setRussianName( getRussianName( ).getFullForm( ) );
        mem->setEnglishName( getEnglishName( ) );
        mem->setUkrainianName( getUkrainianName( ).getFullForm( ) );
        mem->setBaseLang( getBaseLang( ) );
        mem->setReligion( getReligion( ) );
        mem->setDescription(getDescription());
        mem->setPretitle(getPretitle());
        mem->setRussianPretitle(getRussianPretitle());
        mem->setTitle(getTitle());
        mem->setSkills(getSkills());
        mem->setBonuses(getBonuses());
        mem->setStartRoom(getStartRoom());
        mem->setLoyalty(getLoyalty());
        mem->setCreated(getCreated());
        mem->setPlayedHours(getPlayedHours());

        return mem;
}

void PCharacter::setMemory( PCharacterMemory* pcm )
{
        setName( pcm->getName( ) );
        setPassword( pcm->getPassword( ) );
        setLastAccessTime( pcm->getLastAccessTime( ) );
        setLastAccessHost( pcm->getLastAccessHost( ) );
        setLevel( pcm->getLevel( ) );
        setTrust( pcm->getTrust( ) );
        setSecurity( pcm->getSecurity( ) );
        setQuestPoints(pcm->getQuestPoints());
        setClan( pcm->getClan( ) );
        setPetition( pcm->getPetition( ) );
        setProfession( pcm->getProfession( ) );
        setRace( pcm->getRace( ) );
        setClanLevel( pcm->getClanLevel( ) );
        setSex( pcm->getSex( ) );
        setEthos(pcm->getEthos());
        setAlignment(pcm->getAlignment());
        setHometown( pcm->getHometown( ) );
        setAttributes( pcm->getAttributes( ) );
        setRemorts( pcm->getRemorts( ) );
        setRussianName( pcm->getRussianName( ).getFullForm( ) );
        setEnglishName( pcm->getEnglishName( ) );
        setUkrainianName( pcm->getUkrainianName( ).getFullForm( ) );
        // setBaseLang is set-once, so this restores a value only when the target
        // has none -- it can never overwrite the registration language that
        // load() just read from the pfile.
        setBaseLang( pcm->getBaseLang( ) );
        setReligion( pcm->getReligion( ) );
        setDescription(pcm->getDescription());
        setPretitle(pcm->getPretitle());
        setRussianPretitle(pcm->getRussianPretitle());
        setTitle(pcm->getTitle());
        setSkills(pcm->getSkills());
        setBonuses(pcm->getBonuses());
        setStartRoom(pcm->getStartRoom());
        setLoyalty(pcm->getLoyalty());
}

/**************************************************************************
 * xml container 
 **************************************************************************/
bool PCharacter::nodeFromXML( const XMLNode::Pointer& child )
{
    if (!XMLVariableContainer::nodeFromXML( child )) 
        LogStream::sendWarning( ) 
            << getName( ) << "::ignoring unhandled node " << child->getName( ) << endl;
    
    return true;
}

/**************************************************************************
 * set-get methods inherited from PCMemoryInterface
 **************************************************************************/
const DLString& PCharacter::getName( ) const 
{
    return name.getValue( );
}

void PCharacter::setName( const DLString& name ) 
{
    this->name.setValue( name );
    updateCachedNoun( );
}

const char * PCharacter::getNameC( ) const
{
    return name.c_str();
}

short PCharacter::getSex( ) const 
{
    return sex.getValue( );
}

void PCharacter::setSex( short sex ) 
{
    this->sex.setValue( sex );
    updateCachedNoun( );
}

bool PCharacter::isOnline( ) const
{
    return true;
}

const DLString& PCharacter::getPassword( ) const 
{
    return password.getValue( );
}
void PCharacter::setPassword( const DLString &passwd) 
{
    this->password.setValue( passwd );
}
const Date& PCharacter::getLastAccessTime( ) const 
{
    return lastAccessTime;
}
void PCharacter::setLastAccessTime( const Date& lastAccessTime ) 
{
    this->lastAccessTime = lastAccessTime;
}
const DLString& PCharacter::getLastAccessHost( ) const 
{
    return lastAccessHost.getValue( );
}
void PCharacter::setLastAccessHost( const DLString& lastAccessHost ) 
{
    this->lastAccessHost.setValue( lastAccessHost );
}
void PCharacter::setLastAccessTime( )
{
    lastAccessTime = Date::newInstance( );
}
short PCharacter::getLevel( ) const 
{
    return getRealLevel( );
}
int PCharacter::getTrust( ) const 
{
    return trust.getValue( );
}
void PCharacter::setTrust( int trust ) 
{
    this->trust = trust;
}
int PCharacter::getSecurity( ) const 
{
    return security.getValue( );
}
void PCharacter::setSecurity( int security ) 
{
    this->security = security;
}
int PCharacter::getQuestPoints( ) const 
{
        return questpoints;
}
void PCharacter::setQuestPoints( int questpoints ) 
{
        this->questpoints = questpoints;
}
int PCharacter::addQuestPoints(int delta)
{
    this->questpoints += delta;
    return this->questpoints;
}
ClanReference &PCharacter::getPetition( ) 
{
    return petition;
}
void PCharacter::setPetition( const ClanReference & petition ) 
{
    this->petition.assign( petition );
}
ClanReference & PCharacter::getClan( ) 
{
    return Character::getClan( );
}
void PCharacter::setClan( const ClanReference & clan ) 
{
    this->clan.assign( clan );
}
HometownReference &PCharacter::getHometown( ) 
{
    return hometown;
}
void PCharacter::setHometown( const HometownReference & hometown ) 
{
    this->hometown.assign( hometown );
}

short PCharacter::getClanLevel( ) const 
{
    return clanLevel.getValue( );
}
void PCharacter::setClanLevel( short clanLevel ) 
{
    this->clanLevel.setValue( clanLevel );
}
XMLAttributes& PCharacter::getAttributes( ) 
{
    return attributes;
}
const XMLAttributes& PCharacter::getAttributes( ) const 
{
    return attributes;
}
void PCharacter::setAttributes( const XMLAttributes& attributes ) 
{
    this->attributes = attributes;
}
Remorts& PCharacter::getRemorts( ) 
{
    return remorts;
}
const Remorts& PCharacter::getRemorts( ) const 
{
    return remorts;
}
void PCharacter::setRemorts( const Remorts& remorts )  
{
    this->remorts = remorts;
}
const InflectedString& PCharacter::getRussianName( ) const 
{
    return russianName;
}
void PCharacter::setRussianName( const DLString& name )
{
    russianName.setFullForm( name );
    updateCachedNoun( );
}
const DLString& PCharacter::getEnglishName( ) const
{
    return englishName.getValue( );
}
void PCharacter::setEnglishName( const DLString& name )
{
    englishName.setValue( name );
    updateCachedNoun( );
}
const InflectedString& PCharacter::getUkrainianName( ) const
{
    return ukrainianName;
}
void PCharacter::setUkrainianName( const DLString& name )
{
    ukrainianName.setFullForm( name );
    updateCachedNoun( );
}
lang_t PCharacter::getBaseLang( ) const
{
    int v = baseLang.getValue( );
    if (v >= 1 && v <= LANG_MAX)
        return (lang_t)(v - 1);
    // Pre-#3 characters have no stored value: infer from the login's script
    // (Cyrillic => Russian, Latin => English).
    return String::hasCyrillic( getName( ) ) ? LANG_RU : LANG_EN;
}
void PCharacter::setBaseLang( lang_t lang )
{
    // Set once, at registration; ignore later calls (a returning player
    // re-picking a display language) and out-of-range values.
    if (baseLang.getValue( ) == 0 && lang >= LANG_MIN && lang < LANG_MAX)
        baseLang.setValue( (int)lang + 1 );
}
void PCharacter::clearNameForms( )
{
    // Direct field resets: bypass setBaseLang's set-once guard, and clear the
    // name forms that fromXML leaves untouched when the element is absent.
    englishName.setValue( DLString::emptyString );
    ukrainianName.setFullForm( DLString::emptyString );
    baseLang.setValue( 0 );
    updateCachedNoun( );
}
int PCharacter::getStartRoom() const
{
    return start_room;
}
void PCharacter::setStartRoom(int vnum)
{
    this->start_room = vnum;        
}
int PCharacter::getLoyalty() const
{
    return loyalty;
}
void PCharacter::setLoyalty(int value)
{
    this->loyalty = value;        
}

void PCharacter::setDescription( const DLString& d, lang_t lang )
{
    description[lang] = d;
}
const DLString & PCharacter::getDescription( lang_t lang ) const
{
    return description.get(lang);
}
const XMLMultiString & PCharacter::getDescription( ) const
{
    return description;
}
void PCharacter::setDescription( const XMLMultiString &description )
{
    this->description = description;
} 

const DLString& PCharacter::getPretitle( ) const 
{
    return pretitle.getValue( );
}
void PCharacter::setPretitle( const DLString& pretitle ) 
{
    this->pretitle.setValue( pretitle );
    updateCachedNoun( );
}
const DLString& PCharacter::getRussianPretitle( ) const 
{
    return russianPretitle.getValue( );
}
void PCharacter::setRussianPretitle( const DLString& pretitle ) 
{
    this->russianPretitle.setValue( pretitle );
    updateCachedNoun( );
}
void PCharacter::setTitle( const DLString &title )
{
    this->title = title;
}

const DLString & PCharacter::getTitle( ) const 
{
    return title.getValue( );
}


/*****************************************************************************
 * name and sex formatting
 *****************************************************************************/
using namespace Grammar;

// Mirror plug-ins/system Player::displayLang WITHOUT depending on libsystem: the
// launcher links only the core libs, so core cannot reference Player:: or the
// plugin-side XMLStringAttribute type. We read the same 'lang' attribute through
// its core XMLStringVariable base. An explicit 'config lang' (ua/ru/en) wins;
// otherwise fall back to LANG_DEFAULT (players who predate 'config lang' are
// seeded from the retired 'rucommands' flag on load, see PCharacterManager::load).
// Keep in sync with Player::lang / Player::displayLang. Prototype in l10n/lang.h
// so Object::toNoun shares this exact resolution (not static -- exported).
// Forced render language: when >= 0, viewerLang() returns it for every viewer,
// so fmtLang() can render a whole message (format + declined names) in a fixed
// language for a recipient-less sink. Set/cleared only by ForcedViewerLang
// around a synchronous render; single-threaded game loop makes the static safe.
static int forcedViewerLang = -1;

ForcedViewerLang::ForcedViewerLang( lang_t lang )
        : prev( forcedViewerLang )
{
    forcedViewerLang = lang;
}

ForcedViewerLang::~ForcedViewerLang( )
{
    forcedViewerLang = prev;
}

lang_t viewerLang( const Character *wch )
{
    if (forcedViewerLang >= 0)
        return (lang_t)forcedViewerLang;

    if (!wch)
        return LANG_DEFAULT;

    if (wch->is_npc( )) {
        if (wch->getNPC( )->switchedFrom)
            return viewerLang( wch->getNPC( )->switchedFrom );
        // A charmed pet's only reader is its PC master: what is rendered for
        // it is dropped or relayed to the master (echoMaster, echo_master,
        // order refusals), so render it in the master's language.
        if (IS_AFFECTED( wch, AFF_CHARM ) && wch->master && !wch->master->is_npc( ))
            return viewerLang( wch->master );
        return LANG_DEFAULT;
    }

    auto langAttr = const_cast<Character *>( wch )->getPC( )
                        ->getAttributes( ).findAttr<XMLStringVariable>( "lang" );
    if (langAttr && !langAttr->getValue( ).empty( )) {
        const DLString &v = langAttr->getValue( );
        if (v == "ua") return LANG_UA;
        if (v == "ru") return LANG_RU;
        if (v == "en") return LANG_EN;
    }

    return LANG_DEFAULT;
}

Noun::Pointer PCharacter::toNoun( const DLObject *forWhom, int flags ) const
{
    const Character *wch = dynamic_cast<const Character *>(forWhom);
    // Render in the viewer's own display language (EN/RU/UA). CachedNoun::update
    // populates every name/pretitle map for all languages, so the find(lang)
    // lookups below are always safe.
    lang_t lang = viewerLang( wch );
    PlayerConfig cfg = wch ? wch->getConfig( ) : PlayerConfig();
    
    if (IS_SET(flags, FMT_DOPPEL))
        return getDoppel( wch )->toNoun( wch, REMOVE_BIT(flags, FMT_DOPPEL) );

    if (IS_SET(flags, FMT_INVIS) && wch) {
        if (!wch->can_see( this )) {
            if (is_immortal( ))
                return cachedNoun.immortal.find(lang)->second;
            else
                return getSomebody( lang );
        }
                
        if (is_vampire( ) && !wch->is_vampire( )) {
            cachedNoun.updateVampire( const_cast<PCharacter *>( this ), lang );

            if (cfg.holy) 
                return cachedNoun.vampire2.find(lang)->second;
            else
                return cachedNoun.vampire.find(lang)->second;
        }
    }
    
    if (IS_SET(flags, FMT_PRETITLE)) {
        return cachedNoun.pretitle.find(lang)->second;
    }
    
    return cachedNoun.name.find(lang)->second;
}

void PCharacter::updateCachedNoun( )
{
    cachedNoun.update( this );
}

const DLString &PCharacter::getNameP( char gram_case ) const
{
    // TODO special name for the case
    if (gram_case == '7')
        return cachedNoun.allForms;
    else
        return cachedNoun.name.find(LANG_DEFAULT)->second->decline(gram_case);
}

const DLString &PCharacter::getNameP( char gram_case, lang_t lang ) const
{
    if (gram_case == '7')
        return cachedNoun.allForms;

    // Player names carry a per-language cached noun; fall back to the default
    // language when the requested one isn't present.
    auto i = cachedNoun.name.find(lang);
    if (i == cachedNoun.name.end())
        i = cachedNoun.name.find(LANG_DEFAULT);
    if (i == cachedNoun.name.end())
        return getNameP(gram_case);

    return i->second->decline(gram_case);
}

/**************************************************************************
 *  pc skills 
 **************************************************************************/
PCSkillData & PCharacter::getSkillData( int sn )
{
    return skills.get( sn );
}

PCSkills & PCharacter::getSkills( )
{
    return skills;
}

void PCharacter::setSkills(const PCSkills &skills)
{
    this->skills = skills;        
}

PCBonuses & PCharacter::getBonuses()
{
    return bonuses;
}

void PCharacter::setBonuses(const PCBonuses &bonuses)
{
    this->bonuses = bonuses;        
}


/**************************************************************************
 *  visibility of things 
 **************************************************************************/
bool PCharacter::canSeeProfession( PCharacter *victim ) 
{
    if (is_immortal( ))
        return true;
    
    if (this == victim)
        return true;
    
    if (getClan( ) != clan_none 
        && getClan( ) == victim->getClan( )
        && !getClan( )->isDispersed( ))
        return true;

    return false;
}

bool PCharacter::canSeeLevel( PCharacter *victim ) 
{
    if (victim->getCurrStat( STAT_CHA ) < 18)
        return true;

    return canSeeProfession( victim );
}


/*************************************************************************
 * experience calculations
 *************************************************************************/
int PCharacter::getExpToLevel( ) 
{
    return getExpPerLevel( getLevel( ) + 1 ) - exp;
}
int PCharacter::getBaseExp( ) 
{
    int base;
    
    base = 1000;
    base += getRace( )->getPC( )->getPoints( );
    base += getProfession( )->getPoints( );
    base = base * getRace( )->getPC( )->getClasses( )[getProfession( )] / 100;

    return base;
}
int PCharacter::getExpPerLevel( int lvl, int remort ) 
{
    int base = getBaseExp( );
    
    if (lvl < 0)
        lvl = getLevel( );

    if (remort < 0)
        remort = remorts.size( );

    // Summ[x=1..lvl] (base + 6 * remort * x)
    return lvl * base + 6 * remort * lvl * (lvl + 1) / 2;
}


/**************************************************************************
 * trust and immortality 
 **************************************************************************/
bool PCharacter::isCoder( ) const
{
    return attributes.isAvailable( "coder" );
}

int PCharacter::get_trust( ) const
{
    if (getAttributes( ).isAvailable( "coder" ))
        return 0xFFFF;
    
    if (getTrust( ) != 0)
        return getTrust( );

    return getLevel( );
}
bool PCharacter::is_immortal( ) const
{
    return get_trust() >= LEVEL_IMMORTAL;
}

/****************************************************************************
 * methods for character stats retrieving
 ***************************************************************************/
int PCharacter::getCurrStat( int stat ) 
{
    return URANGE( MIN_STAT, 
                   perm_stat[stat] + mod_stat[stat], 
                   getMaxStat( stat ) );
}

int PCharacter::getMaxStat( int i ) 
{
    if (getRealLevel( ) > LEVEL_IMMORTAL)
        return MAX_STAT;

    int remortBonus = min( remorts.stats[i].getValue( ), getRemortStatCap( ) );

    return URANGE( MIN_STAT, getMaxTrain( i ) + remortBonus, MAX_STAT );
}

int PCharacter::getRemortStatCap( )
{
    return getRace( )->getName( ) == "human" ? REMORT_STAT_BONUS_HUMAN : REMORT_STAT_BONUS;
}

int PCharacter::getMaxTrain( int i ) 
{
    if (getRealLevel( ) > LEVEL_IMMORTAL)
        return MAX_STAT;
    else
        return min(MAX_STAT, BASE_STAT
                                + getRace( )->getStats( )[i]
                                + getProfession( )->getStat( i ));
}

/**************************************************************************
 * misc 
 **************************************************************************/
bool PCharacter::is_vampire( ) const
{
    return IS_SET(act, PLR_VAMPIRE);
}
bool PCharacter::is_mirror( ) const
{
    return false;
}
short PCharacter::getModifyLevel( ) const
{
    return getRealLevel( ) + remorts.level.getValue( );
}

/**************************************************************************
 * configuration 
 **************************************************************************/
PlayerConfig PCharacter::getConfig( ) const
{
    return PlayerConfig( this );
}

/**************************************************************************
 * hours over the whole account
 **************************************************************************/
AccountHoursHook pc_account_hours_hook = 0;

static const long ACCOUNT_HOURS_TTL = 3600;

int pc_account_hours( PCharacter *ch )
{
    // No loadsave (mid plug reload): the char's own hours, not cached, so the
    // account total comes back on the next call once the hook is in again.
    if (!pc_account_hours_hook)
        return pc_total_hours( ch );

    long now = dreamland->getCurrentTime( );
    if (ch->accountHoursAt == 0 || now - ch->accountHoursAt >= ACCOUNT_HOURS_TTL) {
        ch->accountHours = pc_account_hours_hook( ch );
        ch->accountHoursAt = now;
    }
    return ch->accountHours;
}
