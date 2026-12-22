/* $Id$
 *
 * ruffina, 2018
 */
#include <jsoncpp/json/json.h>
#include <map>
#include <set>
#include "webprompt.h"
#include "helpmanager.h"
#include "logstream.h"
#include "schedulertaskroundplugin.h"
#include "dlscheduler.h"
#include "xmlattributeticker.h"
#include "xmlattributeplugin.h"
#include "commandflags.h"
#include "iconvmap.h"
#include "descriptor.h"
#include "descriptorstatelistener.h"
#include "quest.h"
#include "genericskill.h"
#include "pcharactermanager.h"
#include "commandmanager.h"
#include "commonattributes.h"
#include "grammar_entities_impl.h"
#include "damageflags.h"
#include "skillgroup.h"
#include "dlfilestream.h"
#include "dldirectory.h"
#include "dreamland.h"
#include "bitstring.h"
#include "affecthandler.h"
#include "skillcommand.h"
#include "defaultskillcommand.h"
#include "skillmanager.h"
#include "skillsflags.h"
#include "spell.h"
#include "clanreference.h"
#include "affect.h"
#include "room.h"
#include "roomutils.h"
#include "pcharacter.h"
#include "follow_utils.h"
#include "string_utils.h"
#include "player_menu.h"
#include "areaquestutils.h"
#include "xmlattributeareaquest.h"
#include "directions.h"
#include "loadsave.h"
#include "weather.h"
#include "stats_apply.h"
#include "tohit.h"
#include "dl_math.h"
#include "dl_ctype.h"
#include "player_utils.h"
#include "wearloc_utils.h"
#include "mudtags.h"
#include "merc.h"
#include "autoflags.h"
#include "profflags.h"
#include "configurable.h"
#include "xmlmultistring.h"
#include "helprelated.h"
#include "so.h"
#include "magic.h"
#include "wrapperbase.h"
#include "register-impl.h"
#include "def.h"

static const DLString EXITS = "exits";
static const DLString ROOM = "room";
static const DLString ZONE = "zone";
static const DLString SECTOR = "sect";
static const DLString GROUP = "group";
static const DLString TIME = "time";
static const DLString DATE = "date";
static const DLString WEATHER = "w";
static const DLString DETECT = "det";
static const DLString ENHANCE = "enh";
static const DLString PROTECT = "pro";
static const DLString TRAVEL = "trv";
static const DLString MALAD = "mal";
static const DLString CLAN = "cln";
static const DLString COOLDOWN = "cd";
static const DLString PARAM1 = "p1";
static const DLString PARAM2 = "p2";
static const DLString PERM_STAT = "ps";
static const DLString CURR_STAT = "cs";
static const DLString QUESTOR = "q";
static const DLString AREAQUEST = "aq";
static const DLString SPELLBOOK = "sp";
static const DLString FIGHTCMD = "fcmd";

// A button row this long already covers every class; past that the panel starts
// scrolling and stops being a panic button.
static const unsigned int FIGHTCMD_MAX = 8;

LIQ(none);


extern void help_save_ids();
static IconvMap koi2utf("koi8-u", "utf-8");

static string json_to_string( const Json::Value &value )
{
    Json::FastWriter writer;
    return writer.write( value );
}    

static void strip_colors_and_tags(const DLString &source, ostringstream &destBuf)
{
    mudtags_convert(source.c_str(), destBuf, 
        TAGS_CONVERT_VIS|TAGS_ENFORCE_RAW|
        TAGS_CONVERT_COLOR|TAGS_ENFORCE_NOCOLOR);
}

/*-------------------------------------------------------------------------
 * GroupWebPromptListener
 *------------------------------------------------------------------------*/
class GroupWebPromptListener : public WebPromptListener {
public:
        typedef ::Pointer<GroupWebPromptListener> Pointer;

        virtual void run( Descriptor *, Character *, Json::Value &json );

protected:
        static Json::Value jsonGroupMember( Character *ch, Character *gch );
        static Json::Value jsonGroup( Character *ch );
};

void GroupWebPromptListener::run( Descriptor *d, Character *ch, Json::Value &json )
{
    WebPromptAttribute::Pointer attr = ch->getPC( )->getAttributes( ).getAttr<WebPromptAttribute>( "webprompt" );
    Json::Value &prompt = json["args"][0];
    
    attr->updateIfNew( GROUP, jsonGroup( ch ), prompt ); 
}    

Json::Value GroupWebPromptListener::jsonGroupMember( Character *ch, Character *gch )
{
    Json::Value json;
    int hit = HEALTH(gch);
    DLString hit_clr;

    if (hit >= 100) hit_clr = "6";
    else if (hit >= 75) hit_clr = "4";
    else if (hit >= 50) hit_clr = "2";
    else if (hit >= 30) hit_clr = "3";
    else if (hit >= 15) hit_clr = "5";
    else  hit_clr = "1";

    DLString sees = ch->sees( gch, '1' ).colourStrip( );
    json["sees"] = String::truncate(sees, 10);;
    json["hit"] = gch->hit.getValue( );
    json["max_hit"] = gch->max_hit.getValue( );
    json["health"] = hit;
    json["hit_clr"] = hit_clr;
    json["level"] = gch->getRealLevel( );

    if (gch->is_npc( ) || gch->getRealLevel( ) >= LEVEL_HERO - 1)
        json["tnl"] = "";
    else
        json["tnl"] = gch->getPC( )->getExpToLevel( );

    return json;
}

Json::Value GroupWebPromptListener::jsonGroup( Character *ch )
{
    Json::Value group;
    Character *leader;
    list<Character *> players;
    list<Character *> mobs;
    list<Character *>::iterator p, m;

    leader = (ch->leader != 0) ? ch->leader : ch;

    for (Character *gch = char_list; gch != 0; gch = gch->next )
        if (is_same_group( gch, ch ) && gch != leader) {
                if (gch->is_npc( ))
                    mobs.push_back( gch );
                else
                    players.push_back( gch );
        }

    int pc = 0;
    int npc = 0;
    for (p = players.begin( ); p != players.end( ); p++) {
        group["pc"][pc++] = jsonGroupMember( ch, *p );
    }
        
    for (m = mobs.begin( ); m != mobs.end( ); m++) {
        group["npc"][npc++] = jsonGroupMember( ch, *m );
    }

    group["leader"] = jsonGroupMember( ch, leader );
    group["ln"] = ch->sees( leader,'2' ).colourStrip();
    return group;
}

