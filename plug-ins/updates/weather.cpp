/* $Id: weather.cpp,v 1.1.2.8 2010-09-01 21:20:47 rufina Exp $
 *
 * ruffina, 2004
 */
/***************************************************************************
 * Все права на этот код 'Dream Land' пренадлежат Igor {Leo} и Olga {Varda}*
 * Некоторую помощь в написании этого кода, а также своими идеями помогали:*
 *    Igor S. Petrenko     {NoFate, Demogorgon}                            *
 *    Koval Nazar          {Nazar, Redrum}                                 *
 *    Doropey Vladimir     {Reorx}                                         *
 *    Kulgeyko Denis       {Burzum}                                        *
 *    Andreyanov Aleksandr {Manwe}                                         *
 *    и все остальные, кто советовал и играл в этот MUD                    *
 ***************************************************************************/
#include <jsoncpp/json/json.h>
#include "configurable.h"
#include "weather.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "date.h"
#include "commandtemplate.h"
#include "pcharacter.h"
#include "room.h"
#include "area.h"
#include "roomutils.h"
#include "dlscheduler.h"
#include "dreamland.h"
#include "descriptor.h"

#include "loadsave.h"
#include "act.h"
#include "messengers.h"
#include "screenreader.h"
#include "calendar_utils.h"
#include "bonus.h"
#include "merc.h"
#include "def.h"

#include "messengers.h"
#include "l10n.h"
#include "fenia_utils.h"
#include "lang.h"

#include <fstream>
#include "xmldocument.h"
#include "xmlnode.h"
#include "xmlmultistring.h"
#include "dlfile.h"
#include "logstream.h"
#include "exception.h"
#include "plugin.h"
#include "plugininitializer.h"

PROF(vampire);
BONUS(experience);
BONUS(mana);
BONUS(learning);

// The sun's phase as a room's Fenia onTime key (SUN_DARK..SUN_SET).
const char * sunlight_en [4] = {
    "dark",
    "sunrise",
    "light",
    "sunset"
};

// The part of the day for time and the web clock, indoors too: night,
// dawn, day, dusk by weather_info.sunlight.
static const char * daypart_en [4] = { "night", "dawn", "day", "dusk" };
static const char * daypart_ru [4] = { "ночь", "рассвет", "день", "сумерки" };
static const char * daypart_ua [4] = { "ніч", "світанок", "день", "сутінки" };

const struct season_info season_table [4] = {
    { SEASON_WINTER, "winter", "зима",  "зим|а|ы|е|у|ой|е",  "зимнего",   "winter", "зимового",  "winter", "зими",  'C' },
    { SEASON_SPRING, "spring", "весна", "весн|а|ы|е|у|ой|е", "весеннего", "spring", "весняного", "spring", "весни", 'G' },
    { SEASON_SUMMER, "summer", "лето",  "лет|о|а|у|о|ом|е",  "летнего",   "summer", "літнього",  "summer", "літа",  'R' },
    { SEASON_AUTUMN, "autumn", "осень", "осен|ь|и|и|ь|ью|и", "осеннего",  "autumn", "осіннього", "autumn", "осені", 'Y' },
};

struct month_info {
    const char *name;
    int pressure;
    int sunrise;
    int sunset;
    int season;
    const char *name_en;
    const char *name_ua;
};

const struct month_info month_table [17] = {
  { "Зимы",                   -12,    7, 17, SEASON_WINTER, "Winter",        "Зими" },
  { "Зимнего Волка",          -14,    7, 18, SEASON_WINTER, "Winter Wolf",   "Зимового Вовка" },
  { "Холодного Гиганта",      -14,    7, 18, SEASON_WINTER, "Frost Giant",   "Морозного Велетня" },
  { "Древних Воинств",        -12,    7, 19, SEASON_WINTER, "Ancient Hosts", "Древніх Воїнств" },
  { "Великих Битв",            -8,    6, 19, SEASON_SPRING, "Great Battles", "Великих Битв" },
  { "Весны",                   -4,    5, 19, SEASON_SPRING, "Spring",        "Весни" },
  { "Природы",                  0,    5, 21, SEASON_SPRING, "Nature",        "Природи" },
  { "Тщетности",                4,    5, 22, SEASON_SPRING, "Futility",      "Марноти" },
  { "Дракона",                  8,    4, 22, SEASON_SUMMER, "Dragon",        "Дракона" },
  { "Солнца",                  12,    4, 22, SEASON_SUMMER, "Sun",           "Сонця" },
  { "Жары",                    16,    5, 21, SEASON_SUMMER, "Heat",          "Спеки" },
  { "Битвы",                   12,    5, 20, SEASON_SUMMER, "Battle",        "Битви" },
  { "Темноты",                  8,    6, 20, SEASON_AUTUMN, "Darkness",      "Темряви" },
  { "Тени",                     4,    6, 19, SEASON_AUTUMN, "Shadow",        "Тіні" },
  { "Длинных Теней",            0,    7, 18, SEASON_AUTUMN, "Long Shadows",  "Довгих Тіней" },
  { "Абсолютной Темноты",      -4,    8, 17, SEASON_AUTUMN, "Total Darkness","Цілковитої Темряви" },
  { "Великого Зла",            -8,    8, 17, SEASON_WINTER, "Great Evil",    "Великого Зла" },
};

const int month_table_size = sizeof(month_table) / sizeof(month_info);

const char *        const        day_name        [] =
{
    "Луны", "Быка", "Лжи", "Грома", "Свободы",
    "Великих Богов", "Солнца"
};
const char * const day_name_en [7] =
{
    "the Moon", "the Bull", "Deception", "Thunder", "Freedom",
    "the High Gods", "the Sun"
};
const char * const day_name_ua [7] =
{
    "Місяця", "Бика", "Брехні", "Грому", "Свободи",
    "Вищих Богів", "Сонця"
};

