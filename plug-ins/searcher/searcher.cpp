/* $Id$
 *
 * ruffina, 2019
 */
#include <algorithm>
#include "dlfilestream.h"
#include <jsoncpp/json/json.h>
#include "iconvmap.h"
#include "grammar_entities_impl.h"

#include "dlscheduler.h"
#include "schedulertaskroundplugin.h"
#include "plugininitializer.h"
#include "areabehaviorplugin.h"
#include "commandtemplate.h"
#include "affect.h"
#include "core/object.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "race.h"
#include "room.h"
#include "searcher_val.h"    
#include "profiler.h"
#include "string_utils.h"
#include "websocketrpc.h"
#include "dreamland.h"
#include "mobbody.h"
#include "merc.h"
#include "act.h"
#include "comm.h"
#include "weapontier.h"
#include "weapons.h"
#include "damageflags.h"
#include "loadsave.h"
#include "tohit.h"
#include "occupations.h"
#include "behavior.h"
#include "profiler.h"

#include "magic.h"
#include "def.h"

/** What an item's saves do to the chance to resist a spell, in permille, for a
 *  char of the item's level with no other saves against a caster of that level
 *  (positive = better). The web and the public item search show this as a
 *  percent instead of the raw number; nothing is dumped off the curve or for an
 *  item without saves, so they fall back to the raw number. */
static void searcher_saves_pm( Json::Value &row, int level, int svs )
{
    int with = saves_own_level_permille( level, svs );
    if (svs == 0 || with < 0)
        return;
    row["saves_pm"] = with - saves_own_level_permille( level, 0 );
}

static IconvMap koi2utf("koi8-u", "utf-8");

GSN(none);

using namespace std;

static void csv_escape( DLString &name ) {
    name.colourstrip( );
    name.replaces( "\"", "'");
//    name.replaces( "\'", "\\\'");
}

/** The languages every display field is dumped in, and their key suffixes. */
static const lang_t dump_langs[3] = { RU, EN, UA };
static const char * const dump_suffix[3] = { "", "En", "Ua" };

/** Emit a display string in all three languages. The bare key keeps its historic
 *  Russian value so existing consumers of the dump keep working; 'keyEn'/'keyUa'
 *  are additions. Empty EN/UA fall back to RU inside getForLang. */
static void json_lang_string( Json::Value &j, const char *key,
                              const XMLMultiString &src, bool lower = false )
{
    for (int i = 0; i < 3; i++) {
        DLString v = src.getForLang( dump_langs[i] ).ruscase( '1' );
        if (lower)
            v.toLower( );
        csv_escape( v );
        j[( DLString( key ) + dump_suffix[i] ).c_str( )] = v;
    }
}

/** Same, for area names, which have their own per-language accessor. */
static void json_lang_area( Json::Value &j, const char *key, AreaIndexData *pArea )
{
    for (int i = 0; i < 3; i++) {
        DLString v = pArea->getName( dump_langs[i] );
        csv_escape( v );
        j[( DLString( key ) + dump_suffix[i] ).c_str( )] = v;
    }
}

/** Same, for a set of flags such as the weapon's special attacks. */
static void json_lang_flags( Json::Value &j, const char *key,
                             const FlagTable &table, bitstring_t bits )
{
    for (int i = 0; i < 3; i++)
        j[( DLString( key ) + dump_suffix[i] ).c_str( )] = table.messages( bits, false, '1', dump_langs[i] );
}

/** What a weapon strikes with, in the order weapon skill opens it: the damage class, the
 *  weapon skill percent that opens the hit ('at', 0 = the weapon's own hit) and the word
 *  for it, instrumental in RU and UA ("strikes with ..."). */
static Json::Value json_weapon_hits( OBJ_INDEX_DATA *pObj )
{
    Json::Value hits( Json::arrayValue );

    for (int attack: get_weapon_attacks( pObj )) {
        int dam = stroke_damage( attack );
        int bar = weapon_strike_bar( pObj, dam );
        // No skill opens this one: its bar is set above 100.
        if (bar < 0)
            continue;

        Json::Value h;
        h["dam"] = damage_table.name( dam );
        h["at"] = bar;
        for (int i = 0; i < 3; i++)
            h[( DLString( "name" ) + dump_suffix[i] ).c_str( )] = damage_table.message( dam, '5', dump_langs[i] );
        hits.append( h );
    }

    return hits;
}

/** Armor class against each damage kind as the wearer gets it: the armor's
 *  values times its slot's armorCoef, the way equip adds them, plus the AC
 *  affects, which count 1:1. Signed so that more is better: an AC affect of -5
 *  adds 5. For random armor the prototype values are only the floor of a roll. */
static void json_armor_class( Json::Value &j, OBJ_INDEX_DATA *pObj, int acApply )
{
    static const char * const keys[4] = { "ac_pierce", "ac_bash", "ac_slash", "ac_exotic" };
    int coef = armor_coef_for_flags( pObj->wear_flags );

    for (int i = 0; i < 4; i++) {
        int ac = -acApply;
        if (pObj->item_type == ITEM_ARMOR)
            ac += pObj->value[i] * coef;
        j[keys[i]] = ac;
    }
}