/*-------------------------------------------------------------------------
 * LocationWebPromptListener
 *------------------------------------------------------------------------*/
class LocationWebPromptListener : public WebPromptListener {
public:
        typedef ::Pointer<LocationWebPromptListener> Pointer;

        virtual void run( Descriptor *, Character *, Json::Value &json );
protected:
        Json::Value jsonRoom( Descriptor *d, Character *ch );
        Json::Value jsonZone( Descriptor *d, Character *ch );
        Json::Value jsonExits( Descriptor *d, Character *ch );
        Json::Value jsonSector( Descriptor *d, Character *ch );
        bool canSeeLocation( Character *ch );
        DLString sectorIcon(int sector);
};

void LocationWebPromptListener::run( Descriptor *d, Character *ch, Json::Value &json )
{
    WebPromptAttribute::Pointer attr = ch->getPC( )->getAttributes( ).getAttr<WebPromptAttribute>( "webprompt" );
    Json::Value &prompt = json["args"][0];

    attr->updateIfNew( ROOM, jsonRoom( d, ch ), prompt ); 
    attr->updateIfNew( ZONE, jsonZone( d, ch ), prompt ); 
    attr->updateIfNew( EXITS, jsonExits( d, ch ), prompt ); 
    attr->updateIfNew( SECTOR, jsonSector( d, ch ), prompt ); 
}

DLString LocationWebPromptListener::sectorIcon(int sector)
{
    switch (sector) {
        case SECT_INSIDE:
            return "f6d9"; // dungeon
        case SECT_CITY:
            return "f015"; // house
        case SECT_FIELD:
            return "f18c"; // pagelines
        case SECT_FOREST:
            return "f1bb"; // tree
        case SECT_HILLS:
            return "e52d"; // mound
        case SECT_MOUNTAIN:
            return "e52f"; // mountain-sun
        case SECT_WATER_SWIM:
        case SECT_WATER_NOSWIM:
            return "f773"; // water
        case SECT_AIR:
            return "f72e"; // wind
        case SECT_DESERT:
            return "f76f"; // tornado
        case SECT_UNDERWATER:
            return "f578"; // fish
        default:
            return "3f"; // question
    }
}

bool LocationWebPromptListener::canSeeLocation( Character *ch )
{
    if (!ch->in_room 
            || IS_SET(ch->in_room->room_flags, ROOM_NOWHERE)
            || eyes_blinded( ch ) 
            || eyes_darkened( ch ))
        return false;

    return true;
}

Json::Value LocationWebPromptListener::jsonRoom( Descriptor *d, Character *ch )
{
    if (!canSeeLocation( ch ))
        return Json::Value( );

    return Json::Value( DLString( ch->in_room->getName( Player::displayLang( ch ) ) ).colourStrip( ) );
}

Json::Value LocationWebPromptListener::jsonZone( Descriptor *d, Character *ch )
{
    if (!canSeeLocation( ch ))
        return Json::Value( );

    return Json::Value( DLString( ch->in_room->areaName( Player::displayLang( ch ) ) ).colourStrip( ) );
}

Json::Value LocationWebPromptListener::jsonSector( Descriptor *d, Character *ch )
{
    if (!canSeeLocation( ch ))
        return Json::Value( );

    Json::Value sect;
    int sector = ch->in_room->getSectorType();
    sect["i"] = sectorIcon(sector);

    ostringstream buf;
    LiquidReference &liq = ch->in_room->getLiquid();
    bool indoors = IS_SET(ch->in_room->room_flags, ROOM_INDOORS);

    if (indoors)
        buf << "(";

    buf <<  sector_table.message(sector, '1', Player::displayLang(ch));
                    
    if (liq_none != liq)
        buf << ", " << liq->getShortDescr(Player::lang(ch)).ruscase('1').colourStrip();

    if (indoors)
        buf << ")";

    sect["n"] = buf.str();
    return sect;
}

Json::Value LocationWebPromptListener::jsonExits( Descriptor *d, Character *ch )
{    
    if (!canSeeLocation( ch ))
        return Json::Value( );

    ostringstream hidden, visible;

    for (int door = 0; door <= 5; door++)
    {
        EXIT_DATA *pexit;
        Room *room;

        if (!( pexit = ch->in_room->exit[door] ))
            continue;
        if (!( room = pexit->u1.to_room ))
            continue;
        if (!ch->can_see( room ))
            continue;

        if (!IS_SET(pexit->exit_info, EX_CLOSED)) {
            visible << dirs[door].name[0];
        } else {
            hidden << dirs[door].name[0];
        }
    }

    Json::Value exits;
    exits["h"] = hidden.str( );
    exits["e"] = visible.str( );
    // Which letters the client draws: e = N E S W D U, r = Russian, u = Ukrainian.
    lang_t lang = Player::displayLang( ch );
    exits["l"] = lang == LANG_UA ? "u" : lang == LANG_RU ? "r" : "e";
    return exits;
}    

/*-------------------------------------------------------------------------
 * CalendarWebPromptListener
 *------------------------------------------------------------------------*/
class CalendarWebPromptListener : public WebPromptListener {
public:
        typedef ::Pointer<CalendarWebPromptListener> Pointer;

        virtual void run( Descriptor *, Character *, Json::Value &json );

protected:        
        Json::Value jsonTime( Descriptor *d, Character *ch );
        Json::Value jsonDate( Descriptor *d, Character *ch );
        Json::Value jsonWeather( Descriptor *d, Character *ch );
        bool canSeeTime( Character *ch );
        bool canSeeWeather( Character *ch );
};


bool CalendarWebPromptListener::canSeeTime( Character *ch )
{
    return ch->in_room && !IS_SET(ch->in_room->room_flags, ROOM_NO_TIME);
}

bool CalendarWebPromptListener::canSeeWeather( Character *ch )
{
    return ch->in_room 
        && RoomUtils::isOutside(ch)
        && weather_visible(ch->in_room);
}