// Weekday name in the viewer's language (RU array kept for context-free make_date).
static const char * day_name_for( lang_t lang, int idx )
{
    switch (lang) {
        case LANG_EN: return day_name_en[idx];
        case LANG_UA: return day_name_ua[idx];
        default:      return day_name[idx];
    }
}

// Month name in the viewer's language, for any month index (the grid draws all).
static const char * month_name_for( lang_t lang, int m )
{
    switch (lang) {
        case LANG_EN: return month_table[m].name_en;
        case LANG_UA: return month_table[m].name_ua;
        default:      return month_table[m].name;
    }
}

// Bonus names are RU-only data (nameRus), so the calendar names each bonus per
// viewer from this table: the colour legend and the screenreader list share it.
static const struct bonus_label {
    const char *key, color, *en, *ru, *ua;
} bonus_labels[] = {
    { "experience",   'c', "more experience for kills",  "больше опыта за убийства",  "більше досвіду за вбивства" },
    { "mana",         'b', "less mana cost",             "меньше расход маны",        "менша витрата мани" },
    { "learning",     'G', "faster skill practice",      "быстрее прокачка умений",   "швидше вивчення умінь" },
    { "black friday", 'D', "lower prices",               "низкие цены",               "нижчі ціни" },
    { "thief skills", 'M', "better thieving skills",     "удачнее воровские навыки",  "вдаліші злодійські навички" },
    { "pet day",      'g', "creatures improve their stats faster", "существа быстрее улучшают параметры", "істоти швидше покращують параметри" },
};

static DLString bonus_name_for( lang_t lang, Bonus *bonus )
{
    for (const auto &b: bonus_labels)
        if (bonus->getName() == b.key)
            return lmsg(lang, b.en, b.ru, b.ua);
    return bonus->getRussianName();
}

// "Colour legend: X: today, X: more experience for kills, ..." three entries a line.
static DLString calendar_legend( lang_t lang )
{
    ostringstream buf;
    buf << lmsg(lang, "{WColour legend{x: ", "{WУсловные обозначения цветом{x: ", "{WКольорові позначення{x: ")
        << endl << "         {RX{x: " << lmsg(lang, "today", "сегодня", "сьогодні");

    int n = 1;
    for (const auto &b: bonus_labels) {
        if (n % 3 == 0)
            buf << "," << endl << "         ";
        else
            buf << ", ";
        buf << "{" << b.color << "X{x: " << lmsg(lang, b.en, b.ru, b.ua);
        n++;
    }
    buf << endl;
    return buf.str();
}

// Season genitive adjective ("of the winter month") in the viewer's language.
static const char * season_adjective( lang_t lang, const season_info &s )
{
    switch (lang) {
        case LANG_EN: return s.adjective_en;
        case LANG_UA: return s.adjective_ua;
        default:      return s.adjective;
    }
}

// Season genitive noun ("the first day of winter") in the viewer's language.
// RU declines the Flexer pad; EN/UA carry explicit forms on the season table.
static DLString season_genitive( lang_t lang, const season_info &s )
{
    switch (lang) {
        case LANG_EN: return s.genitive_en;
        case LANG_UA: return s.genitive_ua;
        default:      return russian_case( s.short_descr, '2' );
    }
}

/*--------------------------------------------------------------------------
 * Ambient weather/time messages, loaded from config/weather.xml.
 *
 * One entry per transition event id (sunrise, precip_start, lightning_start,
 * ...); each holds season-tagged multilingual variants. At a transition the
 * engine picks ONE variant at random for the current season and renders it to
 * every viewer in that viewer's own language. This both adds variety and kills
 * the old RU-only leak into the EN/UA frame. Winter precipitation reads as snow
 * purely through season selection (matching the Fenia snowdrift layer in
 * global/update) -- no rain/snow branch needed here.
 *
 * Reloadable via `plug reload` (see WeatherMessagesLoader below): edit
 * config/weather.xml, reload, no server restart.
 *-------------------------------------------------------------------------*/
class WeatherMessages {
public:
    static WeatherMessages & getThis( )
    {
        static WeatherMessages instance;
        return instance;
    }

    void clear( )
    {
        events.clear( );
    }

    void load( )
    {
        clear( );

        DLFile file( dreamland->getTableDir( ), "config/weather", ".xml" );
        ifstream istr( file.getCPath( ) );
        if (!istr) {
            LogStream::sendError( ) << "weather.xml: cannot open " << file.getPath( ) << endl;
            return;
        }

        try {
            XMLDocument::Pointer doc( NEW );
            doc->load( istr );

            // Find the <weather> root, skipping any leading comment/PI nodes.
            XMLNode::Pointer root;
            for (auto &n: doc->getNodeList( ))
                if (n->getName( ) == "weather") { root = n; break; }
            if (root.isEmpty( ))
                return;

            int count = 0;
            for (auto &ev: root->getNodeList( )) {
                if (ev->getName( ) != "event")
                    continue;
                DLString id = ev->getAttribute( "id" );
                if (id.empty( ))
                    continue;

                vector<Variant> &vars = events[id];
                for (auto &v: ev->getNodeList( )) {
                    if (v->getName( ) != "variant")
                        continue;
                    Variant variant;
                    variant.season = v->getAttribute( "season" );
                    if (variant.season.empty( ))
                        variant.season = "any";
                    for (auto &ln: v->getNodeList( )) {
                        if (ln->getName( ) != "line")
                            continue;
                        lang_t lang = attr2lang( ln->getAttribute( "l" ) );
                        XMLNode::Pointer txt = ln->getFirstNode( );
                        variant.msg[lang] = txt.isEmpty( ) ? DLString::emptyString : txt->getCData( );
                    }
                    vars.push_back( variant );
                    count++;
                }
            }
            LogStream::sendNotice( ) << "weather.xml: " << count << " variants across "
                                     << events.size( ) << " events." << endl;
        }
        catch (const Exception &ex) {
            LogStream::sendError( ) << "weather.xml parse error: " << ex << endl;
        }
    }

