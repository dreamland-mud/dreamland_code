#include "weapontier.h"
#include "core/object.h"
#include "behavior.h"
#include "dl_math.h"
#include "merc.h"
#include "def.h"
#include "date.h"

BHV(random_weapon);
BHV(random_armor);

/*-----------------------------------------------------------------------------
 * Weapon tiers
 *-----------------------------------------------------------------------------*/
void weapon_tier_t::fromJson(const Json::Value &value)
{
    num = value["num"].asInt();
    rname = value["rname"].asString();
    aura = value["aura"].asString();
    colour = value["colour"].asString();
    extra.fromJson(value["extra"]);
    min_points = value["min_points"].asInt();
    max_points = value["max_points"].asInt();
    worst_penalty = value.isMember("max_penalty") ? value["max_penalty"].asInt() : -1000;
    min_m = value["min_m"].asInt();
    max_m = value["max_m"].asInt();
    worst_penalty_m = value.isMember("max_penalty_m") ? value["max_penalty_m"].asInt() : -1000;
    max_affixes_m = value["max_affixes_m"].asInt();
    min_affixes_m = value.isMember("min_affixes_m") ? value["min_affixes_m"].asInt() : max_affixes_m;
    max_negatives_m = value["max_negatives_m"].asInt();
    days = value.isMember("days") ? value["days"].asInt() : value["weeks"].asInt() * 7;
    chance = value["chance"].asInt();
}

int weapon_tier_t::timer() const
{
    return days > 0 ? days * Date::SECOND_IN_DAY / Date::SECOND_IN_MINUTE : 0;
}

json_vector<weapon_tier_t> weapon_tier_table;
CONFIGURABLE_LOADED(fight, weapon_tiers)
{
    weapon_tier_table.fromJson(value);
}

int random_weapon_tier_range(int bestTier, int worstTier, int legendaryPerMille)
{
    int minTier = URANGE(BEST_TIER, bestTier, WORST_TIER);
    int maxTier = URANGE(minTier, worstTier, WORST_TIER);

    // The legendary jackpot deliberately ignores the requested window: it is the
    // one way a drop can beat the tier its site asked for.
    if (legendaryPerMille > 0 && number_range(1, 1000) <= legendaryPerMille)
        return BEST_TIER;

    for (int i = minTier - 1; i < maxTier; i++)
        if (chance(weapon_tier_table[i].chance))
            return i + 1;

    return maxTier;
}

int random_weapon_tier(int bestTier, int legendaryPerMille)
{
    return random_weapon_tier_range(bestTier, WORST_TIER, legendaryPerMille);
}

static int valid_tier(const DLString &tierName)
{
    if (!tierName.isNumber())
        return 0;

    int tier = tierName.toInt();        
    if (tier < BEST_TIER || tier > WORST_TIER)
        return 0;

    return tier;
}

// Recipe complexity 1..10 as an item tier: 1 common, 2 uncommon, 3 rare,
// 4-5 epic, 6-10 legendary. Same ladder as .tmp.craft.complexityTier in
// dreamland_fenia utils/craft, which colours the recipe lists.
static int recipe_tier(int complexity)
{
    if (complexity <= 0)
        return 0;
    if (complexity <= 3)
        return WORST_TIER + 1 - complexity;
    return complexity <= 5 ? BEST_TIER + 1 : BEST_TIER;
}

int get_item_tier(Object *obj)
{
    if (obj->item_type == ITEM_RECIPE)
        return recipe_tier(obj->value2());

    DLString tierName = obj->getProperty("tier");
    return valid_tier(tierName);
}

int get_item_tier(OBJ_INDEX_DATA *pObj)
{
    DLString tierName = pObj->getProperty("bestTier");

    if (tierName.empty())
        return 0;

    return valid_tier(tierName);
}

DLString get_tier_aura(Object *obj)
{
    int tier = get_item_tier(obj);
    if (tier > 0) {
        weapon_tier_t &one_tier = weapon_tier_table[tier - 1];
        return one_tier.aura;
    }

    return DLString::emptyString;
}

bool item_is_random(obj_index_data *pObj) 
{
    return pObj->behaviors.isSet(bhv_random_weapon) || pObj->behaviors.isSet(bhv_random_armor);
}

bool item_is_random_armor(obj_index_data *pObj)
{
    return pObj->behaviors.isSet(bhv_random_armor);
}

