/* $Id$
 *
 * ruffina, 2004
 */
/***************************************************************************
                          object.cpp  -  description
                             -------------------
    begin                : Fri Apr 27 2001
    copyright            : (C) 2001 by Igor S. Petrenko
    email                : nofate@europe.com
 ***************************************************************************/

#include "class.h"
#include "logstream.h"
#include "noun.h"
#include "grammar_entities_impl.h"
#include "ru_pronouns.h"
#include "string_utils.h"
#include "json_utils.h"
#include "fenia/register-impl.h"
#include "skillreference.h"
#include "wrapperbase.h"
#include "feniamanager.h"
#include "objectbehavior.h"
#include "object.h"
#include "affect.h"
#include "character.h"
#include "dreamland.h"

#include "def.h"

WEARLOC(none);

#define OBJ_VNUM_WEAPON_STUB 104 // random weapon prototype for rand_all

// Global list of all objects
Object * object_list;

const DLString Object::TYPE = "Object";

Object::Object( ) :
                ID( 0 ),
                next( 0 ), prev( 0 ),
                next_content( 0 ), contains( 0 ), in_obj( 0 ), on( 0 ),
                carried_by( 0 ), pIndexData( 0 ),
                in_room( 0 ),
                item_type( 0 ),
                extra_flags( 0 ), wear_flags( 0 ), 
                wear_loc( wear_none ),
                weight( 0 ), cost( 0 ), level( 0 ), condition( 0 ),
                timer( 0 ), timestamp( -1 ),
                extracted( 0 ), water_float( 0 ),
                count( 0 ),
                gram_gender(MultiGender::UNDEF),
                behavior( ObjectBehavior::NODE_NAME ),
                reset_obj(0), reset_mob(0), reset_room(0), econRev(0)
{
        for( int i = 0; i < 5; i++ ) value[i] = 0;
}

void Object::extract( )
{
        affected.deallocate();

        extraDescriptions.deallocate();

        keyword.clearValues();
        short_descr.clearValues();
        description.clearValues();
        
        next = 0;
        prev = 0;
        next_content = 0;
        contains = 0;
        in_obj = 0;
        on = 0;
        carried_by = 0;
        pIndexData = 0;
        in_room = 0;
        pocket = "";
        owner = "";
        cachedNouns.clear( );
        item_type = 0;
        extra_flags = 0;
        wear_flags = 0;
        wear_loc.assign( wear_none );
        weight = 0;
        cost = 0;
        level = 0;
        condition = 0;
        material.clear();
        timer = 0;
        timestamp = -1;
        from.clear();
        extracted = true;
        water_float = 0;
        killer.clear();
        count = 0;
        gram_gender = MultiGender::UNDEF;
        props.clear();

        wrapper = 0;
        behavior.clear( );
        reset_obj = 0;
        reset_mob = 0;
        reset_room = 0;
        econRev = 0;
        ID = 0;
        
        for( int i = 0; i < 5; i++ ) value[i] = 0;
}

Object::~Object( )
{
    affected.deallocate();

    extraDescriptions.deallocate();
}

Character * Object::getCarrier( ) {
    if (!carried_by)
        if (in_obj)
            return in_obj->getCarrier( );
        else
            return NULL;
    else
        return carried_by;
}

Room * Object::getRoom( ) {
    if (carried_by)
        return carried_by->in_room;
    else if (in_room)
        return in_room;
    else if (in_obj)
        return in_obj->getRoom( );
    else
        return NULL;
}

/* object condition aliases */
const char *Object::get_cond_alias( lang_t lang )
{
 const char *stat;

 if      ( condition >  99 ) stat = lmsg(lang, "{Cexc.{x",  "{Cотл.{x",  "{Cвідм.{x");
 else if ( condition >= 80 ) stat = lmsg(lang, "{cgood{x",  "{cхор.{x",  "{cдобр.{x");
 else if ( condition >= 60 ) stat = lmsg(lang, "{Ynorm.{x", "{Yнорм.{x", "{Yнорм.{x");
 else if ( condition >= 40 ) stat = lmsg(lang, "{yavg.{x",  "{yср.{x",   "{yсер.{x");
 else if ( condition >= 20 ) stat = lmsg(lang, "{Rpoor{x",  "{Rпл.{x",   "{Rпог.{x");
 else                        stat = lmsg(lang, "{rterr.{x", "{rуж.{x",   "{rжах.{x");

 return stat;
}

