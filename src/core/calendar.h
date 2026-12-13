#ifndef CALENDAR_H
#define CALENDAR_H

#include <map>
#include "dlstring.h"

class Room;
struct AreaIndexData;

/*
 * Time and weather stuff.
 */
#define SUN_DARK                    0
#define SUN_RISE                    1
#define SUN_LIGHT                   2
#define SUN_SET                     3

#define SKY_CLOUDLESS               0
#define SKY_CLOUDY                  1
#define SKY_RAINING                 2
#define SKY_LIGHTNING               3

struct time_info_data
{
    int hour;
    int day;
    int month;
    int year;
};

struct weather_data
{
    int mmhg;
    int avg_mmhg;
    int change;
    int change_;
    int sky;
    int sunlight;
};

typedef struct time_info_data TIME_INFO_DATA;
typedef struct weather_data WEATHER_DATA;

extern TIME_INFO_DATA time_info;
extern WEATHER_DATA weather_info;

/*
 * Climate regions (updates plugin, weather/regions.json). Each region keeps
 * its own pressure and sky. The default region's state is weather_info
 * itself, so code that reads weather_info sees the default region. Sunlight
 * is one for the world: read it from weather_info. The states live in core,
 * not in the plugin, so a plugin reload keeps the weather.
 */
/** States of the non-default regions, by region id. */
extern std::map<DLString, WEATHER_DATA> weather_region_states;
/** Area prototype -> its region's state. Unlisted areas see weather_info. */
extern std::map<AreaIndexData *, WEATHER_DATA *> weather_area_states;

/** The weather a room sees: its area's region, or weather_info. */
WEATHER_DATA & weather_at( Room *room );

#endif