Json::Value CalendarWebPromptListener::jsonWeather( Descriptor *d, Character *ch )
{
    DLString msg, icon, icon_day, icon_night;
    if (!canSeeWeather( ch ))
        return Json::Value( );

    lang_t lang = Player::displayLang( ch );
    const WEATHER_DATA &w = weather_at( ch->in_room );

    // Небо (ясное|облачное|дождливое|во вспышках молний)
    // ->     ясно   облачно  дождь    гроза
    // и дует (теплый южный | холодный северный) ветер
    // ->      теплый        холодный          ветер
    switch (w.sky) {
        case SKY_CLOUDY:
            msg = lmsg(lang, "cloudy", "облачно", "хмарно");
            icon_day = "day-cloudy";
            icon_night = "night-alt-cloudy";
            break;
        case SKY_CLOUDLESS:
            msg = lmsg(lang, "clear", "ясно", "ясно");
            icon_day = "day-sunny";
            icon_night = "night-clear";
            break;
        case SKY_RAINING:
            msg = lmsg(lang, "rain", "дождь", "дощ");
            icon_day = "day-showers";
            icon_night = "night-alt-showers";
            break;
        case SKY_LIGHTNING:
            msg = lmsg(lang, "storm", "гроза", "гроза");
            icon_day = "day-lightning";
            icon_night = "night-alt-lightning";
            break;
    }

    if (w.change >= 0)
        msg += lmsg(lang, ", warm wind", ", теплый ветер", ", теплий вітер");
    else
        msg += lmsg(lang, ", cold wind", ", холодный ветер", ", холодний вітер");

    // Region first, so a sailor sees which sky this is: "The North: cloudy, ..."
    const WeatherRegion *region = weather_region_of( ch->in_room );
    DLString regionName = lmsg(lang, region->nameEn.c_str(), region->nameRu.c_str(), region->nameUa.c_str());
    msg = regionName.upperFirstCharacter() + ": " + msg;

    if (weather_info.sunlight == SUN_LIGHT || weather_info.sunlight == SUN_RISE)
        icon = icon_day;
    else 
        icon = icon_night;

    Json::Value weather;
    weather["i"] = icon;
    weather["m"] = msg;
    return weather;

}

/**
 * Name of the current season, in the viewer's language and lowercase, to sit
 * next to the month the same way 'облачно' sits next to its weather icon.
 * season() hands back the canonical English key out of season_table; that table
 * carries no Ukrainian nominative, so the three forms live here.
 */
static const char * season_name( lang_t lang )
{
    DLString s = season( );

    if (s == "winter") return lmsg(lang, "winter", "зима", "зима");
    if (s == "spring") return lmsg(lang, "spring", "весна", "весна");
    if (s == "summer") return lmsg(lang, "summer", "лето", "літо");
    if (s == "autumn") return lmsg(lang, "autumn", "осень", "осінь");

    return "";
}

Json::Value CalendarWebPromptListener::jsonDate( Descriptor *d, Character *ch )
{
    if (!canSeeTime( ch ))
        return Json::Value( );

    Json::Value date;
    date["d"] = time_info.day + 1;
    date["m"] = calendar_month( Player::displayLang( ch ) );
    // 'y' is no longer shown in the web widget, which prints the season in its
    // place, but it stays in the payload: third-party clients read this prompt.
    date["y"] = time_info.year;
    date["s"] = season_name( Player::displayLang( ch ) );
    return date;
}

Json::Value CalendarWebPromptListener::jsonTime( Descriptor *d, Character *ch )
{
    if (!canSeeTime( ch ))
        return Json::Value( );

    Json::Value time;
    lang_t lang = Player::displayLang( ch );
    time["h"] = hour_of_day( );
    time["tod"] = time_of_day( lang );
    // Part of the day (night, dawn, day, dusk), indoors too.
    time["l"] = daypart( lang );
    return time;
}    

void CalendarWebPromptListener::run( Descriptor *d, Character *ch, Json::Value &json )
{
    WebPromptAttribute::Pointer attr = ch->getPC( )->getAttributes( ).getAttr<WebPromptAttribute>( "webprompt" );
    Json::Value &prompt = json["args"][0];

    attr->updateIfNew( TIME, jsonTime( d, ch ), prompt ); 
    attr->updateIfNew( DATE, jsonDate( d, ch ), prompt ); 
    attr->updateIfNew( WEATHER, jsonWeather( d, ch ), prompt ); 
}    

/*-------------------------------------------------------------------------
 * AffectsWebPromptListener
 *
 * Fully data-driven affect panel. Each active affect goes into one of seven columns
 * (pro/det/trv/enh/mal/cln/cd) and renders with a short, viewer-language label. Column
 * and label come from the skill profile fields <webColumn>/<webLabel> (dreamland_world
 * skills), or from config/affectpanel.json for raw engine bits (detects, item/racial
 * affects with no spell). An affect whose skill sets no <webColumn> still shows --
 * auto-classified offensive->mal, else ->enh -- so new affects are never silently
 * missing; run scripts/lint-affect-labels.py to find those still on the auto-fallback.
 * To keep an internal/tracking affect out of the panel, say so: <webColumn>none</webColumn>.
 * "cd" holds reuse timers (the "you can do X again" affects): the client gives them
 * their own colour so they don't read as buffs.
 * Each entry carries n (short label), d (ticks left) and, when it differs from n, f:
 * the full affect name for the chip's tooltip. Raw bits name their skill in
 * config/affectpanel.json ("skill"); without one the tooltip falls back to n.
 *------------------------------------------------------------------------*/

// config/affectpanel.json -> column -> raw-bit key -> per-language label + skill name.
struct AffectPanelEntry {
    XMLMultiString label;
    DLString skill;
};
static std::map<DLString, std::map<DLString, AffectPanelEntry> > affectPanelStore;

CONFIGURABLE_LOADED(config, affectpanel)
{
    static const struct { const char *key; lang_t lang; } LANGS[] = {
        { "en", LANG_EN }, { "ru", LANG_RU }, { "ua", LANG_UA },
    };

    affectPanelStore.clear( );

    for (const auto &col: value.getMemberNames( )) {
        const Json::Value &keys = value[col];
        if (!keys.isObject( ))
            continue;

        for (const auto &key: keys.getMemberNames( )) {
            const Json::Value &langs = keys[key];
            if (!langs.isObject( ))
                continue;

            AffectPanelEntry entry;
            for (const auto &le: LANGS) {
                const Json::Value &s = langs[le.key];
                if (s.isString( ))
                    entry.label[le.lang] = s.asString( );
            }
            if (langs["skill"].isString( ))
                entry.skill = langs["skill"].asString( );
            affectPanelStore[col][key] = entry;
        }
    }

    LogStream::sendNotice( ) << "affectpanel: loaded raw-bit labels for "
                             << affectPanelStore.size( ) << " columns." << endl;
}