    /** One random variant for 'eventId' suited to 'seasonName' (variants tagged
     *  with that season plus season="any"), or 0 when the event has no usable
     *  variants -- the caller then stays silent. */
    const XMLMultiString * pick( const DLString &eventId, const DLString &seasonName ) const
    {
        map<DLString, vector<Variant> >::const_iterator it = events.find( eventId );
        if (it == events.end( ))
            return 0;

        vector<const XMLMultiString *> pool;
        for (auto &v: it->second)
            if (v.season == seasonName || v.season == "any")
                pool.push_back( &v.msg );

        if (pool.empty( ))
            return 0;
        return pool[number_range( 0, (int)pool.size( ) - 1 )];
    }

private:
    struct Variant {
        DLString season;
        XMLMultiString msg;
    };
    map<DLString, vector<Variant> > events;
};

/** Loads config/weather.xml on boot and on every `plug reload`. */
class WeatherMessagesLoader : public Plugin {
public:
    typedef ::Pointer<WeatherMessagesLoader> Pointer;

    virtual void initialization( ) { WeatherMessages::getThis( ).load( ); }
    virtual void destruction( )    { WeatherMessages::getThis( ).clear( ); }
};

PluginInitializer<WeatherMessagesLoader> initWeatherMessagesLoader;

/*--------------------------------------------------------------------------
 * Climate regions, loaded from weather/regions.json.
 *
 * Each region drifts its own pressure on the month table plus its offset,
 * pulls a little toward its neighbours' pressure (fronts), and turns its own
 * sky. The default region's state is weather_info, so anything still reading
 * weather_info sees it. Region states live in core (weather_region_states),
 * so reloading this plugin or the config keeps the weather as it is.
 *-------------------------------------------------------------------------*/
static vector<WeatherRegion> builtin_regions( )
{
    WeatherRegion def;
    def.id = "west";
    def.climate = CLIMATE_NORMAL;
    def.offset = 0;
    def.isDefault = true;
    def.state = &weather_info;
    return vector<WeatherRegion>( 1, def );
}

// Never empty: a missing or broken config leaves the one default region.
static vector<WeatherRegion> regions = builtin_regions( );
// Fronts: each tick a region moves 1/frontDivisor of the way to its
// neighbours' mean pressure. 0 turns fronts off.
static int frontDivisor = 0;
// areaIndexes.size() the area map was built for; OLC can add areas later.
static size_t mappedAreas = (size_t)-1;

static const char * climate_names[] = { "none", "cold", "normal", "hot" };

const char * climate_name( int climate )
{
    if (climate < CLIMATE_NONE || climate > CLIMATE_HOT)
        return "";
    return climate_names[climate];
}

static int climate_lookup( const DLString &name )
{
    for (int c = CLIMATE_NONE; c <= CLIMATE_HOT; c++)
        if (name == climate_names[c])
            return c;
    return CLIMATE_NORMAL;
}

const vector<WeatherRegion> & weather_regions( )
{
    return regions;
}

const WeatherRegion * weather_region_find( const DLString &id )
{
    for (auto &r: regions)
        if (r.id == id)
            return &r;
    return 0;
}

const WeatherRegion * weather_region_of( Room *room )
{
    WEATHER_DATA *state = &weather_at( room );

    for (auto &r: regions)
        if (r.state == state)
            return &r;

    // An area mapped to a region the config no longer has.
    for (auto &r: regions)
        if (r.isDefault)
            return &r;
    return &regions.front( );
}

bool weather_snows( const WeatherRegion *region )
{
    int m = time_info.month;
    bool winter = month_table[m].season == SEASON_WINTER;

    switch (region->climate) {
    case CLIMATE_COLD:
        // Winter plus Long Shadows, Total Darkness and Great Battles.
        return winter || m == 14 || m == 15 || m == 4;
    case CLIMATE_NORMAL:
        return winter;
    default:
        return false;
    }
}

bool weather_visible( Room *room )
{
    return !IS_SET( room->room_flags, ROOM_NO_WEATHER )
           && weather_region_of( room )->climate != CLIMATE_NONE;
}

/** Point every listed area at its region's state in core. */
static void weather_map_areas( )
{
    weather_area_states.clear( );

    for (auto &r: regions) {
        if (r.isDefault)
            continue;

        for (auto &file: r.areas) {
            AreaIndexData *area = get_area_index( file );
            if (area)
                weather_area_states[area] = r.state;
            else if (!areaIndexes.empty( ))
                LogStream::sendWarning( ) << "weather/regions.json: region " << r.id
                                          << " lists unknown area " << file << endl;
        }
    }

    mappedAreas = areaIndexes.size( );
}

/*
 * Boot weather: pressure starts at this month's average, give or take a few,
 * and the sky starts no worse than rain. Storms grow out of the pressure
 * later, so a boot never opens in the middle of one.
 */
static void weather_seed( WEATHER_DATA &w, int offset )
{
    w.change   = 0;
    w.change_  = 0;
    w.avg_mmhg = 1000 + month_table[time_info.month].pressure + offset
                 + dice(1, 5) - dice(1, 5);
    w.mmhg     = w.avg_mmhg;

    if (w.mmhg < 990)
        w.sky = SKY_RAINING;
    else if (w.mmhg < 1010)
        w.sky = SKY_CLOUDY;
    else
        w.sky = SKY_CLOUDLESS;
}

/** A region without weather: still air under a clear sky, forever. */
static void weather_seed_still( WEATHER_DATA &w )
{
    w.change   = 0;
    w.change_  = 0;
    w.avg_mmhg = 1000;
    w.mmhg     = 1000;
    w.sky      = SKY_CLOUDLESS;
}

static void weather_seed_region( WeatherRegion &r )
{
    if (r.climate == CLIMATE_NONE)
        weather_seed_still( *r.state );
    else
        weather_seed( *r.state, r.offset );
    r.state->sunlight = weather_info.sunlight;
}