static bool get_obj_resets_in_room(RoomIndexData *pRoom, int vnum, AreaIndexData *&pArea, XMLMultiString &where)
{
    int mobVnum = -1;
    for(auto &pReset: pRoom->resets) {
        switch(pReset->command) {
            case 'M': {
                // Remember potential carrier in the room.
                mobVnum = pReset->arg1;
                // A Fenia shop keeper sells its props stock, no G reset needed.
                MOB_INDEX_DATA *pMob = get_mob_index( mobVnum );
                if (pMob) {
                    list<int> stock = mob_index_shop_stock( pMob );
                    if (std::find( stock.begin( ), stock.end( ), vnum ) != stock.end( )) {
                        pArea = pRoom->areaIndex;
                        where = pMob->short_descr;
                        return true;
                    }
                }
                break;
            }
            case 'G':
            case 'E':
                // Found who carries the object.
                if (pReset->arg1 == vnum && mobVnum > 0) {
                    MOB_INDEX_DATA *pMob = get_mob_index( mobVnum );
                    if (pMob && pReset->rand == RAND_NONE) {
                        // Return success
                        pArea = pRoom->areaIndex;
                        where = pMob->short_descr;
                        return true;
                    }
                }
                break;
            case 'O':
                if (pReset->arg1 == vnum && pReset->rand == RAND_NONE) { 
                    // Object is on the floor, return success.
                    pArea = pRoom->areaIndex;
                    where = pRoom->name;
                    return true;
                }
                break; 
            case 'P':
                // Found where the object is placed.
                if (reset_loads_obj(pReset, vnum)) {
                    OBJ_INDEX_DATA *in = get_obj_index( pReset->arg3 );
                    if (in && pReset->rand == RAND_NONE) {
                        // Return success.
                        pArea = pRoom->areaIndex;
                        where = pRoom->name;
                        return true;
                    }
                }
                break;
        }
    }

    // No candidates have been found, return a failure.
    return false;
}            

static bool get_mob_resets( MOB_INDEX_DATA *pMob, AreaIndexData *&pArea, XMLMultiString &where )
{
    for (auto &r: roomIndexMap) {
        RoomIndexData *pRoom = r.second;
        for(auto &pReset: pRoom->resets) {
            switch(pReset->command) {
            case 'M':
                if (pReset->arg1 == pMob->vnum) {
                    pArea = pRoom->areaIndex;
                    where = pRoom->name;
                    return true;
                }
            }
        }                
    }

    return false;
}

/* An area players can't browse: clan halls, and hidden, system or wizlocked
 * zones. Objects are checked by both the area that owns the prototype and the
 * area that resets it, so limbo blanks reset elsewhere (rand_all stubs) stay out. */
static bool area_unlisted(AreaIndexData *pArea)
{
    return pArea == 0 || area_is_clan(pArea)
        || IS_SET(pArea->area_flag, AREA_WIZLOCK|AREA_HIDDEN|AREA_SYSTEM);
}

static bool get_obj_resets( OBJ_INDEX_DATA *pObj, AreaIndexData *&pArea, XMLMultiString &where )
{
    // First look for obj resets in the same area it's from.
    for (auto &pair: pObj->area->roomIndexes) {
        RoomIndexData *pRoom = pair.second;

        if (get_obj_resets_in_room(pRoom, pObj->vnum, pArea, where))
            return true;
    }

    // Scan resets for each room.
    for (auto &r: roomIndexMap) {
        RoomIndexData *pRoom = r.second;
        if (pRoom->areaIndex != pObj->area 
                && get_obj_resets_in_room(pRoom, pObj->vnum, pArea, where))
            return true;
    }

    return false;
}

static StringList searcher_param_anti(OBJ_INDEX_DATA *pObj)
{
    StringList anti;
    if (IS_SET(pObj->extra_flags, ITEM_ANTI_GOOD|ITEM_ANTI_EVIL|ITEM_ANTI_NEUTRAL)) {
        if (!IS_SET(pObj->extra_flags, ITEM_ANTI_GOOD)) anti.push_back("{YG{x");
        if (!IS_SET(pObj->extra_flags, ITEM_ANTI_EVIL)) anti.push_back("{RE{x");
        if (!IS_SET(pObj->extra_flags, ITEM_ANTI_NEUTRAL)) anti.push_back("N");
    }
    return anti;                    
}

static DLString searcher_param_asterix(OBJ_INDEX_DATA *pObj)
{
    bool clr_aff = !p.aff.empty() || !p.det.empty() || !p.vuln.empty() || !p.res.empty() || !p.imm.empty();
    bool clr_fenia = !p.fenia.empty();
    bool clr_skills = !p.learned.empty();

    DLString aff = " ";
    if (clr_skills) {
        aff = (clr_aff || clr_fenia) ? "{M*{x" : "{m*{x";
    } else if (clr_fenia) {
        aff = clr_aff ? "{G*{x" : "{g*{x";
    } else if (clr_aff) {
        aff = "{C*{x";
    }
    return aff;
}

static DLString searcher_param_class(MOB_INDEX_DATA *pMob)
{
    StringList act;
    if (IS_SET(pMob->act, ACT_CLERIC)) act.push_back("C");
    if (IS_SET(pMob->act, ACT_MAGE)) act.push_back("M");
    if (IS_SET(pMob->act, ACT_WARRIOR)) act.push_back("W");
    if (IS_SET(pMob->act, ACT_THIEF)) act.push_back("T");
    if (IS_SET(pMob->act, ACT_VAMPIRE)) act.push_back("V");
    if (IS_SET(pMob->act, ACT_UNDEAD)) act.push_back("N");
    return act.join("");
}

