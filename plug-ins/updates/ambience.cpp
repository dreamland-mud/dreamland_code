/*
 * MSP ambience: looping background sound for every player with sound on.
 *
 * Once a second each playing connection gets its set of layers (weather,
 * city by day or night, birds or crickets, desert, air, cave, dungeon,
 * stream, sea, underwater, campfire) and its fight music recomputed, and only
 * a change goes out. An area listed in sound/ambience.json plays its own
 * track instead of the place layers (Mausoleum: a crypt drone). Any fight
 * plays music/fight. The web client mixes every layer and takes them as one
 * 'ambience' frame; a telnet MSP client has a single music channel, so it
 * gets one !!MUSIC track picked by priority: music, area track, layers.
 */
#include <map>
#include <vector>
#include <algorithm>
#include <string.h>
#include <jsoncpp/json/json.h>

#include "update.h"
#include "weather.h"
#include "msp.h"
#include "descriptor.h"
#include "character.h"
#include "room.h"
#include "area.h"
#include "configurable.h"
#include "logstream.h"
#include "roomutils.h"
#include "move_utils.h"
#include "dreamland.h"
#include "merc.h"
#include "def.h"

/* Area file name ("mausoleum.are") -> its own ambient track. */
static std::map<DLString, DLString> areaTracks;

CONFIGURABLE_LOADED(sound, ambience)
{
    std::map<DLString, DLString> tracks;
    const Json::Value &areas = value["areas"];

    if (areas.isObject( ))
        for (const auto &file: areas.getMemberNames( )) {
            // The client plays it on the background bus: refuse a stray
            // music/ or effect slot, it would loop at the wrong volume.
            DLString track = areas[file].isString( ) ? areas[file].asString( ) : "";
            if (track.find( "ambient/" ) != 0) {
                LogStream::sendError( ) << "sound/ambience: skipping '" << file << "', track '" << track << "' is not ambient/..." << endl;
                continue;
            }
            tracks[file] = track;
        }

    areaTracks = tracks;
}