int Object::floating_time( )
{
 int  ftime;

 ftime = 0;
 switch( item_type )
 {
    default: break;
    case ITEM_KEY       : ftime = 1;    break;
    case ITEM_LOCKPICK  : ftime = 1;    break;
    case ITEM_ARMOR     : ftime = 2;    break;
    case ITEM_TREASURE  : ftime = 2;    break;
    case ITEM_PILL      : ftime = 2;    break;
    case ITEM_POTION    : ftime = 3;    break;
    case ITEM_TRASH     : ftime = 3;    break;
    case ITEM_PARCHMENT : ftime = 3;    break;
    case ITEM_SPELLBOOK : ftime = 3;    break;
    case ITEM_FOOD      : ftime = 4;    break;
    case ITEM_CONTAINER : ftime = 5;    break;
    case ITEM_KEYRING   : ftime = 5;    break;
    case ITEM_CORPSE_NPC: ftime = 10;   break;
    case ITEM_CORPSE_PC : ftime = 10;   break;
 }
 ftime = number_fuzzy( ftime ) ;

 return max( 0, ftime );
}

bool Object::may_float(void)
{
    if (behavior)
        if (behavior->mayFloat( ))
            return true;
    
    switch (item_type) {
    case ITEM_BOAT: 
    case ITEM_PORTAL:
        return true;
        
    default:
        return false;
    }
}

// Add or update extra descr value for this exact keywords in given language
ExtraDescription * Object::addExtraDescr( const DLString &keys, const DLString &value, lang_t lang )
{
    ExtraDescription *ed = extraDescriptions.find(keys);

    if (!ed) {
        ed = new ExtraDescription;
        extraDescriptions.push_back(ed);
    }

    ed->keyword = keys;
    ed->description[lang] = value;
    return ed;
}

const DLString& Object::getExtraDescr(const DLString& keys, lang_t lang)
{
    ExtraDescription *ed = extraDescriptions.find(keys);
    if (ed)
        return ed->description.get(lang);

    return DLString::emptyString;
}

ExtraDescription* Object::getProperDescription()
{
    return extraDescriptions.find(String::toString(getKeyword()));
}

ExtraDescription* Object::addProperDescription()
{    
    ExtraDescription *ed = getProperDescription();
    if (ed)
        return ed;
    
    ed = new ExtraDescription();
    ed->keyword = String::toString(getKeyword());
    extraDescriptions.push_back(ed);
    return ed;
}

void Object::clearProperDescription()
{
    extraDescriptions.findAndDestroy(String::toString(getKeyword()));
}


/*
 * String fields set/get methods
 */
void Object::setKeyword( const DLString &str, lang_t lang )
{
    keyword[lang] = str;
}

void Object::setKeyword(const DLString& str)
{
    keyword.fromMixedString(str);
}

void Object::setKeyword(const XMLMultiString &str)
{
    keyword = str;
}

void Object::setShortDescr(const DLString &str, lang_t lang)
{
    short_descr[lang] = str;
    updateCachedNoun(lang);
}

void Object::setDescription( const DLString &str, lang_t lang )
{
    description[lang] = str;
}

void Object::setMaterial( const DLString &material )
{
    this->material = material;
}

void Object::setOwner( const DLString &newOwner )
{
    this->owner = newOwner;
}

DLString Object::getShortDescr( char gram_case, lang_t lang )
{
    // Decline the cached noun for the requested language. Per-language nouns are
    // all built by updateCachedNouns(); fall back to the default language when the
    // requested one has no value, so callers passing LANG_DEFAULT behave exactly
    // as before and only viewer-language callers see the localized form.
    auto it = cachedNouns.find( lang );
    if (it == cachedNouns.end() || it->second->getFullForm().empty())
        it = cachedNouns.find( LANG_DEFAULT );

    return it->second->decline( gram_case );
}