CONFIGURABLE_LOADED(weather, regions)
{
    vector<WeatherRegion> loaded;
    const Json::Value &list = value["regions"];

    for (unsigned int i = 0; i < list.size( ); i++) {
        const Json::Value &v = list[i];
        WeatherRegion r;

        r.id = v["id"].asString( ).c_str( );
        if (r.id.empty( ))
            continue;

        bool duplicate = false;
        for (auto &other: loaded)
            if (other.id == r.id)
                duplicate = true;
        if (duplicate) {
            LogStream::sendError( ) << "weather/regions.json: duplicate region " << r.id << endl;
            continue;
        }

        r.nameEn = v["name"]["en"].asString( ).c_str( );
        r.nameRu = v["name"]["ru"].asString( ).c_str( );
        r.nameUa = v["name"]["ua"].asString( ).c_str( );
        r.climate = climate_lookup( v["climate"].asString( ).c_str( ) );
        r.offset = v["offset"].asInt( );
        r.isDefault = v["default"].asBool( );
        r.state = 0;

        for (unsigned int n = 0; n < v["neighbours"].size( ); n++)
            r.neighbours.push_back( v["neighbours"][n].asString( ).c_str( ) );
        for (unsigned int a = 0; a < v["areas"].size( ); a++)
            r.areas.push_back( v["areas"][a].asString( ).c_str( ) );

        loaded.push_back( r );
    }

    // Exactly one default region, holding weather_info.
    bool hasDefault = false;
    for (auto &r: loaded) {
        if (r.isDefault && !hasDefault) {
            hasDefault = true;
            r.state = &weather_info;
        }
        else {
            r.isDefault = false;
        }
    }
    if (!hasDefault)
        loaded.insert( loaded.begin( ), builtin_regions( ).front( ) );

    // The others keep their state across a reload; a new one starts fresh.
    for (auto &r: loaded) {
        if (r.isDefault)
            continue;

        bool fresh = weather_region_states.count( r.id ) == 0;
        r.state = &weather_region_states[r.id];
        if (fresh)
            weather_seed_region( r );
    }

    frontDivisor = max( 0, value["front"].asInt( ) );
    regions.swap( loaded );
    weather_map_areas( );
}

static void mmhg_update( WEATHER_DATA &w, int offset )
{
    int diff, d;
    
    if (number_range( 0, 10 * 24 ) == 0) {
        w.avg_mmhg = 1000 + month_table[time_info.month].pressure + offset;
        w.avg_mmhg += dice(1, 5) - dice(1, 5);
    }
    
    diff = w.mmhg > w.avg_mmhg ? -2 : 2;

    w.change += diff * dice(1, 4);
    w.change = URANGE( -12, w.change, 12 );

    if(w.change > 0) {
        if(w.change >= number_range(0, 12*2))
            w.mmhg++;
    } else {
        if(w.change <= -number_range(0, 12*2))
            w.mmhg--;
    }

    d = dice(10, 5) - dice(10, 5);
    
    w.change_ += (d - w.change_) / 2;
    w.change_ = URANGE( -20, w.change_, 20 );
    
    w.change_ = w.change * 8/10;

    w.mmhg += w.change_ * 4/3;
    w.mmhg = URANGE( 960, w.mmhg, 1040 );
}

/*
 * Fronts: every region with weather moves 1/frontDivisor of the way toward
 * its neighbours' mean pressure, all from the same snapshot. The fraction
 * below one mmHg is rolled, so small gaps still pull on average.
 */
static void weather_fronts( )
{
    if (frontDivisor <= 0)
        return;

    vector<int> delta( regions.size( ), 0 );

    for (size_t i = 0; i < regions.size( ); i++) {
        const WeatherRegion &r = regions[i];
        if (r.climate == CLIMATE_NONE)
            continue;

        int sum = 0, n = 0;
        for (auto &id: r.neighbours) {
            const WeatherRegion *nb = weather_region_find( id );
            if (nb == 0 || nb->climate == CLIMATE_NONE || nb == &r)
                continue;
            sum += nb->state->mmhg;
            n++;
        }
        if (n == 0)
            continue;

        int total = sum - n * r.state->mmhg;
        int den = n * frontDivisor;
        int step = total / den;
        int rem = total % den;
        if (rem != 0 && number_range( 1, den ) <= abs( rem ))
            step += rem > 0 ? 1 : -1;
        delta[i] = step;
    }

    for (size_t i = 0; i < regions.size( ); i++)
        if (delta[i] != 0)
            regions[i].state->mmhg = URANGE( 960, regions[i].state->mmhg + delta[i], 1040 );
}

DLString season()
{
    int this_season = month_table[time_info.month].season;
    return season_table[this_season].name;
}

bool season_is_winter( )
{
    return month_table[time_info.month].season == SEASON_WINTER;
}

/*
 * Broadcast one ambient weather/time transition to every eligible outdoor
 * player, each in their own language, using a random variant from
 * config/weather.xml. 'noFlag' is the room flag that suppresses this class of
 * message (ROOM_NO_WEATHER for sky, ROOM_NO_TIME for daylight). A sky event
 * names its region: only players in that region hear it, and the variant
 * follows the region's snow, not the calendar. Silent if the event has no
 * variants configured.
 */
static void weather_broadcast( const DLString &eventId, int noFlag, const WeatherRegion *region = 0 )
{
    DLString seasonKey = season( );
    if (region) {
        // Snow reads through the winter variants. A region with rain in
        // winter takes the autumn ones: cold rain, not snow.
        if (weather_snows( region ))
            seasonKey = "winter";
        else if (seasonKey == "winter")
            seasonKey = "autumn";
    }

    const XMLMultiString *msg = WeatherMessages::getThis( ).pick( eventId, seasonKey );
    if (msg == 0)
        return;

    for (Descriptor *d = descriptor_list; d != 0; d = d->next) {
        if (d->connected != CON_PLAYING)
            continue;

        Character *ch = d->character;
        if (ch
            && RoomUtils::isOutside( ch )
            && IS_AWAKE( ch )
            && !IS_SET( ch->in_room->room_flags, noFlag )
            && (region == 0 || weather_region_of( ch->in_room ) == region))
        {
            ch->send_to( msg->getForLang( viewerLang( ch ) ) + "\r\n" );
        }
    }
}

