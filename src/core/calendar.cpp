#include "calendar.h"
#include "room.h"

TIME_INFO_DATA time_info;
WEATHER_DATA weather_info;

std::map<DLString, WEATHER_DATA> weather_region_states;
std::map<AreaIndexData *, WEATHER_DATA *> weather_area_states;

WEATHER_DATA & weather_at( Room *room )
{
    if (room) {
        auto it = weather_area_states.find( room->areaIndex( ) );
        if (it != weather_area_states.end( ))
            return *it->second;
    }

    return weather_info;
}