// True if some active spell/skill affect owns this bit -- then the curated skill loop
// renders it, and the raw columns below must stay silent to avoid a duplicate. Raw
// columns therefore surface only bits granted without a spell (equipment, race).
// An equipment set bonus doesn't count as an owner: its one chip names the set, not
// the haste or flight it grants, so those bits still need their own raw chips.
static bool bitOwnedBySpell( Character *ch, const FlagTable *table, bitstring_t bit )
{
    for (auto &paf: ch->affected) {
        if (paf->bitvector.getTable( ) != table)
            continue;

        Skill *skill = paf->type.getElement( );
        if (skill != 0 && skill->getName( ).compare( 0, 4, "set " ) == 0)
            continue;

        if (paf->bitvector.isSet( bit ))
            return true;
    }
    return false;
}

static const AffectPanelEntry *affectPanelEntry( const DLString &col, const char *key )
{
    auto c = affectPanelStore.find( col );
    if (c == affectPanelStore.end( ))
        return 0;

    auto k = c->second.find( key );
    return k == c->second.end( ) ? 0 : &k->second;
}

// Auto-fallback panel label when a skill has no curated <webLabel>: the first word of
// the skill's own (already trilingual) name, capped to fit the widget.
static DLString webAbbrev( const DLString &name )
{
    DLString word = name;
    string::size_type sp = word.find( ' ' );
    if (sp != string::npos)
        word = word.substr( 0, sp ).c_str( );
    if (word.size( ) > 10)
        word = word.substr( 0, 10 ).c_str( );
    return word;
}

// Accumulates affects into columns, de-duplicating by (column, label) so a skill
// affect and its raw-bit fallback never render twice.
struct AffectPanelColumns {
    Json::Value cols;
    std::map<DLString, std::set<DLString> > seen;

    // duration: remaining ticks; -1 = permanent. The client colors by it
    // (permanent = cyan, a couple ticks = yellow, 1 tick = red, else column base).
    // full: the affect's full name for the tooltip, may be empty.
    void add( const DLString &col, const DLString &label, const DLString &full, int duration )
    {
        if (col.empty( ) || col == "none" || label.empty( ))
            return;
        if (!seen[col].insert( label ).second)
            return;

        Json::Value o;
        o["n"] = label.c_str( );
        o["d"] = duration;
        if (!full.empty( ) && full != label)
            o["f"] = full.c_str( );
        cols[col].append( o );
    }
};

// Druid shapeshift form ("bear", "lizard", "wolverine"), or empty when not shifted.
// The form lives only in the Fenia field ch.druid_form (skillcommand/shapeshift),
// so read it off the wrapper; the shapeshift affect gates it so a stale field
// left behind by a crash can't paint anything.
static DLString shapeshiftForm( Character *ch )
{
    static const DLString SHAPESHIFT = "shapeshift";
    bool shifted = false;
    for (auto &paf: ch->affected) {
        Skill *skill = paf->type.getElement( );
        if (skill != 0 && skill->getName( ) == SHAPESHIFT) { shifted = true; break; }
    }
    if (!shifted || !ch->wrapper)
        return DLString::emptyString;

    WrapperBase *base = get_wrapper( ch->wrapper );
    if (!base)
        return DLString::emptyString;

    try {
        static Scripting::IdRef formId( "druid_form" );
        Scripting::Register form = base->getField( formId );
        if (form.type == Scripting::Register::STRING)
            return form.toString( );
    } catch (const ::Exception &) {
    }
    return DLString::emptyString;
}

// A raw engine bit: permanent, labelled from config/affectpanel.json. The skill name
// resolves here, not at config load, so it doesn't depend on the load order.
static void addRawBit( AffectPanelColumns &pc, const DLString &col, const char *key, Character *ch, lang_t lang )
{
    const AffectPanelEntry *entry = affectPanelEntry( col, key );
    if (entry == 0)
        return;

    Skill *skill = skillManager->findExisting( entry->skill );
    pc.add( col, entry->label.getForLang( lang ),
            skill ? skill->getNameFor( ch ) : DLString::emptyString, -1 );
}

// Detect column: purely flag-based (ch->detection + AFF_INFRARED), labels from the store.
static void addDetectColumn( AffectPanelColumns &pc, Character *ch, lang_t lang )
{
    static const struct { bitstring_t bit; const char *key; } DETS[] = {
        { DETECT_HIDDEN,      "hidden" },
        { DETECT_INVIS,       "invis" },
        { DETECT_IMP_INVIS,   "imp_invis" },
        { DETECT_FADE,        "fade" },
        { ACUTE_VISION,       "acute" },
        { DETECT_EVIL,        "evil" },
        { DETECT_GOOD,        "good" },
        { DETECT_UNDEAD,      "undead" },
        { DETECT_MAGIC,       "magic" },
        { DETECT_OBSERVATION, "observation" },
        { DETECT_LIFE,        "life" },
    };

    if (IS_AFFECTED( ch, AFF_INFRARED ) && !bitOwnedBySpell( ch, &affect_flags, AFF_INFRARED ))
        addRawBit( pc, DETECT, "infrared", ch, lang );

    Bitstring detection( ch->detection );

    // Raw detect bits reaching here are not owned by any spell paf -> equipment/racial,
    // i.e. permanent for as long as they apply. Duration -1 renders them cyan.
    for (const auto &e: DETS) {
        if (!detection.isSet( e.bit ))
            continue;
        if (bitOwnedBySpell( ch, &detect_flags, e.bit ))
            continue;
        addRawBit( pc, DETECT, e.key, ch, lang );
    }
}