static DLString searcher_param_sex(MOB_INDEX_DATA *pMob)
{
    StringList sex;
    sex.push_back(sex_table.name(pMob->sex).substr(0, 1));
    if (pMob->gram_number != Grammar::Number::SINGULAR)
        sex.push_back("P");
    return sex.join("");
}

class SearcherDumpTask : public SchedulerTaskRoundPlugin {
public:
    typedef ::Pointer<SearcherDumpTask> Pointer;
 
    virtual int getPriority( ) const
    {
        return SCDP_ROUND + 30;
    }

    virtual void after( )
    {
        DLScheduler::getThis( )->putTaskInSecond( 4 * Date::SECOND_IN_HOUR, Pointer( this ) );
    }

    virtual void run( )
    {   
        if (dreamland->hasOption(DL_BUILDPLOT))
            return;

        dumpAll();
    }

    void dumpAll()
    {
        LogStream::sendNotice() << "Dumping searcher db to disk." << endl;
        // Runs on the main thread at boot and every 4 hours: log it if slow.
        ProfilerBlock profiler("searcher_dump", 500);
        dumpArmor();
        dumpWeapon();
        dumpMagic();
        dumpPets();
    }

    bool dumpPets() 
    {
        ostringstream buf;
        Json::Value dump;

        // Shop pets carry the Fenia 'pet' or 'rat' behavior.
        // Indexes resolved once: findExisting is slow.
        Behavior *petBhv = behaviorManager->findExisting("pet");
        Behavior *ratBhv = behaviorManager->findExisting("rat");
        int petNdx = petBhv ? petBhv->getIndex() : -1;
        int ratNdx = ratBhv ? ratBhv->getIndex() : -1;

        for (int i = 0; i < MAX_KEY_HASH; i++)
        for (MOB_INDEX_DATA *pMob = mob_index_hash[i]; pMob; pMob = pMob->next) {
            if (area_unlisted(pMob->area))
                continue;

            bool fenPet = petNdx >= 0 && pMob->behaviors.isSet(petNdx);
            bool fenRat = ratNdx >= 0 && pMob->behaviors.isSet(ratNdx);
            if (!fenPet && !fenRat)
                continue;

            // Level-adaptive pets take the buyer's level: the export shows -1.
            bool adaptive = mob_index_pet_adaptive(pMob);

            Json::Value pet;
            pet["vnum"] = pMob->vnum;
            json_lang_string(pet, "name", pMob->short_descr);
            pet["level"] = (adaptive ? -1 : pMob->level);
            pet["act"] = act_flags.names(pMob->act & ~(ACT_IS_NPC|ACT_NOALIGN|ACT_OUTDOORS|ACT_INDOORS|ACT_SENTINEL|ACT_SCAVENGER|ACT_NOPURGE|ACT_STAY_AREA|ACT_NOTRACK|ACT_NOWHERE));
            pet["aff"] = affect_flags.names(pMob->affected_by & ~(AFF_INFRARED));
            pet["off"] = off_flags.names(pMob->off_flags & ~(ASSIST_ALIGN|ASSIST_VNUM|ASSIST_RACE|OFF_FADE));
            json_lang_area(pet, "area", pMob->area);
            dump.append(pet);
        }

        try {
            Json::FastWriter writer;
            DLFileStream("/tmp", "db_pets", ".json").fromString(
                koi2utf(writer.write(dump))
            );
        } catch (const ExceptionDBIO &ex) {
            LogStream::sendError() << ex.what() << endl;
            return false;
        }

        return true;
    }

