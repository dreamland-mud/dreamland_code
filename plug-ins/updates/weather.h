/* $Id: weather.h,v 1.1.2.2 2008/02/23 13:41:51 rufina Exp $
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
#ifndef __WEATHER_H__
#define __WEATHER_H__

#include <sstream>
#include <vector>
#include "dlstring.h"
#include "lang.h"
using namespace std;

class Room;
struct weather_data;

void sunlight_update( );
void weather_update( );
void weather_init( );
void make_date( ostringstream & );
DLString time_of_day( );
DLString time_of_day( lang_t lang );
int hour_of_day( );
DLString daypart( lang_t lang );
DLString calendar_month( );
DLString calendar_month( lang_t lang );

enum{
    SEASON_WINTER = 0,
    SEASON_SPRING,
    SEASON_SUMMER,
    SEASON_AUTUMN
};

struct season_info {
    int number;
    const char *name;         // EN season key, e.g. "winter"
    const char *rname;         // RU nominative, e.g. "зима"
    const char *short_descr;   // RU Flexer pad for russian_case()
    const char *adjective;     // RU genitive adjective, e.g. "зимнего"
    const char *adjective_en;  // EN attributive, e.g. "winter"
    const char *adjective_ua;  // UA genitive adjective, e.g. "зимового"
    const char *genitive_en;   // EN genitive noun, e.g. "winter"
    const char *genitive_ua;   // UA genitive noun, e.g. "зими"
    char color;
};

extern const struct season_info season_table [];

/** Return English name of the current season. */
DLString season();

/** True in the calendar's winter months. Snow is per region: weather_snows(). */
bool season_is_winter( );

/*
 * Climate regions (config weather/regions.json). Each region has its own
 * pressure and sky, drifting on the month table plus the region's offset.
 */
enum {
    CLIMATE_NONE = 0,   // no weather: the sky never changes, nothing falls
    CLIMATE_COLD,       // snow from Long Shadows to Great Battles
    CLIMATE_NORMAL,     // snow in the winter months
    CLIMATE_HOT         // never snow, winter rain
};

struct WeatherRegion {
    DLString id;
    DLString nameEn, nameRu, nameUa;
    int climate;
    int offset;                 // pressure offset on the month table
    vector<DLString> neighbours;
    vector<DLString> areas;     // area file names, e.g. "newthalos.are"
    bool isDefault;             // unlisted areas; its state is weather_info
    struct weather_data *state;
};

/** The region a room belongs to: its area's region, or the default one. */
const WeatherRegion * weather_region_of( Room *room );
/** A region by id, or 0. */
const WeatherRegion * weather_region_find( const DLString &id );
/** All regions, the default one included. */
const vector<WeatherRegion> & weather_regions( );
/** Climate key as written in regions.json: none, cold, normal, hot. */
const char * climate_name( int climate );
/** True when precipitation in the region falls as snow this month. */
bool weather_snows( const WeatherRegion *region );
/** False in a no_weather room or a region without weather. */
bool weather_visible( Room *room );

#endif
