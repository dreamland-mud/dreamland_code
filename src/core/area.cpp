#include "area.h"
#include "grammar_entities_impl.h"
#include "json_utils.h"
#include "dreamland.h"
#include "autoflags.h"
#include "def.h"

int top_area;

int top_instance_id;

struct area_file * area_file_list;

AreaVector areaInstances;

AreaIndexVector areaIndexes;

struct area_file *
new_area_file(const char *name)
{
    struct area_file *rc = new area_file;

    rc->file_name = name;
        
    rc->next = area_file_list;
    area_file_list = rc;
    return rc;
}

AreaIndexData::AreaIndexData()
    : 
      low_range(0), high_range(0),
      min_vnum(0), max_vnum(0),
      count(0),
      area_flag(0),
      behavior(AreaBehavior::NODE_NAME),
      security(9), vnum(0), changed(false),
      wrapper(0),
      area(0)
{
}

Area * AreaIndexData::create()
{
    if (area)
        throw Exception("Attempt to create second public instance of an area.");

    area = new Area;
    area->pIndexData = this;
    area->area_flag = area_flag;

    areaInstances.push_back(area);
    
    return area;
}

Area * AreaIndexData::createInstance()
{
    Area *copy = new Area;
    copy->pIndexData = this;
    copy->area_flag = area_flag;
    copy->id = ++top_instance_id;

    instances.push_back(copy);
    areaInstances.push_back(copy);

    return copy;
}

DLString AreaIndexData::getName(char gcase) const
{
    return name.get(LANG_DEFAULT).ruscase(gcase);
}

DLString AreaIndexData::getName(lang_t lang, char gcase) const
{
    // ruscase() collapses a Flexer pad in any language (it just picks the Nth
    // segment), and is the identity on an English name, which carries no pipes.
    return name.getForLang(lang).ruscase(gcase);
}

DLString AreaIndexData::getPreposition(lang_t lang) const
{
    // get(), not getForLang(): a missing UA value must not fall back to the RU
    // preposition, which would read as Russian inside a Ukrainian sentence.
    const DLString &p = preposition.get(lang);
    if (!p.empty())
        return p;

    switch (lang) {
    case LANG_EN: return "in";
    case LANG_UA: return "у";
    default:      return "в";
    }
}

Area::Area()
    : empty(true), age(15), nplayer(0),
      area_flag(0), pIndexData(0), id(0)
{
}


AreaIndexData * get_area_index(const DLString &filename)
{
    for(auto &area: areaIndexes)
        if (filename == area->area_file->file_name)
            return area;
            
    return 0;
}