namespace {

enum {
    LAYER_AIR         = 1 << 0,
    LAYER_BIRDS       = 1 << 1,
    LAYER_CAVE        = 1 << 2,
    LAYER_CITY        = 1 << 3,
    LAYER_CITY_NIGHT  = 1 << 4,
    LAYER_CRICKETS    = 1 << 5,
    LAYER_DESERT      = 1 << 6,
    LAYER_DUNGEON     = 1 << 7,
    LAYER_FIRE        = 1 << 8,
    LAYER_RAIN        = 1 << 9,
    LAYER_SEA         = 1 << 10,
    LAYER_STREAM      = 1 << 11,
    LAYER_THUNDER     = 1 << 12,
    LAYER_UNDERWATER  = 1 << 13,
    LAYER_WIND        = 1 << 14,
    LAYER_WIND_FOREST = 1 << 15,
};

struct LayerName {
    int bit;
    const char *name;
};

/* Alphabetical, so the web frame's list comes out sorted. */
const LayerName layerNames[] = {
    { LAYER_AIR,         "ambient/air" },
    { LAYER_BIRDS,       "ambient/birds" },
    { LAYER_CAVE,        "ambient/cave" },
    { LAYER_CITY,        "ambient/city" },
    { LAYER_CITY_NIGHT,  "ambient/city_night" },
    { LAYER_CRICKETS,    "ambient/crickets" },
    { LAYER_DESERT,      "ambient/desert" },
    { LAYER_DUNGEON,     "ambient/dungeon" },
    { LAYER_FIRE,        "ambient/fire" },
    { LAYER_RAIN,        "ambient/rain" },
    { LAYER_SEA,         "ambient/sea" },
    { LAYER_STREAM,      "ambient/stream" },
    { LAYER_THUNDER,     "ambient/thunder" },
    { LAYER_UNDERWATER,  "ambient/underwater" },
    { LAYER_WIND,        "ambient/wind" },
    { LAYER_WIND_FOREST, "ambient/wind_forest" },
};

/* Telnet's single channel plays the layer that says the most about where the
 * player is. Thunder is a crack over the rain loop, meaningless alone. */
const LayerName telnetOrder[] = {
    { LAYER_RAIN,        "ambient/rain" },
    { LAYER_UNDERWATER,  "ambient/underwater" },
    { LAYER_CITY,        "ambient/city" },
    { LAYER_CITY_NIGHT,  "ambient/city_night" },
    { LAYER_CAVE,        "ambient/cave" },
    { LAYER_DUNGEON,     "ambient/dungeon" },
    { LAYER_SEA,         "ambient/sea" },
    { LAYER_STREAM,      "ambient/stream" },
    { LAYER_AIR,         "ambient/air" },
    { LAYER_DESERT,      "ambient/desert" },
    { LAYER_WIND_FOREST, "ambient/wind_forest" },
    { LAYER_WIND,        "ambient/wind" },
    { LAYER_BIRDS,       "ambient/birds" },
    { LAYER_CRICKETS,    "ambient/crickets" },
    { LAYER_FIRE,        "ambient/fire" },
};

const char *FIGHT_MUSIC = "music/fight";
const char *NO_MUSIC = "";

/* Seconds the music outlives the fight: a pause for a round (a flee, a
 * re-target) should not cut the track off and restart it. */
const time_t FIGHT_HOLD = 6;

/* Nothing sent yet: differs from every real layer mask, so the first pass
 * after a connect, a handshake or a plugin reload always sends. */
const int MASK_UNKNOWN = -1;

struct AmbienceState {
    int mask;           // layers last sent
    const char *music;  // track last sent, one of the *_MUSIC constants
    time_t fightUntil;  // fight music holds until then
    unsigned long pass; // last pass that saw this connection eligible
    DLString area;      // area track last sent, empty for none
};

/* The room's area track, or empty. Private copies share the prototype's
 * area index, so every copy of an area plays its track. */
DLString area_track( Room *room )
{
    AreaIndexData *idx = room->areaIndex( );
    if (!idx || !idx->area_file)
        return DLString::emptyString;

    std::map<DLString, DLString>::const_iterator t = areaTracks.find( idx->area_file->file_name );
    return t == areaTracks.end( ) ? DLString::emptyString : t->second;
}

std::map<Descriptor *, AmbienceState> states;
unsigned long passCounter = 0;

bool in_any_fight( Character *ch )
{
    if (ch->fighting)
        return true;

    for (Character *rch = ch->in_room->people; rch; rch = rch->next_in_room)
        if (rch->fighting == ch)
            return true;

    return false;
}

int compute_layers( Character *ch, bool areaTrack )
{
    Room *room = ch->in_room;
    int sector = room->getSectorType( );
    bool outdoors = RoomUtils::isOutside( ch ) && !IS_SET( room->room_flags, ROOM_NO_WEATHER );
    int wind = sector == SECT_FOREST ? LAYER_WIND_FOREST : LAYER_WIND;
    bool day = weather_info.sunlight == SUN_LIGHT || weather_info.sunlight == SUN_RISE;
    int mask = 0;

    // A campfire for a willing rest; magic sleep is not a cosy evening.
    if ((ch->position == POS_RESTING || ch->position == POS_SLEEPING) && !IS_AFFECTED( ch, AFF_SLEEP ))
        mask |= LAYER_FIRE;

    // The area's own track is the whole place: no place layers under it.
    if (areaTrack)
        return mask;

    if (outdoors) {
        int sky = weather_at( room ).sky;
        // Snow season of the room's region, not the calendar's winter.
        bool winter = weather_snows( weather_region_of( room ) );
        bool dry = sky == SKY_CLOUDLESS || sky == SKY_CLOUDY;
        bool wild = sector == SECT_FIELD || sector == SECT_FOREST || sector == SECT_HILLS;

        // Winter precipitation is snow, which howls rather than patters.
        if (sky == SKY_RAINING || sky == SKY_LIGHTNING)
            mask |= winter ? wind : LAYER_RAIN;
        if (sky == SKY_LIGHTNING)
            mask |= LAYER_THUNDER;
        if (sky == SKY_CLOUDY)
            mask |= wind;
        if (sector == SECT_CITY)
            mask |= day ? LAYER_CITY : LAYER_CITY_NIGHT;
        if (wild && dry && !winter)
            mask |= day ? LAYER_BIRDS : LAYER_CRICKETS;
        if (sector == SECT_DESERT)
            mask |= LAYER_DESERT;
    }
    else if (sector == SECT_MOUNTAIN) {
        mask |= LAYER_CAVE;
    }
    else if (IS_SET( room->room_flags, ROOM_DARK ) && sector != SECT_CITY) {
        mask |= LAYER_DUNGEON;
    }

    if (sector == SECT_AIR)
        mask |= LAYER_AIR;
    if (sector == SECT_UNDERWATER)
        mask |= LAYER_UNDERWATER;
    if (sector == SECT_WATER_SWIM && !is_flying( ch ))
        mask |= LAYER_STREAM;
    if (sector == SECT_WATER_NOSWIM && !is_flying( ch ))
        mask |= LAYER_SEA;

    return mask;
}

const char * telnet_track( int mask, const char *music, const DLString &area )
{
    if (*music)
        return music;

    if (!area.empty( ))
        return area.c_str( );

    for (const LayerName &l: telnetOrder)
        if (mask & l.bit)
            return l.name;

    return "";
}

void send_web( Descriptor *d, int mask, const char *music, const DLString &area )
{
    Json::Value frame;
    Json::Value list( Json::arrayValue );
    std::vector<DLString> names;

    for (const LayerName &l: layerNames)
        if (mask & l.bit)
            names.push_back( l.name );
    if (!area.empty( ))
        names.push_back( area );
    std::sort( names.begin( ), names.end( ) );

    for (const DLString &n: names)
        list.append( n );

    frame["command"] = "ambience";
    frame["args"][0] = list;
    frame["args"][1] = music;
    d->writeWSCommand( frame );
}

void send_telnet( Descriptor *d, const AmbienceState &old, int mask, const char *music, const DLString &area )
{
    const char *track = telnet_track( mask, music, area );

    // A change among the layers telnet cannot play is no change for it.
    if (old.mask != MASK_UNKNOWN && strcmp( track, telnet_track( old.mask, old.music, old.area ) ) == 0)
        return;

    msp_music( d, track );
}

}