static bool is_anti_align( Character *ch, int flags )
{
    if (IS_SET(flags, ITEM_ANTI_EVIL) && IS_EVIL( ch ))
        return true;

    if (IS_SET(flags, ITEM_ANTI_GOOD) && IS_GOOD( ch ))
        return true;

    if (IS_SET(flags, ITEM_ANTI_NEUTRAL) && IS_NEUTRAL( ch ))
        return true;
    
    return false;
}

bool Object::isAntiAligned( Character *ch ) const
{
    return is_anti_align( ch, extra_flags );
}

bool Object::wasAntiAligned( Character *ch ) const
{
    return is_anti_align( ch, pIndexData->extra_flags );
}

/*
 * Return # of objects which an object counts as.
 */
int Object::getNumber( ) const
{
    int number;

    if (item_type == ITEM_MONEY)
        number = 0;
    else
        number = 1;

    return number;
}

/*
 * Return weight of an object, including weight of contents.
 */
int Object::getWeight( ) const
{
    int sum;
    Object *tobj;

    sum = weight;

    for (tobj = contains; tobj != 0; tobj = tobj->next_content)
        sum += tobj->getWeight( ) * getWeightMultiplier( ) / 100;

    return sum;
}

/*
 * True object weight w/o container multipliers 
 */
int Object::getTrueWeight( ) const
{
    int sum;
    Object *tobj;

    sum = weight;

    for (tobj = contains; tobj != 0; tobj = tobj->next_content)
        sum += tobj->getWeight( );

    return sum;
}


bool Object::isAffected( int sn ) const
{
    return affected.find(sn) != 0;
}

bool Object::hasOwner( const Character *ch ) const
{
    if (owner.empty())
        return false;

    if (ch->is_npc( ))
        return false;

    return ch->getNameC() == owner;
}

bool Object::isPersonalQuestReward( ) const
{
    if (!pIndexData)
        return false;

    // The personal hero-reward vnums: quest girth/ring/weapon/bag/keyring.
    // Mirrors OBJ_VNUM_QUEST* / refit_eligible_vnum in questtrader.cpp -- keep
    // both in sync if the set changes.
    switch (pIndexData->vnum) {
    case 94:   // quest girth
    case 95:   // quest ring
    case 96:   // quest weapon
    case 103:  // quest bag
    case 119:  // quest keyring
        return true;
    }

    return false;
}

using namespace Grammar;

Noun::Pointer Object::toNoun( const DLObject *forWhom, int flags ) const
{
    const Character *wch = dynamic_cast<const Character *>(forWhom);
    
    if (IS_SET(flags, FMT_INVIS)) {
        if (wch && !wch->can_see( this ))
            return getSomething( viewerLang( wch ) );
    }
    
    // Render the object's name in the viewer's display language (shared with
    // PCharacter::toNoun via viewerLang). Many objects carry only a RU
    // short_descr, and getShortDescr()/cachedNouns do no cross-lang fallback, so
    // drop back to LANG_DEFAULT when the viewer-lang name is empty -- otherwise
    // %O would render blank for an EN/UA viewer.
    lang_t lang = viewerLang( wch );
    if (getShortDescr(lang).empty())
        lang = LANG_DEFAULT;
    return cachedNouns.find(lang)->second;
}

void Object::updateCachedNouns()
{
    for (int l = LANG_MIN; l < LANG_MAX; l++)
        updateCachedNoun((lang_t)l);
}

void Object::updateCachedNoun(lang_t lang)
{
    MultiGender g = gram_gender == MultiGender::UNDEF 
        ? pIndexData->gram_gender : gram_gender;

    if (cachedNouns.find(lang) == cachedNouns.end()) { 
        cachedNouns[lang] = InflectedString::Pointer( NEW, 
                                             getShortDescr(lang), 
                                             g );
    }
    else {
        cachedNouns[lang]->setFullForm( getShortDescr(lang) );
        cachedNouns[lang]->setGender( g );
    }
}