/*
 * Daytime change
 */
void sunlight_update( )
{
    DLString lightEvent;
    DLString calByLang[LANG_MAX];   // calendar rollover text, one build per viewer language
    DLString bonusByLang[LANG_MAX]; // new-day bonus report, one build per viewer language
    int this_season = month_table[time_info.month].season;
    int this_day = time_info.day;
    int this_month = time_info.month;
    int this_year = time_info.year;

    dreamland->setWorldTime( dreamland->getWorldTime( ) + 1 );
    dreamland->save(false); // Save configuration XML to disk.
    ++time_info.hour;

    if (time_info.hour == month_table[time_info.month].sunrise) {
        weather_info.sunlight = SUN_RISE;
        lightEvent = "sunrise";
    }
    else if (time_info.hour == month_table[time_info.month].sunrise + 1) {
        weather_info.sunlight = SUN_LIGHT;
        lightEvent = "day_begin";
    }
    else if (time_info.hour == month_table[time_info.month].sunset) {
        weather_info.sunlight = SUN_SET;
        lightEvent = "sunset";
    }
    else if (time_info.hour == month_table[time_info.month].sunset + 1) {
        weather_info.sunlight = SUN_DARK;
        lightEvent = "night_begin";
    }

    if (time_info.hour == 24) {
        time_info.hour = 0;
        time_info.day++;
    }
    
    if (time_info.day >= 35) {
        time_info.day = 0;
        time_info.month++;
    } 

    if (time_info.month >= 17) {
        time_info.month = 0;
        time_info.year++;
    }
    
    // Calendar rollover, assembled once per language and dispatched per viewer below.
    if (this_day != time_info.day) {
        for (int lg = 0; lg < LANG_MAX; lg++) {
            lang_t vl = (lang_t)lg;
            calByLang[lg] += fmt(0, lmsg(vl,
                                 "Midnight. The day of %s begins.",
                                 "Полночь. Начинается день %s.",
                                 "Північ. Починається день %s."),
                             day_name_for(vl, time_info.day % 7));
            calByLang[lg] += "\r\n";
        }
    }

    if (this_month != time_info.month) {
        const struct month_info &month = month_table[time_info.month];
        const struct season_info &season = season_table[month.season];
        for (int lg = 0; lg < LANG_MAX; lg++) {
            lang_t vl = (lang_t)lg;
            DLString line = fmt(0, lmsg(vl,
                                "Today is the first day of the month of %s",
                                "Сегодня первый день месяца %s",
                                "Сьогодні перший день місяця %s"),
                            calendar_month(vl).c_str());
            if (this_season != month.season) {
                DLString colored = "{";
                colored += season.color;
                colored += season_genitive(vl, season);
                colored += "{x";
                line += fmt(0, lmsg(vl,
                                " and the first day of %s!",
                                " и первый день %s!",
                                " і перший день %s!"),
                            colored.c_str());
            }
            else if (this_year != time_info.year) {
                line += lmsg(vl,
                             " and {Ca new year{x!",
                             " и {Cновый год{x!",
                             " і {Cновий рік{x!");
            }
            else {
                line += ".";
            }
            calByLang[lg] += line + "\r\n";
        }
    }

    // New day's bonus: render it once per language for the per-viewer in-game
    // broadcast below, and relay the English variant to Discord. (Building it
    // only in English and reusing that for the in-game loop leaked English to
    // RU/UA players.)
    if (this_day != time_info.day) {
        for (int lg = LANG_MIN; lg < LANG_MAX; lg++) {
            ostringstream bonus_buf;
            {
                // reportTime(0) has no recipient, so it resolves the render
                // language through viewerLang() -- pin it per iteration.
                ForcedViewerLang forced((lang_t)lg);
                for (int bn = 0; bn < bonusManager->size(); bn++) {
                    Bonus *bonus = bonusManager->find(bn);
                    if (bonus->isActive(0, time_info))
                        bonus->reportTime(0, bonus_buf);
                }
            }
            bonusByLang[lg] = bonus_buf.str();
        }

        if (!bonusByLang[LANG_EN].empty())
            send_discord_bonus(bonusByLang[LANG_EN]);
    }

    // Daylight transition -> random multilingual variant from weather.xml,
    // rendered to each outdoor viewer in their own language.
    if (!lightEvent.empty()) {
        for (auto &r: regions)
            r.state->sunlight = weather_info.sunlight;
        weather_broadcast(lightEvent, ROOM_NO_TIME);
    }

    // Calendar rollover + new-day bonus -> each viewer's own language. Sent to
    // every awake player in a non-timeless room, indoors included, as before.
    bool newYear = this_year != time_info.year;

    for (Descriptor *d = descriptor_list; d != 0; d = d->next) {
        if (d->connected != CON_PLAYING)
            continue;

        Character *ch = d->character;
        if (ch && newYear)
            achievement( ch, "happy_new_year" );

        if (ch
            && IS_AWAKE(ch)
            && !IS_SET(ch->in_room->room_flags, ROOM_NO_TIME))
        {
            DLString out = calByLang[viewerLang(ch)];
            out += bonusByLang[viewerLang(ch)];
            if (!out.empty())
                ch->send_to(out);
        }
    }

    DLString newTime;
    if (!lightEvent.empty()) {
        if (weather_info.sunlight >= SUN_DARK && weather_info.sunlight <= SUN_SET)
            newTime = sunlight_en[weather_info.sunlight];
    }

    // By index: a trigger may open a private copy, which appends to
    // roomInstances and may move it.
    for (size_t i = 0; i < roomInstances.size( ); i++) {
        Room *r = roomInstances[i];
        FENIA_VOID_CALL(r, "Time", "s", newTime.c_str( ));
    }
}