// Raw affect-flag fallbacks: effects set on the character without an owning spell
// (from equipment or race). Labels come from config/affectpanel.json.
static void addAffFallbacks( AffectPanelColumns &pc, Character *ch, lang_t lang )
{
    static const struct { const char *col; bitstring_t bit; const char *key; } AFFS[] = {
        { "trv", AFF_INVISIBLE,    "invisible" },
        { "trv", AFF_IMP_INVIS,    "imp_invis" },
        { "trv", AFF_HIDE,         "hide" },
        { "trv", AFF_SNEAK,        "sneak" },
        { "trv", AFF_FLYING,       "flying" },
        { "trv", AFF_PASS_DOOR,    "pass_door" },
        { "trv", AFF_FADE,         "fade" },
        { "trv", AFF_CAMOUFLAGE,   "camouflage" },
        { "pro", AFF_SANCTUARY,    "sanctuary" },
        { "pro", AFF_PROTECT_EVIL, "protect_evil" },
        { "pro", AFF_PROTECT_GOOD, "protect_good" },
        { "enh", AFF_REGENERATION, "regeneration" },
        { "enh", AFF_HASTE,        "haste" },
        { "mal", AFF_BLIND,        "blind" },
        { "mal", AFF_POISON,       "poison" },
        { "mal", AFF_PLAGUE,       "plague" },
        { "mal", AFF_CORRUPTION,   "corruption" },
        { "mal", AFF_FAERIE_FIRE,  "faerie_fire" },
        { "mal", AFF_CHARM,        "charm" },
        { "mal", AFF_CURSE,        "curse" },
        { "mal", AFF_WEAKEN,       "weaken" },
        { "mal", AFF_SLOW,         "slow" },
        { "mal", AFF_SCREAM,       "scream" },
        { "mal", AFF_SLEEP,        "sleep" },
        { "mal", AFF_BLOODTHIRST,  "bloodthirst" },
    };

    // Not owned by any spell paf -> equipment/racial -> permanent (cyan).
    for (const auto &e: AFFS) {
        if (IS_AFFECTED( ch, e.bit ) && !bitOwnedBySpell( ch, &affect_flags, e.bit ))
            addRawBit( pc, e.col, e.key, ch, lang );
    }

    if ((IS_AFFECTED( ch, AFF_STUN ) && !bitOwnedBySpell( ch, &affect_flags, AFF_STUN ))
        || (IS_AFFECTED( ch, AFF_WEAK_STUN ) && !bitOwnedBySpell( ch, &affect_flags, AFF_WEAK_STUN )))
        addRawBit( pc, MALAD, "stun", ch, lang );
}

// The panel family of one skill's affect. A debuff (skedit "negative", the flag
// that paints it red in 'aff') always reads as a maladiction, whatever column the
// profile curated: garble and confuse are clan spells, but on the victim they are
// curses, not clan buffs. Only a curated cooldown or hidden column wins over it:
// room curses leave a reuse timer of their own type on the caster.
// Uncurated, non-negative: offensive cast spell -> maladictions, else enhance.
static DLString affectColumn( Skill *skill )
{
    DLString col = skill->getWebColumn( );

    if (skill->isNegative( ) && col != COOLDOWN && col != "none")
        return MALAD;

    if (!col.empty( ))
        return col;

    SpellPointer spell = skill->getSpell( );
    return (spell && spell->isCasted( )
            && spell->getSpellType( ) == SPELL_OFFENSIVE) ? MALAD : ENHANCE;
}

class AffectsWebPromptListener : public WebPromptListener {
public:
        typedef ::Pointer<AffectsWebPromptListener> Pointer;

        virtual void run( Descriptor *, Character *, Json::Value &json );
};

void AffectsWebPromptListener::run( Descriptor *d, Character *ch, Json::Value &json )
{
    WebPromptAttribute::Pointer attr = ch->getPC( )->getAttributes( ).getAttr<WebPromptAttribute>( "webprompt" );
    Json::Value &prompt = json["args"][0];
    lang_t lang = Player::displayLang( ch );

    AffectPanelColumns pc;

    // Druid form: mudjs paints a green vignette while it is set, and the
    // shapeshift chip names the form (config/affectpanel.json "shape").
    // Sent on every prompt, empty when not shifted: the client merges prompt
    // frames, so an absent key would keep the last form forever.
    DLString form = shapeshiftForm( ch );
    prompt["shape"] = form.c_str( );
    const AffectPanelEntry *formEntry = form.empty( ) ? 0 : affectPanelEntry( "shape", form.c_str( ) );

    // 1) Skill-applied affects: column + label from the skill profile, else auto-derived.
    for (auto &paf: ch->affected) {
        Skill *skill = paf->type.getElement( );
        if (skill == 0)
            continue;

        // Every affect gets a column: hiding an internal one is explicit,
        // <webColumn>none</webColumn>. Skipping non-spell affects once hid fire
        // blindness, cooldowns and set bonuses, and silenced the raw "blind" chip.
        DLString col = affectColumn( skill );

        DLString label = skill->getWebLabel( lang );
        DLString full = skill->getNameFor( ch );
        if (formEntry && skill->getName( ) == "shapeshift") {
            DLString formLabel = formEntry->label.getForLang( lang );
            if (!formLabel.empty( )) {
                full = full + ": " + formLabel;
                label = formLabel;
            }
        }
        if (label.empty( ))
            label = webAbbrev( full );

        pc.add( col, label, full, paf->duration );
    }

    // 1b) Gear-granted named affects (eqAffects: <affects registry="skill"> and
    // <grant> on worn items) never enter ch->affected, so the loop above misses
    // them. Surface each as a permanent chip, deduped against a real affect of the
    // same skill already listed.
    for (int sn: ch->eqAffects.toArray( )) {
        Skill *skill = skillManager->find( sn );
        if (skill == 0)
            continue;

        bool already = false;
        for (auto &paf: ch->affected)
            if (paf->type.getElement( ) == skill) { already = true; break; }
        if (already)
            continue;

        DLString col = affectColumn( skill );

        DLString label = skill->getWebLabel( lang );
        if (label.empty( ))
            label = webAbbrev( skill->getNameFor( ch ) );

        pc.add( col, label, skill->getNameFor( ch ), -1 );
    }

    // 2) Detect column and 3) raw affect-flag fallbacks (no owning spell).
    addDetectColumn( pc, ch, lang );
    addAffFallbacks( pc, ch, lang );

    attr->updateIfNew( DETECT,  pc.cols[DETECT],  prompt );
    attr->updateIfNew( ENHANCE, pc.cols[ENHANCE], prompt );
    attr->updateIfNew( PROTECT, pc.cols[PROTECT], prompt );
    attr->updateIfNew( TRAVEL,  pc.cols[TRAVEL],  prompt );
    attr->updateIfNew( MALAD,   pc.cols[MALAD],   prompt );
    attr->updateIfNew( CLAN,    pc.cols[CLAN],    prompt );
    attr->updateIfNew( COOLDOWN, pc.cols[COOLDOWN], prompt );

    // Stable English affect keys (sysnames) for the mudjs autobuff manual-entry
    // gate. The panels above carry localized labels, which the client can't match
    // against a gate like "haste", so publish a flat, deduped set of active-affect
    // sysnames: a manual autobuff entry fires only when its affect is absent here.
    // (Covers cast/prayer affects in ch->affected -- e.g. a pet's haste; raw
    // equipment/racial affect flags with no owning skill are out of scope for v1.)
    std::set<DLString> affSeen;
    Json::Value affsn( Json::arrayValue );
    for (auto &paf: ch->affected) {
        Skill *skill = paf->type.getElement( );
        if (skill == 0)
            continue;
        const DLString &sn = skill->getName( );
        if (affSeen.count( sn ))
            continue;
        affSeen.insert( sn );
        affsn.append( sn.c_str( ) );
    }
    prompt["affsn"] = affsn;
}