    bool dumpArmor()
    {
        Json::Value dump;

        for (int i = 0; i < MAX_KEY_HASH; i++)
        for (OBJ_INDEX_DATA *pObj = obj_index_hash[i]; pObj; pObj = pObj->next) {
            bitstring_t wear = pObj->wear_flags;
            REMOVE_BIT(wear, ITEM_TAKE);
            DLString wearloc;
            
            // Limit obj level by 100.
            if (pObj->level > LEVEL_MORTAL)
                continue;

            // Ignore items you can't even take.
            if (!IS_SET(pObj->wear_flags, ITEM_TAKE))
                continue;
            // Ignore items without wear flags.
            if (wear == 0 && pObj->item_type != ITEM_LIGHT)
                continue;
            // Ignore weapons, they're shown in another table.
            if (pObj->item_type == ITEM_WEAPON) 
                continue;
            // Random armor keeps its hand-made name and base stats: still listed.
            if (item_is_random(pObj) && !item_is_random_armor(pObj))
                continue;

            // Quirk with light wearlocation.
            if (wear == 0) 
                wearloc = "light";
            else
                wearloc = wear_flags.messages(wear);

            // Format object item type and damage roll.
            DLString itemtype = item_table.message( pObj->item_type );
            
            // Object name is emitted per language further down.
        
            // Find all bonuses.
            int hr=0, dr=0, hp=0, svs=0, mana=0, move=0;
            int str=0, inta=0, wis=0, dex=0, con=0, cha=0, ac=0;
            DLString aff,det,imm,res,vuln;
            DLString align;

            for (auto &paf: pObj->affected) {
                int m = paf->modifier;

                switch (paf->location) {
                case APPLY_STR: str+=m; break;
                case APPLY_INT: inta+=m; break;
                case APPLY_WIS: wis+=m; break;
                case APPLY_DEX: dex+=m; break;
                case APPLY_CON: con+=m; break;
                case APPLY_CHA: cha+=m; break;
                case APPLY_HIT: hp+=m; break;
                case APPLY_MANA: mana+=m; break;
                case APPLY_MOVE: move+=m; break;
                case APPLY_HITROLL: hr+=m; break;
                case APPLY_DAMROLL: dr+=m; break;
                case APPLY_AC: ac+=m; break;
                default: if (is_save_apply( paf->location )) svs += m; break;
                }
                
                const FlagTable *table = paf->bitvector.getTable();
                if (table) {    
                    DLString *pStr = 0;

                    if (table == &detect_flags)
                        pStr = &det;
                    else if (table == &affect_flags)
                        pStr = &aff;
                    else if (table == &imm_flags)
                        pStr = &imm;
                    else if (table == &res_flags)
                        pStr = &res;
                    else if (table == &vuln_flags)
                        pStr = &vuln;

                    if (pStr)
                        (*pStr) << table->names(paf->bitvector) << " ";
                }
            }

            if (IS_SET(pObj->extra_flags, ITEM_ANTI_GOOD|ITEM_ANTI_EVIL|ITEM_ANTI_NEUTRAL)) {
                if (!IS_SET(pObj->extra_flags, ITEM_ANTI_GOOD)) align << "G";
                if (!IS_SET(pObj->extra_flags, ITEM_ANTI_EVIL)) align << "E";
                if (!IS_SET(pObj->extra_flags, ITEM_ANTI_NEUTRAL)) align << "N";
            }


            // Potions, containers etc often can be held but do nothing - ignore them.
            bool useless = false;
            if (wear == ITEM_HOLD) {
                useless = str == 0 && inta == 0 && wis == 0 && dex == 0 && con == 0 && cha == 0
                    && hp == 0 && mana == 0 && move == 0 && hr == 0 && dr == 0
                    && svs == 0 && ac == 0;
                // TODO check affects
            }

            if (useless)
                continue;

            // Find item resets and ignore items without resets and from clan areas.
            XMLMultiString where;
            AreaIndexData *pArea;
            useless = !get_obj_resets( pObj, pArea, where );
            if (useless)
                continue;
            if (area_unlisted(pArea) || area_unlisted(pObj->area))
                continue;


            Json::Value a;
            a["vnum"] = pObj->vnum;
            json_lang_string(a, "name", pObj->short_descr, true);
            a["level"] = pObj->level;
            a["wearloc"] = wearloc;
            a["itemtype"] = itemtype;

            // For 'noident' items only return a subset of fields.
            if (!IS_SET(pObj->extra_flags, ITEM_NOIDENT)) {
                a["hr"] = hr;
                a["dr"] = dr;
                a["hp"] = hp;
                a["mana"] = mana;
                a["move"] = move;
                a["saves"] = svs;
                searcher_saves_pm( a, pObj->level, svs );
                a["stat_str"] = str;
                a["stat_int"] = inta;
                a["stat_wis"] = wis;
                a["stat_dex"] = dex;
                a["stat_con"] = con;
                a["stat_cha"] = cha;
                a["align"] = align;
                json_armor_class(a, pObj, ac);
            } else {
                a["hr"] = a["dr"] = a["hp"] = 
                a["mana"] = a["move"] = a["saves"] = 
                a["stat_str"] = a["stat_int"] = 
                a["stat_wis"] = a["stat_dex"] = 
                a["stat_con"] = a["stat_cha"] = 
                a["align"] = 
                a["ac_pierce"] = a["ac_bash"] = 
                a["ac_slash"] = a["ac_exotic"] = "-";
            }

            json_lang_area(a, "area", pArea);
            json_lang_string(a, "where", where);
            a["limit"] = pObj->limit;
            a["random"] = item_is_random_armor(pObj) ? 1 : 0;
            dump.append(a);
        }

        try {
            Json::FastWriter writer;
            DLFileStream("/tmp", "db_armor", ".json").fromString(
                koi2utf(writer.write(dump))
            );
        } catch (const ExceptionDBIO &ex) {
            LogStream::sendError() << ex.what() << endl;
            return false;
        }

        return true;
    }