DLString daypart( lang_t lang )
{
    if (weather_info.sunlight < SUN_DARK || weather_info.sunlight > SUN_SET)
        return DLString::emptyString;

    switch (lang) {
        case LANG_EN: return daypart_en[weather_info.sunlight];
        case LANG_UA: return daypart_ua[weather_info.sunlight];
        default:      return daypart_ru[weather_info.sunlight];
    }
}

/*
 * One tick of a region's sky on its pressure. Returns the weather.xml event
 * id of the change, or empty when the sky holds.
 */
static DLString sky_update( WEATHER_DATA &w )
{
    DLString skyEvent;

    switch ( w.sky )
    {
    default:
        bug( "Weather_update: bad sky %d.", w.sky );
        w.sky = SKY_CLOUDLESS;
        break;

    case SKY_CLOUDLESS:
        if ( w.mmhg <  990
                || ( w.mmhg < 1010 && number_bits( 2 ) == 0 ) )
        {
            skyEvent = "clouds_gather";
            w.sky = SKY_CLOUDY;
        }
        break;

    case SKY_CLOUDY:
        if ( w.mmhg <  970
                || ( w.mmhg <  990 && number_bits( 2 ) == 0 ) )
        {
            skyEvent = "precip_start";
            w.sky = SKY_RAINING;
        }

        if ( w.mmhg > 1030 && number_bits( 2 ) == 0 )
        {
            skyEvent = "clouds_clear";
            w.sky = SKY_CLOUDLESS;
        }
        break;

    case SKY_RAINING:
        if ( w.mmhg <  970 && number_bits( 2 ) == 0 )
        {
            skyEvent = "lightning_start";
            w.sky = SKY_LIGHTNING;
        }

        if ( w.mmhg > 1030
                || ( w.mmhg > 1010 && number_bits( 2 ) == 0 ) )
        {
            skyEvent = "precip_stop";
            w.sky = SKY_CLOUDY;
        }
        break;

    case SKY_LIGHTNING:
        if ( w.mmhg > 1010
                || ( w.mmhg >  990 && number_bits( 2 ) == 0 ) )
        {
            skyEvent = "storm_ease";
            w.sky = SKY_RAINING;
            break;
        }
        break;
    }

    return skyEvent;
}

/*
 * Weather change: every region with weather drifts its pressure, fronts pull
 * neighbours together, then each sky turns and tells its own players.
 * A region without weather never changes and never speaks.
 */
void weather_update( )
{
    if (mappedAreas != areaIndexes.size( ))
        weather_map_areas( );

    for (auto &r: regions)
        if (r.climate != CLIMATE_NONE)
            mmhg_update( *r.state, r.offset );

    weather_fronts( );

    // Sky transition -> random multilingual variant from weather.xml, rendered
    // to each outdoor viewer of the region in their own language.
    for (auto &r: regions) {
        if (r.climate == CLIMATE_NONE)
            continue;

        DLString skyEvent = sky_update( *r.state );
        if (!skyEvent.empty( ))
            weather_broadcast( skyEvent, ROOM_NO_WEATHER, &r );
    }
}


DLString time_of_day( )
{
    if ((time_info.hour > 16) && (time_info.hour < 24))
        return "вечера";
    if (time_info.hour < 4)
        return "ночи";
    if ((time_info.hour > 3) && (time_info.hour < 12))
        return "утра";
    if ((time_info.hour > 11) && (time_info.hour < 17))
        return "дня";
    return DLString::emptyString;
}

DLString time_of_day( lang_t lang )
{
    // RU/UA use a genitive daypart ("5 утра"); EN pairs the 12h clock with am/pm ("5 am").
    bool morning = (time_info.hour > 3)  && (time_info.hour < 12); // утра
    bool day     = (time_info.hour > 11) && (time_info.hour < 17); // дня
    bool evening = (time_info.hour > 16) && (time_info.hour < 24); // вечера
    bool night   = (time_info.hour < 4);                           // ночи

    if (lang == LANG_EN) {
        if (morning || night) return "am";
        if (day || evening)   return "pm";
        return DLString::emptyString;
    }

    if (lang == LANG_UA) {
        if (evening) return "вечора";
        if (night)   return "ночі";
        if (morning) return "ранку";
        if (day)     return "дня";
        return DLString::emptyString;
    }

    return time_of_day();
}

int hour_of_day( )
{
    return (time_info.hour % 12 == 0) ? 12 : time_info.hour % 12;
}

DLString calendar_month( )
{
    return month_table[time_info.month].name;
}

DLString calendar_month( lang_t lang )
{
    const month_info &month = month_table[time_info.month];
    switch (lang) {
        case LANG_EN: return month.name_en;
        case LANG_UA: return month.name_ua;
        default:      return month.name;
    }
}

void make_date( ostringstream &buf )
{
    int day = time_info.day + 1;
    
    buf << hour_of_day( ) << " " << time_of_day( ) << ", " 
        << "День: " << day_name[day % 7] << ", " << day << "й, "
        << "Месяц " << calendar_month( ) << ", "
        << "Год " << time_info.year << ".";
}