/*-------------------------------------------------------------------------
 * ParamsWebPromptListener
 *------------------------------------------------------------------------*/
class ParamsWebPromptListener : public WebPromptListener {
public:
        typedef ::Pointer<ParamsWebPromptListener> Pointer;

        virtual void run( Descriptor *, Character *, Json::Value &json );
protected:
        Json::Value jsonParam1( Descriptor *d, Character *ch );
        Json::Value jsonParam2( Descriptor *d, Character *ch );
};

void ParamsWebPromptListener::run( Descriptor *d, Character *ch, Json::Value &json )
{
    WebPromptAttribute::Pointer attr = ch->getPC( )->getAttributes( ).getAttr<WebPromptAttribute>( "webprompt" );
    Json::Value &prompt = json["args"][0];

    attr->updateIfNew( PARAM1, jsonParam1( d, ch ), prompt ); 
    attr->updateIfNew( PARAM2, jsonParam2( d, ch ), prompt ); 
}

Json::Value ParamsWebPromptListener::jsonParam1( Descriptor *d, Character *ch )
{
    Json::Value p1;

    // Return permanent and current player stats: str, int, wis, dex, con, cha.
    for (int i = 0; i < stat_table.size; i++) {
        p1[PERM_STAT][i] = DLString(ch->perm_stat[i]);
        p1[CURR_STAT][i] = DLString(ch->getCurrStat(i));
    }

    return p1;
}

Json::Value ParamsWebPromptListener::jsonParam2( Descriptor *d, Character *ch )
{
    Json::Value p2;

    // Hitroll, damroll.
    p2["h"] = DLString(ch->hitroll);
    p2["d"] = DLString(ch->damroll);
    // Armor class (pierce only) and saves.
    p2["a"] = DLString(to_hit_shown_armor(ch, AC_PIERCE));
    // Mortals see saves as the chance to resist a spell of their level (Kit 2026-11-06).
    int savesPm = ch->is_immortal( ) ? -1 : saves_own_level_permille( ch->getModifyLevel( ), ch->saving_throw );
    if (savesPm >= 0)
        p2["s"] = DLString( savesPm / 10 ) + "%";
    else
        p2["s"] = DLString(ch->saving_throw);
    // Position and flying status.
    p2["pos"] = position_table.name(ch->position);
    // Away-from-keyboard rides along as a position flag, so prompt scripts can tell it apart.
    DLString posf = position_flags.names(ch->posFlags);
    if (!ch->is_npc( ) && ch->getPC( )->getAttributes( ).isAvailable( "afk" ))
        posf = posf.empty( ) ? DLString("afk") : posf + " afk";
    p2["posf"] = posf;
    return p2;
}

/*-------------------------------------------------------------------------
 * QuestorWebPromptListener
 *------------------------------------------------------------------------*/
class QuestorWebPromptListener : public WebPromptListener {
public:
        typedef ::Pointer<QuestorWebPromptListener> Pointer;

        virtual void run( Descriptor *, Character *, Json::Value &json );
protected:
        Json::Value jsonQuestor( Descriptor *d, Character *ch );
};

void QuestorWebPromptListener::run( Descriptor *d, Character *ch, Json::Value &json )
{
    WebPromptAttribute::Pointer attr = ch->getPC( )->getAttributes( ).getAttr<WebPromptAttribute>( "webprompt" );
    Json::Value &prompt = json["args"][0];

    attr->updateIfNew( QUESTOR, jsonQuestor( d, ch ), prompt ); 
}

Json::Value QuestorWebPromptListener::jsonQuestor( Descriptor *d, Character *ch )
{
    Json::Value q;
    PCharacter *pch = ch->getPC( );
    if (!pch)
        return Json::Value( );

    XMLAttributeTimer::Pointer questData = pch->getAttributes( ).findAttr<XMLAttributeTimer>( "questdata" );
    if (!questData)
        return Json::Value( );

    // Show nothing if no active quest running.
    Quest::Pointer quest = pch->getAttributes( ).findAttr<Quest>( "quest" );
    if (!quest)
        return Json::Value( );

    // Questor quest time.
    q["t"] = questData->getTime( );

    // Current quest description.
    ostringstream buf;
    quest->shortInfo( buf, pch );
    q["i"] = DLString(buf.str( )).colourStrip( );

    return q;
}

/*-------------------------------------------------------------------------
 * AreaQuestWebPromptListener
 *------------------------------------------------------------------------*/
class AreaQuestWebPromptListener : public WebPromptListener {
public:
        typedef ::Pointer<AreaQuestWebPromptListener> Pointer;

        virtual void run( Descriptor *, Character *, Json::Value &json );
protected:
        Json::Value jsonAreaQuest( Descriptor *d, Character *ch );
};

void AreaQuestWebPromptListener::run( Descriptor *d, Character *ch, Json::Value &json )
{
    WebPromptAttribute::Pointer attr = ch->getPC( )->getAttributes( ).getAttr<WebPromptAttribute>( "webprompt" );
    Json::Value &prompt = json["args"][0];

    attr->updateIfNew( AREAQUEST, jsonAreaQuest( d, ch ), prompt ); 
}