int Object::getWeightMultiplier( ) const
{
    if (item_type == ITEM_CONTAINER) {
        if (value4() <= 0) return 100;
        else return value4();
    }
    else return 100;
}

DLString Object::getProperty(const DLString &key) const
{
    // Find property on the item itself
    DLString jsonValue;
    if (JsonUtils::findValue(props, key, jsonValue))
        return jsonValue;

    // Look in index data props 
    return pIndexData->getProperty(key);
}

void Object::removeProperty(const DLString &key)
{
    props.removeMember(key);
}

void Object::setProperty(const DLString &key, const DLString &value)
{
    props[key] = value;
}

void Object::setProperty(const DLString &key, const DLString &subkey, const DLString &value)
{
    props[key][subkey] = value;
}

// Read straight from the instance: this runs on every visibility check, and a
// prototype can't be hidden.
DLString Object::getHiding( ) const
{
    if (!props.isObject( ) || !props.isMember( "hidden" ) || !props["hidden"].isString( ))
        return DLString::emptyString;

    return props["hidden"].asString( );
}

void Object::hide( const DLString &where )
{
    props["hidden"] = where;

    if (where == "sunk")
        props["sunkAt"] = DLString( (long)dreamland->getCurrentTime( ) );
    else
        props.removeMember( "sunkAt" );
}

void Object::unhide( )
{
    // Back in sight: on deep water it floats afresh before it sinks again.
    water_float = -2;

    if (!props.isObject( ))
        return;

    props.removeMember( "hidden" );
    props.removeMember( "sunkAt" );
}

time_t Object::getSunkTime( ) const
{
    if (!props.isObject( ) || !props.isMember( "sunkAt" ) || !props["sunkAt"].isString( ))
        return 0;

    return atol( props["sunkAt"].asCString( ) );
}

/**
 * How weapon values can be changed:
 * 1) An affect on the object itself, through APPLY_WEAPON_CLASS,
 * APPLY_WEAPON_ATTACK, APPLY_DICE_NUMBER or APPLY_DICE_SIZE.
 * Nothing is written to value[]: the override is folded in at read time by
 * get_weapon_class() and friends, which is why this case does not appear
 * below. Writing it would repeat the saved-mob bug, where a live value went to
 * disk and the affect was applied on top of it again at load. The 'compound'
 * prayer works this way.
 *
 * 2) 'randomize all' - value0, value1, value2, value3, value4
 * 'tier' property contains numeric value of the tier.
 * vnum is OBJ_VNUM_WEAPON_STUB.
 * 
 * 3) 'randomize stats' - value1, value2, value4 
 * 'tier' property contains numeric value of the tier.
 * 
 * 4) ranger AI arrows: value1, value2
 * Has a 'make arrow' affect. Level is not equal to proto level. 
 * 
 * 5) artificer multitool: value1, value2
 * Level is not equal to proto level. Has affects of type 'armor use'.
 * 
 * 6) quest weapon: value1, value2
 * Level is not equal to proto level. Has affect of type -1.
 * 
 * 7) Fenia .generateWeapon()
 * Has affect with skill name or 'none'. Level is not equal to proto level.
 * 
 * 8) 'katana': value1, value2
 * Has 'katana' affect. Level is not equal to proto level.
 * 
 * 9) 'search stones': value1, value2
 * Has 'search stones' affect. Level is not equal to proto level.
 * 
 */


static bool get_value0_from_proto(const Object *obj)
{
    switch (obj->item_type) {
        case ITEM_WEAPON:
            // value0 (weapon type) is changed on 'rand_all' weapons
            if (obj->pIndexData->vnum == OBJ_VNUM_WEAPON_STUB)
                return false;

            return true;

        default:
            return false;
    }
}

static bool get_value1_from_proto(const Object *obj)
{
    switch (obj->item_type) {
        case ITEM_WEAPON: 
            // value1 and value2 (dices) are changed on rand_stat and rand_all weapons
            if (!obj->getProperty("tier").empty())
                return false;

            // Weapon dices are changed on all generated weapons. 
            // Typical tell: item level is changed and there's an affect.
            if (obj->level != obj->pIndexData->level && !obj->affected.empty())
                return false;

            return true;

        default:
            return false;
    }
}

