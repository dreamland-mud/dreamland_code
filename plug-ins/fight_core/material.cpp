/* $Id: material.cpp,v 1.1.2.6 2009/01/18 20:12:41 rufina Exp $
 *
 * ruffina, 2005
 */
#include "stringlist.h"
#include "core/object.h"
#include "character.h"
#include "race.h"

#include "merc.h"

#include "immunity.h"

#include "damageflags.h"
#include "material.h"
#include "material-table.h"
#include "def.h"

void material_t::fromJson(const Json::Value &value) 
{
    name = value["name"].asString();
    burns = value["burns"].asInt();
    floats = value["floats"].asInt();
    hardness = value["hardness"].asInt();
    rho = value["rho"].asInt();
    price = value["price"].asInt();
    type.fromJson(value["type"]);
    flags.fromJson(value["flags"]);
    vuln.fromJson(value["vuln"]);
    rname = value["rname"].asString();
    uaname = value["uaname"].asString();
}

PROF(druid);
PROF(vampire);
RACE(faery);

json_vector<material_t> material_table;
CONFIGURABLE_LOADED(fight, material)
{
    material_table.fromJson(value);
}

/** Single source of truth for profession-based material restrictions.
 *  Keep the refusal message in DefaultWearlocation::canEquip in sync
 *  whenever another profession is added here.
 */
int material_types_forbidden( Character *ch )
{
    if (ch->getProfession( ) == prof_druid)
        return MAT_METAL;

    return 0;
}

static void 
material_parse( const char *materials,  vector<const material_t *> &result )
{    
    if (!materials)
        return;

    auto tokens = DLString(materials).split(", ");

    for (auto &token: tokens) {
        const material_t *mat = material_by_name(token);
        if (mat)
            result.push_back(mat);
    }
}

static void 
material_parse( Object *obj,  vector<const material_t *> &result )
{
    material_parse(obj->getMaterial().c_str(), result);
}

/** Silver refuses a vampire: the class can't put on anything with silver in
 *  its material list. Refusal message lives in DefaultWearlocation::canEquip.
 */
bool material_silver_forbidden( Character *ch, Object *obj )
{
    return material_silver_forbidden( ch, obj->getMaterial( ).c_str( ) );
}

bool material_silver_forbidden( Character *ch, const char *materials )
{
    if (ch->getProfession( ) != prof_vampire)
        return false;

    vector<const material_t *> result;
    material_parse( materials, result );

    for (auto &mat: result)
        if (mat->name == "silver")
            return true;

    return false;
}

bool material_cold_iron_pins( Character *ch, const char *materials, bitstring_t imm, bitstring_t res )
{
    if (ch->is_npc( ) || ch->is_immortal( ) || ch->getRace( ) != race_faery)
        return false;
    if (IS_SET( imm, IMM_IRON ) || IS_SET( res, RES_IRON ))
        return false;

    vector<const material_t *> result;
    material_parse( materials, result );

    for (auto &mat: result)
        if (mat->name == "iron" || mat->name == "steel")
            return true;

    return false;
}

bool material_is_typed( Object *obj, int type )
{
    return material_is_typed(obj->getMaterial().c_str(), type);
}

bool material_is_typed( const char *materials, int type )
{
    vector<const material_t *> result;

    material_parse( materials, result );
    
    for (auto &mat: result)
        if (IS_SET( mat->type, type ))
            return true;

    return false;
}

bool material_is_flagged( Object *obj, int flags )
{
    return material_is_flagged(obj->getMaterial().c_str(), flags);
}

bool material_is_flagged( const char *materials, int flags )
{
    vector<const material_t *> result;

    material_parse( materials, result );
    
    for (auto &mat: result)
        if (IS_SET( mat->flags, flags ))
            return true;

    return false;
}

int material_swims( Object *obj )
{
    return material_swims(obj->getMaterial().c_str());
}

int material_swims( const char *materials )
{
    int swim = 0;
    vector<const material_t *> result;

    material_parse( materials, result );
    
    for (auto &mat: result)
        swim += mat->floats;
    
    if (swim > 0)
        return SWIM_ALWAYS;
    else if (swim < 0)
        return SWIM_NEVER;
    else
        return SWIM_UNDEF;
}

int material_burns( Object *obj )
{
    return material_burns(obj->getMaterial().c_str());
}

int material_burns( const char *materials )
{
    int max_burn = 0;
    vector<const material_t *> result;

    material_parse( materials, result );
    
    for (auto &mat: result)
        if (mat->burns < 0)
            return mat->burns;
        else if (mat->burns > max_burn)
            max_burn = mat->burns;

    return max_burn;
}

int material_rho( Object *obj )
{
    return material_rho(obj->getMaterial().c_str());
}

int material_rho( const char *materials )
{
    int rho = 0;
    int i = 0;
    vector<const material_t *> result;

    material_parse( materials, result );
    
    for (auto &mat: result) {
        i++;
        rho = rho + mat->rho;
    }
    if (i == 0) i++; // sanity check
    rho = rho / i; // find everage density
    return rho;
}

int material_hardness( Object *obj )
{
    return material_hardness(obj->getMaterial().c_str());
}

int material_hardness( const char *materials )
{
    int hardness = 0;
    int i = 0;
    vector<const material_t *> result;

    material_parse( materials, result );
    
    for (auto &mat: result) {
        i++;
        // can't break even partially indestructible or elastic material
        if (mat->hardness <= 0)
            return mat->hardness; 
        else
            hardness = hardness + mat->hardness;
    }
    if (i == 0) i++; // sanity check
    hardness = hardness / i; // find everage hardness
    return hardness;
}

DLString material_rname(Object *obj) 
{
    return material_rname(obj->getMaterial().c_str());
}

DLString material_rname(const char *materials)
{
    StringList names;
    vector<const material_t *> result;

    material_parse( materials, result );
    
    for (auto &mat: result) {
        if (mat->type.isSet(MAT_NONE))
            continue;

        DLString rname = mat->rname;
        if (!rname.empty())
            names.push_back(rname);
        else
            names.push_back(mat->name);
    }


    return names.join(", ");
}

DLString material_uaname(Object *obj)
{
    return material_uaname(obj->getMaterial().c_str());
}

DLString material_uaname(const char *materials)
{
    StringList names;
    vector<const material_t *> result;

    material_parse( materials, result );

    for (auto &mat: result) {
        if (mat->type.isSet(MAT_NONE))
            continue;

        // Fall back RU->EN when a material has no Ukrainian name yet.
        if (!mat->uaname.empty())
            names.push_back(mat->uaname);
        else if (!mat->rname.empty())
            names.push_back(mat->rname);
        else
            names.push_back(mat->name);
    }

    return names.join(", ");
}

int material_immune( Object *obj, Character *ch )
{
    bitstring_t bits = 0;
    int res = RESIST_NORMAL;    
    vector<const material_t *> result;

    material_parse( obj, result );
    
    for (auto &mat: result)
        SET_BIT( bits, mat->vuln );
    
    immune_from_flags( ch, bits, res );

    return immune_resolve( res );
}

const material_t * material_by_name(const DLString &name)
{
    if (name.empty())
        return 0;

    for (auto &m: material_table)
        if (m.name == name)
            return &m;

    return 0;
}

vector<const material_t *> materials_by_type(bitstring_t type)
{
    vector<const material_t *> result;

    for (auto &m: material_table)
        if (m.type.isSet(type))
            result.push_back(&m);

    return result;
}