CMDRUN( time )
{
    if (IS_SET(ch->in_room->room_flags, ROOM_NO_TIME)) {
        ch->pecho( _("Похоже, в этом месте время остановило свой ход.") );
        return;
    }

    lang_t lang = viewerLang(ch);
    ostringstream buf;

    // Hour and part of the day, indoors too.
    buf << fmt(0, lmsg(lang,
                   "It is now %d %s, %s. ",
                   "Сейчас %d %s, %s. ",
                   "Зараз %d %s, %s. "),
               hour_of_day(), time_of_day(lang).c_str(), daypart(lang).c_str());

    // Day of the week, day, season, month, year.
    int day = time_info.day + 1;
    const month_info &month = month_table[time_info.month];
    const season_info &season = season_table[month.season];

    buf << fmt(0, lmsg(lang,
                   "Today is the day of %s, day %d of the %s month of %s, year %d.",
                   "Сегодня день %s, %dй день %s месяца %s, года %d.",
                   "Сьогодні день %s, %dй день %s місяця %s, року %d."),
               day_name_for(lang, day % 7),
               day,
               season_adjective(lang, season),
               calendar_month(lang).c_str(),
               time_info.year) << endl;

    if (ch->is_npc())
        return;

    PCharacter *pch = ch->getPC();

    if (ch->getProfession( ) == prof_vampire && weather_info.sunlight == SUN_DARK)
        buf << lmsg(lang,
                    "Time to {rkill{x, {Dcreature of the night{x!",
                    "Время {rубивать{x, {Dсоздание ночи{x!",
                    "Час {rвбивати{x, {Dстворіння ночі{x!") << endl;

    for (int bn = 0; bn < bonusManager->size(); bn++) {
        Bonus *bonus = bonusManager->find(bn);
        if (bonus->isActive(pch, time_info))
            bonus->reportTime(pch, buf);
    }
    ch->send_to(buf);

    if (ch->is_immortal( )) 
        ch->pecho( _("Мир Мечты загружен %s\r\nСистемное время: %s"),
                    Date::getTimeAsString( dreamland->getBootTime( ) ).c_str( ),
                    Date::getTimeAsString( dreamland->getCurrentTime( ) ).c_str( ) );
}

CMDRUN( weather )
{
    if (!weather_visible(ch->in_room)) {
        ch->pecho( _("Похоже, в этом месте погода всегда одинаковая.") );
        return;
    }

    if ( !RoomUtils::isOutside(ch) )
    {
        ch->pecho(_("В помещении погоду не видно -- попробуй выйти наружу!"));
        return;
    }

    lang_t lang = viewerLang(ch);
    const WEATHER_DATA &w = weather_at(ch->in_room);

    // Sky condition, indexed by the room's sky
    // (0 cloudless, 1 cloudy, 2 raining, 3 lightning).
    static const char * const sky_ru[4] = { "ясное", "облачное", "дождливое", "во вспышках молний" };
    static const char * const sky_en[4] = { "clear", "cloudy", "rainy", "flashing with lightning" };
    static const char * const sky_ua[4] = { "ясне", "хмарне", "дощове", "у спалахах блискавок" };
    const char *sky;
    switch (lang) {
        case LANG_EN: sky = sky_en[w.sky]; break;
        case LANG_UA: sky = sky_ua[w.sky]; break;
        default:      sky = sky_ru[w.sky]; break;
    }

    // Wind, chosen by season and pressure trend.
    const char *wind;
    int season = month_table[time_info.month].season;
    if (w.change >= 0) {
        if (season == SEASON_SUMMER)
            wind = lmsg(lang, "warm summer", "теплый летний", "теплий літній");
        else if (season == SEASON_SPRING)
            wind = lmsg(lang, "warm spring", "теплый весенний", "теплий весняний");
        else
            wind = lmsg(lang, "warm southern", "теплый южный", "теплий південний");
    }
    else {
        if (season == SEASON_WINTER)
            wind = lmsg(lang, "cold winter", "холодный зимний", "холодний зимовий");
        else if (season == SEASON_AUTUMN)
            wind = lmsg(lang, "piercing autumn", "пронизывающий осенний", "пронизливий осінній");
        else if (season == SEASON_SPRING)
            wind = lmsg(lang, "cool spring", "прохладный весенний", "прохолодний весняний");
        else
            wind = lmsg(lang, "sharp northern", "резкий северный", "різкий північний");
    }

    ch->pecho( lmsg(lang,
                   "The sky is %s and a %s wind blows.",
                   "Небо %s и дует %s ветер.",
                   "Небо %s і дує %s вітер."),
               sky, wind );

    const WeatherRegion *region = weather_region_of(ch->in_room);
    ch->pecho( lmsg(lang, "Region: %s.", "Край: %s.", "Край: %s."),
               lmsg(lang, region->nameEn.c_str(), region->nameRu.c_str(), region->nameUa.c_str()) );
}


/*
 * Set time and weather on world startup
 */
void weather_init( )
{
    long lhour, lday, lmonth;

    lhour                = dreamland->getWorldTime( );

    if ( lhour == 0 )
    {
            lhour = ( dreamland->getCurrentTime( ) - 650336715)
                    / (PULSE_TICK / dreamland->getPulsePerSecond( ));

            dreamland->setWorldTime( lhour );
            dreamland->save(false);
    }

    time_info.hour        = lhour  % 24;

    lday                = lhour  / 24;
    time_info.day        = lday   % 35;

    lmonth                = lday   / 35;
    time_info.month        = lmonth % 17;

    time_info.year        = lmonth / 17;

    if (time_info.hour < month_table[time_info.month].sunrise) 
        weather_info.sunlight = SUN_DARK;
    else if (time_info.hour < month_table[time_info.month].sunrise + 1) 
        weather_info.sunlight = SUN_RISE;
    else if (time_info.hour < month_table[time_info.month].sunset) 
        weather_info.sunlight = SUN_LIGHT;
    else if (time_info.hour < month_table[time_info.month].sunset + 1) 
        weather_info.sunlight = SUN_SET;
    else
        weather_info.sunlight = SUN_DARK;

    if (mappedAreas != areaIndexes.size( ))
        weather_map_areas( );

    for (auto &r: regions)
        weather_seed_region( r );

    if(DLScheduler::getThis()->getCurrentTick( ) == 0) {
	// Since this is happening on the world startup, let's notify users
	// the world is up!
	// Discord is English, Telegram is Ukrainian.
	send_to_discord_stream(DLString(":green_circle: ") + "Dreamland has restarted and is ready to play, wheeeee!");
	send_telegram("Світ Мрії перезапустився і готовий до гри, уііііі!");
    }
}

/*--------------------------------------------------------------------------
 * Calendar and bonuses.
 *-------------------------------------------------------------------------*/
struct Calendar {
    Calendar(PCharacter *ch) {
        this->ch = ch;
        this->lang = viewerLang(ch);
    }