void ambience_update( )
{
    time_t now = dreamland->getCurrentTime( );

    passCounter++;

    for (Descriptor *d = descriptor_list; d != 0; d = d->next) {
        if (d->connected != CON_PLAYING || !msp_enabled( d ))
            continue;

        Character *ch = d->character;
        if (!ch || !ch->in_room)
            continue;

        if (msp_ambience_take_reset( d ))
            states.erase( d );

        std::map<Descriptor *, AmbienceState>::iterator it = states.find( d );
        if (it == states.end( )) {
            AmbienceState fresh = { MASK_UNKNOWN, NO_MUSIC, 0, 0, DLString::emptyString };
            it = states.insert( std::make_pair( d, fresh ) ).first;
        }

        AmbienceState &st = it->second;
        st.pass = passCounter;

        if (in_any_fight( ch ))
            st.fightUntil = now + FIGHT_HOLD;

        DLString area = area_track( ch->in_room );
        int mask = compute_layers( ch, !area.empty( ) );
        const char *music = now < st.fightUntil ? FIGHT_MUSIC : NO_MUSIC;

        // Music always holds one of the constants above, so pointers compare.
        if (mask == st.mask && music == st.music && area == st.area)
            continue;

        if (d->websock.state == WS_ESTABLISHED)
            send_web( d, mask, music, area );
        else
            send_telnet( d, st, mask, music, area );

        st.mask = mask;
        st.music = music;
        st.area = area;
    }

    // Closed connections, linkless characters and clients that turned MSP
    // off: forget them, so a return starts from "nothing sent".
    for (std::map<Descriptor *, AmbienceState>::iterator it = states.begin( ); it != states.end( ); )
        if (it->second.pass != passCounter)
            it = states.erase( it );
        else
            ++it;
}