    bool dumpWeapon()
    {
        Json::Value dump;

        for (int i = 0; i < MAX_KEY_HASH; i++)
        for (OBJ_INDEX_DATA *pObj = obj_index_hash[i]; pObj; pObj = pObj->next) {
            bitstring_t wear = pObj->wear_flags;
            REMOVE_BIT(wear, ITEM_TAKE);
            DLString wearloc;
            
            // Limit obj level by 100.
            if (pObj->level > LEVEL_MORTAL)
                continue;

            // Ignore items you can't even take.
            if (!IS_SET(pObj->wear_flags, ITEM_TAKE))
                continue;
            // Only dump weapons. An arrow can be 'held' so can't ignore non-wieldable ones.
            if (wear == 0 || pObj->item_type != ITEM_WEAPON)
                continue;
            if (item_is_random(pObj))
                continue;

            // Format weapon class, special flags and damage.
            DLString weaponClass = weapon_class.name( pObj->value[0] );
            int d1 = pObj->value[1];
            int d2 = pObj->value[2];
            int ave = weapon_ave(pObj);
            
            // Object name is emitted per language further down.
        
            // Find all bonuses.
            int hr=0, dr=0, hp=0, svs=0, mana=0, move=0;
            int str=0, inta=0, wis=0, dex=0, con=0, cha=0, size=0;
            DLString align;

            for (auto &paf: pObj->affected) {
                int m = paf->modifier;

                switch (paf->location) {
                case APPLY_STR: str+=m; break;
                case APPLY_INT: inta+=m; break;
                case APPLY_WIS: wis+=m; break;
                case APPLY_DEX: dex+=m; break;
                case APPLY_CON: con+=m; break;
                case APPLY_CHA: cha+=m; break;
                case APPLY_HIT: hp+=m; break;
                case APPLY_MANA: mana+=m; break;
                case APPLY_MOVE: move+=m; break;
                case APPLY_HITROLL: hr+=m; break;
                case APPLY_DAMROLL: dr+=m; break;
                case APPLY_SIZE: size+=m; break;
                default: if (is_save_apply( paf->location )) svs += m; break;
                }
            }
            
            if (IS_SET(pObj->extra_flags, ITEM_ANTI_GOOD|ITEM_ANTI_EVIL|ITEM_ANTI_NEUTRAL)) {
                if (!IS_SET(pObj->extra_flags, ITEM_ANTI_GOOD)) align << "G";
                if (!IS_SET(pObj->extra_flags, ITEM_ANTI_EVIL)) align << "E";
                if (!IS_SET(pObj->extra_flags, ITEM_ANTI_NEUTRAL)) align << "N";
            }

            // Find item resets and ignore items without resets and from clan areas.
            XMLMultiString where;
            AreaIndexData *pArea;
            bool useless = !get_obj_resets( pObj, pArea, where );
            if (useless)
                continue;
            if (area_unlisted(pArea) || area_unlisted(pObj->area))
                continue;


            Json::Value w;
            w["vnum"] = pObj->vnum;
            json_lang_string(w, "name", pObj->short_descr, true);
            w["level"] = pObj->level;
            w["wclass"] = weaponClass;

            // For 'noident' items only show a subset of fields.
            if (!IS_SET(pObj->extra_flags, ITEM_NOIDENT)) {
                json_lang_flags(w, "special", weapon_type2, pObj->value[4]);
                json_lang_string(w, "wtype", weapon_type_name(pObj));
                w["hits"] = json_weapon_hits(pObj);
                w["d1"] = d1;
                w["d2"] = d2;
                w["ave"] = ave;
                w["hr"] = hr;
                w["dr"] = dr;
                w["hp"] = hp;
                w["mana"] = mana;
                w["saves"] = svs;
                searcher_saves_pm( w, pObj->level, svs );
                w["stat_str"] = str;
                w["stat_int"] = inta;
                w["stat_wis"] = wis;
                w["stat_dex"] = dex;
                w["stat_con"] = con;
                w["align"] = align;
            } else {
                w["special"] = w["specialEn"] = w["specialUa"] = 
                w["wtype"] = w["wtypeEn"] = w["wtypeUa"] = w["hits"] = 
                w["d1"] = w["d2"] = w["ave"] = 
                w["hr"] = w["dr"] = w["hp"] = 
                w["mana"] = w["saves"] = 
                w["stat_str"] = w["stat_int"] = 
                w["stat_wis"] = w["stat_dex"] = 
                w["stat_con"] = w["align"] = "-";
            }

            json_lang_area(w, "area", pArea);
            json_lang_string(w, "where", where);
            w["limit"] = pObj->limit;
            dump.append(w);
        }

        try {
            Json::FastWriter writer;
            DLFileStream("/tmp", "db_weapon", ".json").fromString(
                koi2utf(writer.write(dump))
            );
        } catch (const ExceptionDBIO &ex) {
            LogStream::sendError() << ex.what() << endl;
            return false;
        }

        return true;
    }

    bool dumpMagic()
    {
        Json::Value dump;

        for (int i = 0; i < MAX_KEY_HASH; i++)
        for (OBJ_INDEX_DATA *pObj = obj_index_hash[i]; pObj; pObj = pObj->next) {
            // Limit obj level by 100.
            if (pObj->level > LEVEL_MORTAL)
                continue;

            // Ignore weird items.
            if (!IS_SET(pObj->wear_flags, ITEM_TAKE))
                continue;
             
            DLString itemtype = item_table.name( pObj->item_type );
            int spellLevel = 0;
            int charges = 0;
            // One spell column per site language. getNameFor(LANG_UA) falls back
            // to RU, then EN, for a spell with no Ukrainian name yet.
            StringSet spells, ruspells, spellsUa;
            Skill *skill;

            // Only dump magic items; collect properties.
            switch (pObj->item_type) {
            case ITEM_SCROLL:
            case ITEM_POTION:
            case ITEM_PILL:
                spellLevel = pObj->value[0];
                charges = 1;

                for (int i = 1; i <= 4; i++) 
                    if ((skill = SkillManager::getThis( )->find( pObj->value[i] ) ))
                        if (skill->getIndex( ) != gsn_none) {
                            spells.insert(skill->getName());
                            ruspells.insert(skill->getRussianName());
                            spellsUa.insert(skill->getNameFor(LANG_UA));
                        }
                
                break;

            case ITEM_WAND:
            case ITEM_STAFF:
                spellLevel = pObj->value[0];
                charges = pObj->value[2];
                
                if ((skill = SkillManager::getThis( )->find( pObj->value[3] ) ))
                    if (skill->getIndex( ) != gsn_none) {
                        spells.insert(skill->getName());
                        ruspells.insert(skill->getRussianName());
                        spellsUa.insert(skill->getNameFor(LANG_UA));
                    }

                break;

            case ITEM_WARP_STONE:
                // Warpstones don't have any fields (although might consider 
                // introducing 'charges' field).
                break;

            case ITEM_SPELLBOOK:
                // For spellbooks, display max quality as spell level for now.
                // Show 'total pages' as 'charges' field.
                spellLevel = pObj->value[2];
                charges = pObj->value[0];
                break;

            default:
                continue;
            }

            // Object name is emitted per language further down.

            // Find item resets and ignore items without resets and from clan areas.
            XMLMultiString where;
            AreaIndexData *pArea;
            bool useless = !get_obj_resets( pObj, pArea, where );
            if (useless)
                continue;
            if (area_unlisted(pArea) || area_unlisted(pObj->area))
                continue;

                
            Json::Value wand;
            wand["vnum"] = pObj->vnum;
            json_lang_string(wand, "name", pObj->short_descr, true);
            wand["level"] = pObj->level;
            wand["itemtype"] = itemtype;

            // For 'noident' items only show a subset of fields.
            if (!IS_SET(pObj->extra_flags, ITEM_NOIDENT)) {
                wand["spellLevel"] = spellLevel;
                wand["charges"] = charges;
                wand["spells"] = spells.toString();
                wand["ruspells"] = ruspells.toString();
                wand["spellsUa"] = spellsUa.toString();
            } else {
                wand["spellLevel"] = wand["charges"] = "-";
                wand["spells"] = wand["ruspells"] = wand["spellsUa"] = "-";
            }

            json_lang_area(wand, "area", pArea);
            json_lang_string(wand, "where", where);
            wand["limit"] = pObj->limit;
            dump.append(wand);
        }

        try {
            Json::FastWriter writer;
            DLFileStream("/tmp", "db_magic", ".json").fromString(
                koi2utf(
                    writer.write(dump))
            );
        } catch (const ExceptionDBIO &ex) {
            LogStream::sendError() << ex.what() << endl;
            return false;
        }

        return true;
    }
};