Json::Value AreaQuestWebPromptListener::jsonAreaQuest( Descriptor *d, Character *ch )
{
    Json::Value aq;
    PCharacter *pch = ch->getPC( );
    if (!pch)
        return aq;

    // Show nothing if there's no active area quest.
    DLString latestQuestId = aquest_find_latest(pch);
    if (latestQuestId.empty())
        return aq;

    AreaQuest *quest = get_area_quest(latestQuestId);
    // Some odd broken quest in the player attrs.
    if (!quest)
        return aq;

    AreaQuestData &qdata = aquest_data(pch, latestQuestId);
    int step = qdata.step;
    if (step >= (int)quest->steps.size())
        return aq;

    lang_t lang = Player::displayLang( ch );

    ostringstream buf;

    // Add quest title to info for non-newbie zones; different windowlet title for onboarding
    if (!quest->flags.isSet(AQUEST_ONBOARDING)) {
        buf << "\"";
        strip_colors_and_tags(quest->title.getForLang(lang), buf);
        buf << "\"" << ": ";

        // getForLang alone leaks the raw Flexer pad ("Шабаш||а|у||ом|е"); decline
        // the area name to the prepositional case so it reads "Задание в Шабаше".
        aq["t"] = lmsg(lang, "Quest in ", "Задание в ", "Завдання в ")
                  + quest->pAreaIndex->getName(lang, '6').colourStrip();
    } else {
        aq["t"] = lmsg(lang, "Training", "Обучение", "Навчання");
    }

    strip_colors_and_tags(quest->steps[step]->info.getForLang(lang), buf);

    // TODO show full menu in the windowlet (needs newline and {hc handling)
    if (Player::menuAvailable(pch)) {
        buf << endl << lmsg(lang, "Choose an option from the list.",
                                  "Выбери вариант ответа из списка.",
                                  "Обери варіант відповіді зі списку.");
    }

    aq["i"] = buf.str();

    return aq;
}

/*-------------------------------------------------------------------------
 * CommandPanelWebPromptListener
 *------------------------------------------------------------------------*/
/** Tells the web client's button panel what this character can actually do:
 *  whether the 'spells' button has anything behind it, and which combat actions
 *  are worth a button while a fight is on. Both fields ride updateIfNew, so a
 *  steady state costs nothing on the wire.
 */
class CommandPanelWebPromptListener : public WebPromptListener {
public:
        typedef ::Pointer<CommandPanelWebPromptListener> Pointer;

        virtual void run( Descriptor *, Character *, Json::Value &json );
protected:
        Json::Value jsonSpellbook( Character *ch );
        Json::Value jsonFightCommands( Character *ch );
};

void CommandPanelWebPromptListener::run( Descriptor *d, Character *ch, Json::Value &json )
{
    WebPromptAttribute::Pointer attr = ch->getPC( )->getAttributes( ).getAttr<WebPromptAttribute>( "webprompt" );
    Json::Value &prompt = json["args"][0];

    attr->updateIfNew( SPELLBOOK, jsonSpellbook( ch ), prompt );
    attr->updateIfNew( FIGHTCMD, jsonFightCommands( ch ), prompt );
}

/** 1 if the character can see at least one castable spell in their skill list,
 *  which is exactly what the panel's 'spells' button would display.
 */
Json::Value CommandPanelWebPromptListener::jsonSpellbook( Character *ch )
{
    for (int sn = 0; sn < SkillManager::getThis( )->size( ); sn++) {
        Skill *skill = SkillManager::getThis( )->find( sn );
        Spell::Pointer spell = skill->getSpell( );

        if (spell && spell->isCasted( ) && skill->visible( ch ))
            return Json::Value( 1 );
    }

    return Json::Value( 0 );
}

/** A button sends its command with no argument, so only skills that either need
 *  no target, default to the current adversary, or fall back to the caster can
 *  be one. Everything else would just answer with "who?".
 */
static bool fightcmd_needs_no_argument( DefaultSkillCommand *cmd )
{
    switch (cmd->argtype.getValue( )) {
    case ARG_UNDEF:
    case ARG_STRING:
    case ARG_CHAR_FIGHT:
    case ARG_CHAR_SELF:
        return true;
    default:
        return false;
    }
}

/** Combat actions available to this character right now, in the language they
 *  read the game in. Empty out of combat, so the panel hides the whole row.
 */
Json::Value CommandPanelWebPromptListener::jsonFightCommands( Character *ch )
{
    Json::Value cmds( Json::arrayValue );

    if (ch->fighting == 0)
        return cmds;

    lang_t lang = Player::displayLang( ch );
    std::set<DLString> seen;

    // The two escape hatches every character has, first and in this order: they
    // are what a player reaches for when the fight turns bad.
    static const char *ESCAPES[] = { "flee", "recall", 0 };

    for (int i = 0; ESCAPES[i]; i++) {
        Command::Pointer cmd = commandManager->findExact( ESCAPES[i] );

        if (!cmd || !cmd->visible( ch ))
            continue;

        const DLString &name = cmd->getNameFor( lang );
        cmds.append( name );
        seen.insert( name );
    }

    // Then the character's own class and clan skills, cheapest first. A minimum
    // position of 'fighting' is the skill author's own marker that the action
    // belongs in a brawl and makes no sense anywhere below it.
    std::multimap<int, DLString> byLevel;

    for (auto &c: commandManager->getCommands( )) {
        Command::Pointer cmd = *c;

        if (cmd->getPosition( ).getValue( ) != POS_FIGHTING)
            continue;

        DefaultSkillCommand *skcmd = cmd.getDynamicPointer<DefaultSkillCommand>( );
        if (!skcmd || !fightcmd_needs_no_argument( skcmd ))
            continue;

        Skill *skill = skcmd->getSkill( ).getPointer( );
        if (!skill || skill->isPassive( ) || skill->getSpell( ))
            continue;

        // Learned and usable this very moment: no teasing with what they cannot press.
        if (skill->getLearned( ch ) <= 0 || !skill->usable( ch, false ))
            continue;

        // Disarm strikes the opponent's wielded weapon; hide the button when the
        // current opponent holds nothing (do_disarm would just refuse with "Твой
        // противник не вооружен"). ch->fighting is non-null -- the function
        // returns early otherwise. getName() is the canonical "disarm" sysname.
        if (skill->getName( ) == "disarm" && get_eq_char( ch->fighting, wear_wield ) == 0)
            continue;

        if (!cmd->visible( ch ))
            continue;

        const DLString &name = cmd->getNameFor( lang );
        if (name.empty( ) || seen.count( name ) > 0)
            continue;

        seen.insert( name );
        byLevel.insert( std::pair<int, DLString>( skill->getLevel( ch ), name ) );
    }

    for (auto &s: byLevel) {
        if (cmds.size( ) >= FIGHTCMD_MAX)
            break;

        cmds.append( s.second );
    }

    return cmds;
}


