#ifndef AREA_H
#define AREA_H

#include "jsoncpp/json/value.h"
#include "fenia/register-decl.h"
#include "grammar_entities.h"
#include "xmlmultistring.h"
#include "xmlstreamable.h"
#include "helpmanager.h"
#include "areabehavior.h"
#include "areaquest.h"

class RoomIndexData;
class Room;
struct Area;
class AreaIndexData;

// Keeps track of all areas loaded; used to assign area's vnum field.
extern int        top_area; 

// Private copies take their ids from this per-boot counter; 0 is the public world.
extern int top_instance_id;

typedef vector<Area *> AreaVector;
// All area instances are kept here
extern AreaVector areaInstances;

typedef vector<AreaIndexData *> AreaIndexVector;
// All area prototypes are kept here
extern AreaIndexVector areaIndexes;

// MOC_SKIP_BEGIN
struct area_file {
    struct area_file *next;
    struct AreaIndexData *area;
    DLString file_name;
};

extern struct area_file * area_file_list;
struct area_file * new_area_file(const char *name);
// MOC_SKIP_END

/*
 * Area definition.
 */
struct AreaIndexData {
    AreaIndexData();

    /** The public instance, made once at load. */
    Area *create();

    /** A new private copy of this area: the next copy id, listed in
     *  areaInstances and in instances, with no rooms yet. */
    Area *createInstance();

    DLString getName(char gcase = '1') const;
    DLString getName(lang_t lang, char gcase = '1') const;

    /** Particle to put in front of getName(lang, '6') to say where someone is:
     *  "in Midgaard", "в Мидгаарде", but "on Cloudy Mountain", "на Облачной
     *  Горе". Nothing in the name derives it -- a mountain, an island, a road
     *  and a square all take "на"/"on" while a city takes "в"/"in" -- so it is
     *  per-area data. Free-form, because English also carries the article here
     *  ("on the Chessboard"). Falls back to the commonest value per language. */
    DLString getPreposition(lang_t lang) const;

    XMLMultiString name; // main area name in all languages
    XMLMultiString altname; // alternative names for this area
    DLString authors;
    DLString translator;
    XMLMultiString speedwalk;
    XMLMultiString preposition;
    int low_range;
    int high_range;
    int min_vnum;
    int max_vnum;
    unsigned long count;
    XMLMultiString resetMessage;
    int area_flag;
    struct area_file *area_file;
    XMLPersistentStreamable<AreaBehavior> behavior;
    HelpArticles helps;

    /*OLC*/
    int security;
    int vnum;
    bool changed;
    map<int, RoomIndexData *> roomIndexes;

    Scripting::Object *wrapper;

    list<XMLPointer<AreaQuest>> quests;
    map<int, AreaQuest *> questMap;

    /** The public instance: every lookup by vnum lands here. */
    Area *area;

    /** Live private copies. They share the prototypes and the vnums of this
     *  area; a closed copy leaves this list but its shell is never freed. */
    list<Area *> instances;
};

struct Area {
    Area();

    bool empty;
    int age;
    int nplayer;
    int area_flag;
    map<int, Room *> rooms;

    AreaIndexData *pIndexData;

    /** 0 for the public area, a per-boot id for a private copy. */
    int id;

    /** Bookkeeping of a private copy (owner, guests, exit vnum, options,
     *  closing flag). Lives in memory only: nothing of a copy is saved. */
    Json::Value info;
};

// Look up area prototype by its unique filename.
AreaIndexData * get_area_index(const DLString &filename);

#endif