    void draw(ostringstream &out) {
        buf.str().clear();

        for (int season = 0; season < 4; season++) {
            draw_divider();

            for (int month = season*4; month < season*4 + 4; month++) 
                draw_month_name(month);
            
            for (int week = 0; week < 5; week++) {
                for (int month = 0; month < 4; month++) 
                    draw_week(week, season*4 + month);
                
                buf << endl;
            }
        }

        draw_divider();
        draw_month_name(month_table_size-1);
        for (int week = 0; week < 5; week++) 
            draw_week(week, month_table_size-1);
        
        buf << "{D--------------------+{x" << endl;
        out << buf.str();
    }

    // Plain-text calendar for screenreader users. Lists today's date, the
    // bonuses currently in effect (with days remaining for time-bound ones
    // like altar bonuses), and the next 35 days of upcoming bonuses.
    void draw_screenreader(ostringstream &out)
    {
        long today = day_of_epoch(time_info);

        out << fmt(0, lmsg(lang,
                       "Today is day %d of the month of %s, year %d.",
                       "Сегодня -- %d число месяца %s, год %d.",
                       "Сьогодні -- %d число місяця %s, рік %d."),
                   time_info.day + 1,
                   month_name_for(lang, time_info.month),
                   time_info.year)
            << endl << endl;

        // Active bonuses today.
        ostringstream active;
        for (int bn = 0; bn < bonusManager->size(); bn++) {
            Bonus *bonus = bonusManager->find(bn);
            if (!bonus->isActive(ch, time_info))
                continue;

            active << "  -- " << bonus_name_for(lang, bonus);

            PCBonusData &data = ch->getBonuses().get(bn);
            if (data.start <= today && today <= data.end) {
                long days_left = data.end - today;
                int end_day   = data.end % 35;
                int end_month = (data.end / 35) % 17;
                if (days_left == 0) {
                    active << lmsg(lang, " (until the end of the day)", " (до конца дня)", " (до кінця дня)");
                } else {
                    active << fmt(ch, _(": осталось %1$d дн%1$Iень|я|ей (до %2$d числа месяца %3$s)"),
                                  (int)days_left, end_day + 1, month_name_for(lang, end_month));
                }
            } else {
                active << lmsg(lang, " (global, active today for everyone)",
                                     " (общий, действует сегодня для всех)",
                                     " (загальний, діє сьогодні для всіх)");
            }
            active << "." << endl;
        }

        if (active.tellp() > 0)
            out << lmsg(lang, "Active bonuses:", "Активные бонусы:", "Активні бонуси:")
                << endl << active.str() << endl;
        else
            out << lmsg(lang, "No bonuses are active today.",
                              "Сегодня нет активных бонусов.",
                              "Сьогодні немає активних бонусів.")
                << endl << endl;

        // Upcoming bonuses in the next 35 days.
        ostringstream upcoming;
        for (int bn = 0; bn < bonusManager->size(); bn++) {
            Bonus *bonus = bonusManager->find(bn);
            if (bonus->isActive(ch, time_info))
                continue;

            for (int days_ahead = 1; days_ahead <= 35; days_ahead++) {
                long fut = today + days_ahead;
                struct time_info_data future_ti;
                future_ti.day   = fut % 35;
                future_ti.month = (fut / 35) % 17;
                future_ti.year  = fut / (35 * 17);
                future_ti.hour  = time_info.hour;

                if (!bonus->isActive(ch, future_ti))
                    continue;

                upcoming << "  -- " << bonus_name_for(lang, bonus)
                         << fmt(ch, _(": через %1$d дн%1$Iень|я|ей (%2$d числа месяца %3$s)"),
                                days_ahead,
                                future_ti.day + 1,
                                month_name_for(lang, future_ti.month))
                         << "." << endl;
                break;
            }
        }

        if (upcoming.tellp() > 0)
            out << lmsg(lang, "Upcoming bonuses:", "Ближайшие бонусы:", "Найближчі бонуси:")
                << endl << upcoming.str();
    }

protected:
    PCharacter *ch;
    lang_t lang;
    ostringstream buf;

    void draw_divider()
    {
        buf << "{D--------------------+--------------------+--------------------+--------------------" << endl;
    }

    char day_color(int day, int month)
    {
        struct time_info_data ti;
        ti.day = day;
        ti.month = month;
        ti.year = time_info.year;

        if (day == time_info.day && month == time_info.month)
            return 'R';
        
        for (int bn = 0; bn < bonusManager->size(); bn++) {
            Bonus *bonus = bonusManager->find(bn);
            if (bonus->isActive(ch, ti))
                return bonus->getColor();
        }
        return 'x';
    }

    void draw_day(int day, int month)
    {
        char color = day_color(day, month);
        if (color != 'x')
            buf << "{" << color;

        buf << fmt(0, "%2d", day+1);

        if (color != 'x')
            buf << "{x";

        if (day%7 != 6)
            buf << " ";
    }

    void draw_week(int week, int month)
    {
        for (int day = 0; day < 7; day++) 
            draw_day((week*7+day), month);

        if ((month+1)%4 != 0)
            buf << "{D|{x";

        if (month == month_table_size - 1)
            buf << endl;
    }

    void draw_month_name(int m)
    {
        const month_info &month = month_table[m];
        buf << " {" << season_table[month.season].color << fmt(0, "%-18s", month_name_for(lang, m));

        if ((m+1)%4 != 0)
            buf << "{D|{x";
        else
            buf << "{x" << endl;

        if (m == month_table_size - 1)
            buf << endl;
    }
};

CMDRUN( calendar )
{
    if (ch->is_npc())
        return;

    PCharacter *pch = ch->getPC();
    lang_t lang = viewerLang(ch);
    ostringstream buf;
    Calendar calendar(pch);

    if (uses_screenreader(pch)) {
        calendar.draw_screenreader(buf);
    } else {
        calendar.draw(buf);
        buf << calendar_legend(lang);
    }
    ch->send_to(buf);
}