/*-------------------------------------------------------------------------
 * WebPromptDescriptorStateListener
 *------------------------------------------------------------------------*/
class WebPromptDescriptorStateListener: public DescriptorStateListener {
public:
        typedef ::Pointer<WebPromptDescriptorStateListener> Pointer;

        virtual void run( int, int, Descriptor * );
};

void WebPromptDescriptorStateListener::run( int oldState, int newState, Descriptor *d )
{
    if (newState != CON_PLAYING)
        return;

    if (!d->character || !d->character->getPC( ))
        return;

    WebPromptAttribute::Pointer attr = d->character->getPC( )->getAttributes( ).findAttr<WebPromptAttribute>( "webprompt" );
    if (attr)
            attr->clear( );
}

/*-------------------------------------------------------------------------
 * initialize_web
 *------------------------------------------------------------------------*/

/**
 * Help dumper task: periodically save help JSON to disk.
 */
class HelpDumpPlugin : public SchedulerTaskRoundPlugin {
public:
    typedef ::Pointer<HelpDumpPlugin> Pointer;

    virtual int getPriority( ) const
    {
        return SCDP_ROUND + 30;
    }

    virtual void after( )
    {
        DLScheduler::getThis( )->putTaskInSecond( 1 * Date::SECOND_IN_HOUR, Pointer( this ) );
    }

    /**
     * Output help categories and list of unique links to disk, formatted for a
     * 1st level player. Every article is rendered three times -- the bare keys
     * stay Russian so existing consumers keep working, 'textEn'/'titleEn'/'tocEn'
     * and the Ua equivalents are additions. Article text already routes through
     * text.getForLang(Player::displayLang(ch)), so flipping the dummy's 'lang'
     * attribute is all it takes to get another language out.
     */
    virtual void run( )
    {
        if (dreamland->hasOption(DL_BUILDPLOT))
            return;

        help_save_ids();

        PCharacter dummy;

        dummy.setName("Kadm");
        dummy.setRussianName("Кадм||а|у|а|ом|е");
        dummy.setLevel(1);
        dummy.setSex(SEX_MALE);
        SET_BIT(dummy.act, PLR_COLOR);

        XMLStringAttribute::Pointer langAttr
            = dummy.getAttributes( ).getAttr<XMLStringAttribute>( "lang" );
        langAttr->setValue( "ru" );

        static const struct {
            const char *attr;
            lang_t lang;
            const char *suffix;
        } dumpLangs[3] = {
            { "ru", RU, ""   },
            { "en", EN, "En" },
            { "ua", UA, "Ua" },
        };

        Json::Value helps;
        HelpArticles::const_iterator a;

        // Target id -> alias ids.
        std::multimap<int, int> aliases;
        for (auto &b: helpManager->getArticles()) {
            HelpArticle::Pointer target = b->getAliasTarget();
            if (target && b->getID() > 0)
                aliases.insert(std::make_pair(target->getID(), b->getID()));
        }

        for (a = helpManager->getArticles( ).begin( ); a != helpManager->getArticles( ).end( ); a++) {
            if ((*a)->visible(&dummy) && (*a)->getID() > 0) {
                Json::Value h;

                h["id"] = (*a)->getID();
	    	    
                if (!(*a)->aka.empty())
                    h["kw"] = (*a)->getAllKeywordsString() + " " + (*a)->aka.toString();
                else
                    h["kw"] = (*a)->getAllKeywordsString();

                for (auto &k: (*a)->getAllKeywords())
                    h["kwList"].append(k);
                
                for (auto &k: (*a)->aka)
                    h["kwList"].append(k);

                for (auto &l: (*a)->labels.all) {
                    h["labels"].append(l);
                }

                // The browsable category (HELP_IA.md). The website used to work
                // this out from the raw labels; publishing it here means the
                // site, the in-game browser and the dump cannot disagree.
                h["cat"] = (*a)->getCategory();

                // Alias ids that open this article, so old '{hh<alias>' links resolve on the site.
                auto al = aliases.equal_range((*a)->getID());
                for (auto i = al.first; i != al.second; i++)
                    h["aliases"].append(i->second);

                // The automatic "see also" ids; the game appends the same list as
                // a line after the body, the website draws its own block.
                HelpArticle::Pointer art(*a);
                for (auto &r: help_related(art.getPointer(), &dummy))
                    h["related"].append(r->getID());

                for (int i = 0; i < 3; i++) {
                    const DLString suffix = dumpLangs[i].suffix;
                    langAttr->setValue( dumpLangs[i].attr );

                    h[("toc" + suffix).c_str()]
                        = (*a)->getTitle("toc", dumpLangs[i].lang).colourStrip();
                    h[("title" + suffix).c_str()]
                        = (*a)->getTitle("title", dumpLangs[i].lang).colourStrip();

                    ostringstream textStream;
                    DLString text = (*a)->getText(&dummy);
                    mudtags_convert(text.c_str(), textStream, TAGS_CONVERT_VIS|TAGS_CONVERT_COLOR|TAGS_ENFORCE_WEB, &dummy);
                    h[("text" + suffix).c_str()] = textStream.str();
                }
                langAttr->setValue( "ru" );

                helps.append(h);
            }
        }

        LogStream::sendNotice() << "Dumping all helps to disk." << endl;
        DLFileStream("/tmp", "helps", ".json").fromString(
            koi2utf(
                json_to_string(helps))
        );
    }
};    

extern "C"
{
    SO::PluginList initialize_web( )
    {
        SO::PluginList ppl;
        Plugin::registerPlugin<HelpDumpPlugin>( ppl );
        Plugin::registerPlugin<GroupWebPromptListener>( ppl );
        Plugin::registerPlugin<CalendarWebPromptListener>( ppl );
        Plugin::registerPlugin<LocationWebPromptListener>( ppl );
        Plugin::registerPlugin<AffectsWebPromptListener>( ppl );
        Plugin::registerPlugin<ParamsWebPromptListener>( ppl );
        Plugin::registerPlugin<QuestorWebPromptListener>( ppl );
        Plugin::registerPlugin<AreaQuestWebPromptListener>( ppl );
        Plugin::registerPlugin<CommandPanelWebPromptListener>( ppl );
        Plugin::registerPlugin<WebPromptDescriptorStateListener>( ppl );
        Plugin::registerPlugin<XMLAttributeRegistrator<WebPromptAttribute> >( ppl );
        
        return ppl;
    }
}