PluginInitializer<SearcherDumpTask> initSearcherDumpTask;

/* Example syntax:
 * searcher q type='armor' ad level > 50 and level < 60 and wearloc='neck' and vuln != ''
 */
CMDRUNP(searcher)
{
    DLString args = argument;
    DLString arg = args.getOneArgument();
    SearcherDumpTask task;

    if (arg_is_all(arg)) {
        task.dumpAll();
        ch->pecho("Created 4 JSON files in /tmp, check logs for any errors.");
        return;
    }

    if (arg_is(arg, "pets")) {
        if (task.dumpPets())
            ch->pecho("Created /tmp/db_pets.json file.");
        else
            ch->pecho("Error occurred, please check the logs.");
        
        return;
    }

    if (arg_is(arg, "armor")) {
        if (task.dumpArmor()) 
            ch->pecho("Created /tmp/db_armor.json file.");
        else
            ch->pecho("Error occurred, please check the logs.");

        return;
    }

    if (arg_is(arg, "magic")) {
        if (task.dumpMagic()) 
            ch->pecho("Created /tmp/db_magic.json file.");
        else
            ch->pecho("Error occurred, please check the logs.");

        return;
    }
    
    if (arg_is(arg, "weapon")) {
        if (task.dumpWeapon()) 
            ch->pecho("Created /tmp/db_weapon.json file.");
        else
            ch->pecho("Error occurred, please check the logs.");

        return;
    }

    if (arg_is(arg, "query")) {

        if (args.empty()) {
            ch->pecho("Usage: searcher q <query string>\nSee 'help searcher' for details.");
            return;
        }
    
        try {
            Profiler prof;
            int cnt = 0;
            vector<list<DLString> > output(MAX_LEVEL+1);
            DLString lineFormat = 
                web_cmd(ch, "oedit $1", "%5d") + " {C%3d{x {y%-10s{x {y%-10s{x %-20.20s %-3s %1s {%s%3d {%s%3d {%s%3d {%s%3d {%s%3d {D%s{x\n";

            prof.start();

            for (int i = 0; i < MAX_KEY_HASH; i++)
            for (OBJ_INDEX_DATA *pObj = obj_index_hash[i]; pObj; pObj = pObj->next) {
                if (!IS_SET(pObj->wear_flags, ITEM_TAKE))
                    continue;
                if (pObj->level > MAX_LEVEL)
                    continue;

                if (searcher_parse(pObj, args.c_str())) {
                    StringList anti = searcher_param_anti(pObj);
                    DLString aff = searcher_param_asterix(pObj);

                    DLString line = 
                        fmt(NULL, lineFormat.c_str(), 
                                    pObj->vnum,
                                    pObj->level, 
                                    p.itemtype.c_str(),
                                    p.wear.substr(0, 10).c_str(),
                                    russian_case(pObj->short_descr[RU], '1').c_str(),
                                    anti.join("").c_str(),
                                    aff.c_str(),
                                    (p.hr != 0 ? "C": "w"), p.hr, 
                                    (p.dr != 0 ? "C": "w"), p.dr, 
                                    (p.hp != 0 ? "C": "w"), p.hp, 
                                    (p.mana != 0 ? "C": "w"), p.mana, 
                                    (p.saves != 0 ? "C": "w"), p.saves, 
                                    pObj->area->getName().c_str());

                    XMLMultiString where;
                    AreaIndexData *pArea;
                    if (IS_SET(pObj->area->area_flag, AREA_HIDDEN) || !get_obj_resets(pObj, pArea, where)) {
                        line.colourstrip();
                        line = "{D" + line + "{x";
                    }

                    output[pObj->level].push_back(line);
                    cnt++;
                }
            } 
    
            ostringstream buf;
            buf << fmt(0, "{W%5s %3s %-10s %-10s %-20.20s %-3s %1s %3s %3s %3s %3s %3s %s{x\n", 
                            "VNUM", "LVL", "TYPE", "WEAR", "NAME", "ALG", "A", "HR", "DR", "HP", "MAN", "SVS", "AREA");
            for (size_t lvl = 0; lvl < output.size(); lvl++) {
                const list<DLString> &lines = output[lvl];
                for (list<DLString>::const_iterator l = lines.begin(); l != lines.end(); l++)
                    buf << *l;
            }

            prof.stop();
            buf << "Found " << cnt << " entries, search took " << prof.msec() << " ms." << endl;
            buf << "{WA{x field: {C*{x imm/res/vuln/det, {g*{x Fenia trigger, {m*{x skill bonus, "
                << "{G*{x Fenia trigger plus imm/res, {M*{x skill bonus plus anything else." << endl;
     
            page_to_char(buf.str().c_str(), ch);
        } catch (const Exception &ex) {
            ch->pecho(ex.what());
        }

        return;
    }

    if (arg_is(arg, "wquery")) {

        if (args.empty()) {
            ch->pecho("Usage: searcher wq <query string>\nSee 'help searcher' for details.");
            return;
        }
    
        try {
            Profiler prof;
            int cnt = 0;
            vector<list<DLString> > output(MAX_LEVEL+1);
            DLString lineFormat = 
                web_cmd(ch, "oedit $1", "%5d") + " {C%3d{x {y%-7s{x %-20.20s{x {W%2d %2d %3d{x %-10s {%s%3d {%s%3d {%s%3d{x %-3s %1s {D%2d{w/{D%-2d{w {c%3d{x %s{x\r\n";

            prof.start();

            for (int i = 0; i < MAX_KEY_HASH; i++)
            for (OBJ_INDEX_DATA *pObj = obj_index_hash[i]; pObj; pObj = pObj->next) {
                if (!IS_SET(pObj->wear_flags, ITEM_TAKE))
                    continue;
                if (pObj->level > MAX_LEVEL)
                    continue;
                if (pObj->item_type != ITEM_WEAPON)
                    continue;

                if (searcher_parse(pObj, args.c_str())) {
                    StringList anti = searcher_param_anti(pObj);
                    DLString aff = searcher_param_asterix(pObj);
                    int countInGame = pObj->instances.size();
                    int countProfiles = pObj->count - countInGame;

                    DLString line = 
                        fmt(NULL, lineFormat.c_str(), 
                                    pObj->vnum,
                                    pObj->level, 
                                    p.wclass.c_str(),
                                    russian_case(pObj->short_descr[RU], '1').c_str(),
                                    p.d1, p.d2, p.ave, 
                                    p.damage.c_str(),
                                    (p.hr != 0 ? "C": "w"), p.hr, 
                                    (p.dr != 0 ? "C": "w"), p.dr, 
                                    (p.hp != 0 ? "C": "w"), p.hp, 
                                    anti.join("").c_str(),
                                    aff.c_str(),
                                    countInGame, countProfiles,
                                    pObj->weight, 
                                    p.wflags.c_str());

                    XMLMultiString where;
                    AreaIndexData *pArea;
                    if (IS_SET(pObj->area->area_flag, AREA_HIDDEN) || !get_obj_resets(pObj, pArea, where)) {
                        line.colourstrip();
                        line = "{D" + line + "{x";
                    }

                    output[pObj->level].push_back(line);
                    cnt++;
                }
            } 
    
            ostringstream buf;
            buf << fmt(0, "{W%5s %3s %-7s %-20.20s %-2s %-2s %3s %-10s %3s %3s %3s %-3s %1s %-5s %3s %s{x\r\n",
                            "VNUM", "LVL", "WCLASS", "NAME", "D1", "D2", "AVE", "DAMAGE", "HR", "DR", "HP", "ALG", "A", "CNT", "WGT", "WFLAGS");
            for (size_t lvl = 0; lvl < output.size(); lvl++) {
                const list<DLString> &lines = output[lvl];
                for (list<DLString>::const_iterator l = lines.begin(); l != lines.end(); l++)
                    buf << *l;
            }

            prof.stop();
            buf << endl << "Found " << cnt << " entries, search took " << prof.msec() << " ms." << endl;
            buf << "{WA{x field: {C*{x imm/res/vuln/det, {g*{x Fenia trigger, {m*{x skill bonus, "
                << "{G*{x Fenia trigger plus imm/res, {M*{x skill bonus plus anything else." << endl
                << "{WCNT{x field: in-game count {W/{x profile count." << endl;
     
            page_to_char(buf.str().c_str(), ch);
        } catch (const Exception &ex) {
            ch->pecho(ex.what());
        }

        return;
    }

    if (arg_is(arg, "squery")) {

        if (args.empty()) {
            ch->pecho("Usage: searcher sq <query string>\nSee 'help searcher' for details.");
            return;
        }
    
        try {
            Profiler prof;
            int cnt = 0;
            vector<list<DLString> > output(MAX_LEVEL+1);
            DLString lineFormat = 
                web_cmd(ch, "oedit $1", "%5d") + " {C%3d{x {y%-7s{x %-20.20s{x {W%3d %2d %s{x\r\n";

            prof.start();

            for (int i = 0; i < MAX_KEY_HASH; i++)
            for (OBJ_INDEX_DATA *pObj = obj_index_hash[i]; pObj; pObj = pObj->next) {
                if (!IS_SET(pObj->wear_flags, ITEM_TAKE))
                    continue;
                if (pObj->level > MAX_LEVEL)
                    continue;
                if (pObj->item_type != ITEM_PILL && pObj->item_type != ITEM_POTION
                    && pObj->item_type != ITEM_SCROLL
                    && pObj->item_type != ITEM_STAFF && pObj->item_type != ITEM_WAND)
                    continue;

                if (searcher_parse(pObj, args.c_str())) {
                    StringList anti = searcher_param_anti(pObj);
                    DLString aff = searcher_param_asterix(pObj);

                    DLString line = 
                        fmt(NULL, lineFormat.c_str(), 
                                    pObj->vnum,
                                    pObj->level, 
                                    p.itemtype.c_str(),
                                    russian_case(pObj->short_descr[RU], '1').c_str(),
                                    p.power, p.charges, p.spells.c_str());

                    XMLMultiString where;
                    AreaIndexData *pArea;
                    if (IS_SET(pObj->area->area_flag, AREA_HIDDEN) || !get_obj_resets(pObj, pArea, where)) {
                        line.colourstrip();
                        line = "{D" + line + "{x";
                    }

                    output[pObj->level].push_back(line);
                    cnt++;
                }
            } 
    
            ostringstream buf;
            buf << fmt(0, "{W%5s %3s %-7s %-20.20s %3s %2s %s{x\r\n",
                            "VNUM", "LVL", "TYPE", "NAME", "PWR", "CHG", "SPELLS");
            for (size_t lvl = 0; lvl < output.size(); lvl++) {
                const list<DLString> &lines = output[lvl];
                for (list<DLString>::const_iterator l = lines.begin(); l != lines.end(); l++)
                    buf << *l;
            }

            prof.stop();
            buf << endl << "Found " << cnt << " entries, search took " << prof.msec() << " ms." << endl;
            buf << "{WPWR{x: spell power level, {WCHG{x: number of charges." << endl;
     
            page_to_char(buf.str().c_str(), ch);
        } catch (const Exception &ex) {
            ch->pecho(ex.what());
        }

        return;
    }

    if (arg_is(arg, "mquery")) {

        if (args.empty()) {
            ch->pecho("Usage: searcher mq <query string>\nSee 'help searcher' for details.");
            return;
        }
    
        try {
            Profiler prof;
            int cnt = 0;
            int maxLevel = LEVEL_MORTAL * 2;
            vector<list<DLString> > output(maxLevel+1);
            DLString lineFormat = 
                web_cmd(ch, "medit $1", "%5d") 
                    + " {C%3d{x {G%-8.8s{x %-20.20s " 
                    + web_cmd(ch, "raceedit $1", "{y%-12.12s")
                    + " {y%3.3s {M%2s {r%10.10s {D%s{x\n";

            prof.start();

            for (int i = 0; i < MAX_KEY_HASH; i++)
            for (MOB_INDEX_DATA *pMob = mob_index_hash[i]; pMob; pMob = pMob->next) {
                if (pMob->level > maxLevel)
                    continue;

                if (searcher_parse(pMob, args.c_str())) {
                    DLString name = russian_case(pMob->short_descr[RU], '1');
                    if (pMob->description[RU].empty())
                        name = "{R*{x" + name;

                    DLString line = 
                        fmt(NULL, lineFormat.c_str(), 
                                    pMob->vnum,
                                    pMob->level, 
                                    MobBody::tiers().name(pMob->tier).c_str(),
                                    name.c_str(),
                                    pMob->race.c_str(),
                                    searcher_param_class(pMob).c_str(),
                                    searcher_param_sex(pMob).c_str(),
                                    weapon_flags.name(pMob->dam_type).c_str(),
                                    pMob->area->getName().c_str());

                    XMLMultiString where;
                    AreaIndexData *pArea;
                    if (IS_SET(pMob->area->area_flag, AREA_HIDDEN) || !get_mob_resets(pMob, pArea, where)) {
                        line.colourstrip();
                        line = "{D" + line + "{x";
                    }

                    output[pMob->level].push_back(line);
                    cnt++;
                }
            } 
    
            ostringstream buf;
            buf << fmt(0, "{W%5s %3s %-8.8s %-20.20s %-12.12s %-3.3s %2s %10s %s{x\n", 
                            "VNUM", "LVL", "TIER", "NAME", "RACE", "CLS", "SX", "DAMTYPE", "AREA");
            for (size_t lvl = 0; lvl < output.size(); lvl++) {
                const list<DLString> &lines = output[lvl];
                for (list<DLString>::const_iterator l = lines.begin(); l != lines.end(); l++)
                    buf << *l;
            }

            prof.stop();
            buf << "Found " << cnt << " entries, search took " << prof.msec() << " ms." << endl;
            buf << "Fields: {R*{x - no description, CLS - class Mage/Thief/Cleric/Warrior/Necro/Vamp, SX - sex+number" << endl;
     
            page_to_char(buf.str().c_str(), ch);
        } catch (const Exception &ex) {
            ch->pecho(ex.what());
        }

        return;
    }

    ch->pecho("Usage:\nsearcher all\nsearcher armor|weapon|magic|pets\n"
               "searcher q <item query>\n"
               "searcher wq <weapon query>\n"
               "searcher sq <magic item query>\n"
               "searcher mq <mob query>\n");
}