static bool get_value2_from_proto(const Object *obj)
{
    return get_value1_from_proto(obj);
}

static bool get_value3_from_proto(const Object *obj)
{
    switch (obj->item_type) {
        case ITEM_WEAPON:
            // value3 (weapon damage type) is changed on 'rand_all' weapons
            if (obj->pIndexData->vnum == OBJ_VNUM_WEAPON_STUB)
                return false;

            return true;

        default:
            return false;
    }
}

static bool get_value4_from_proto(const Object *)
{
    // Always read value4 from the instance. TO_WEAPON affects (envenom,
    // poison, hunger_weapon, winters_touch, ...) OR their bits into
    // obj->value[4] via affect_to_obj; reading from the prototype hides
    // those bits and silently no-ops combat branches like vampiric/poison.
    return false;
}

bool Object::getsValueFromProto(int index) const
{
    switch (index) {
        case 0: return get_value0_from_proto(this);
        case 1: return get_value1_from_proto(this);
        case 2: return get_value2_from_proto(this);
        case 3: return get_value3_from_proto(this);
        case 4: return get_value4_from_proto(this);
        default:
            return false;        
    }
}

int Object::itemOrProtoValue(int index) const
{
    return getsValueFromProto(index) ? pIndexData->value[index] : value[index];
}

void Object::itemOrProtoValue(int index, int v)
{
    value[index] = v;
}


/**
 * Walk the affects living on this object -- its own first, then the ones
 * declared on its prototype, the same two lists affectsOnEquip walks when it
 * applies them to the wearer -- and fold those matching 'location' into 'base'.
 *
 * An absolute location takes the first match and stops. affect_to_obj
 * push_front()s, so that is the most recently applied one, which is the answer
 * a player expects when two things fight over the same item.
 */
int Object::affectedValue(int location, int base, bool absolute) const
{
    const AffectList *lists[2] = { &affected, &pIndexData->affected };
    int result = base;

    for (const AffectList *list: lists)
        for (Affect *paf: *list) {
            if (paf->location.getValue() != location)
                continue;

            if (absolute)
                return paf->modifier.getValue();

            result += paf->modifier.getValue();
        }

    return result;
}


int Object::valueByIndex(int index) const
{
    switch (index) {
        case 0: return value0();
        case 1: return value1();
        case 2: return value2();
        case 3: return value3();
        case 4: return value4();
        default:
            bug("Object::valueByIndex invalid index [%d] for [%d]", index, pIndexData->vnum);
            break;
    }
    return -1;
}

void Object::valueByIndex(int index, int value)
{
    switch (index) {
        case 0: value0(value); break;
        case 1: value1(value); break;
        case 2: value2(value); break;
        case 3: value3(value); break;
        case 4: value4(value); break;
        default:
            bug("Object::valueByIndex invalid index [%d] for [%d] and value [%d]", index, pIndexData->vnum, value);
            break;
    }
}

list<Object *> Object::getItems()
{
    list<Object *> items;

    for (Object *obj = contains; obj; obj = obj->next_content)
        items.push_back(obj);

    return items;
}

const DLString & Object::getRealKeyword( lang_t lang ) const
{
    return keyword.get(lang);
}

const DLString & Object::getRealShortDescr( lang_t lang ) const
{
    return short_descr.get(lang);
}

const DLString & Object::getRealDescription( lang_t lang ) const
{
    return description.get(lang);
}

const DLString & Object::getKeyword( lang_t lang ) const
{
    return String::firstNonEmpty(keyword, pIndexData->keyword, lang);
}

const DLString & Object::getShortDescr( lang_t lang ) const
{
    return String::firstNonEmpty(short_descr, pIndexData->short_descr, lang);
}

const DLString & Object::getDescription( lang_t lang ) const
{
    return String::firstNonEmpty(description, pIndexData->description, lang);
}