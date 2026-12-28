#include <algorithm>
#include <map>

#include "rageoath.h"
#include "magicitemgenerator.h"
#include "follow_utils.h"
#include "clanownshook.h"
#include "damage_impl.h"
#include "damageflags.h"
#include "fight_safe.h"

#include "fenia/exceptions.h"
#include "fenia/register-impl.h"
#include "wrapperbase.h"
#include "feniamanager.h"
#include "reglist.h"

#include "skillreference.h"
#include "skillgroup.h"
#include "spell.h"
#include "skill.h"
#include "skillmanager.h"
#include "core/object.h"
#include "clanreference.h"
#include "profession.h"
#include "religion.h"
#include "pcharacter.h"
#include "act.h"
#include "l10n.h"
#include "merc.h"
#include "dreamland.h"
#include "def.h"
#include "fenia_utils.h"
#include "msp.h"

CLAN(battlerager);
PROF(cleric);
PROF(paladin);
GSN(spellbane);
GROUP(arcane);
GROUP(transportation);

/** Zealotry by rank when the clan plugin is unloaded; the clan XML rankPower is the live table. */
static const int DEFAULT_ZEAL[] = { 30, 37, 44, 51, 58, 65, 72, 79, 86 };
static const int RANK_COUNT = sizeof( DEFAULT_ZEAL ) / sizeof( *DEFAULT_ZEAL );
/** A spellbane outside the clan (a mob, a borrowed skill) keeps the old flat 2/3 for players. */
static const int OUTSIDER_ZEAL = 67;
/** Offensive prayers start to bounce off at this rank. */
static const int PRAYER_DEFLECT_RANK = 3;
/** Highest rank that receives heals, and cures. */
static const int HEALS_MAX_RANK = 2;
static const int CURES_MAX_RANK = 5;

static const char * const HEALS[] = {
    "heal", "superior heal", "master healing", "group heal", "refresh", "frenzy", 0
};
static const char * const CURES[] = {
    "cure poison", "cure disease", "cure blindness", 0
};
/** The Rage gods' own voice: every rank accepts it. */
static const char * const HYMN = "hymn of rage";
/** Prayers a divine member may cast besides the heal and cure lists. */
static const char * const DIVINE_EXTRA[] = {
    "blade barrier", "hymn of rage", 0
};

/** Natural remedies: pills with only these spells are herbs, not magic (magic_items.json `natural`). */
static const char * const NATURAL[] = {
    "heal", "superior heal", "refresh", "cure blindness", "acute vision", "infravision",
    "cure poison", "cure disease", "fervor", "remove fear", "regeneration", "rally",
    "venom ward", 0
};

static bool listed( const char * const *list, const DLString &name )
{
    for (int i = 0; list[i]; i++)
        if (name == list[i])
            return true;
    return false;
}

// The list lives in fight/magic_items.json "natural" (the generator's pill pool
// reads it too); the built-in copy only covers a config that failed to load.
bool rage_natural_spell( const DLString &skillName )
{
    const Json::Value &natural = magic_items_config( )["natural"];
    if (!natural.isArray( ) || natural.empty( ))
        return listed( NATURAL, skillName );

    for (auto const &n: natural)
        if (n.isString( ) && skillName == n.asString( ))
            return true;
    return false;
}

bool rage_pill_magic( Object *pill )
{
    for (int i = 1; i <= 4; i++) {
        // Slot 0 is the "none" skill: an empty slot, not magic.
        if (pill->valueByIndex( i ) <= 0)
            continue;

        Skill *skill = SkillManager::getThis( )->find( pill->valueByIndex( i ) );
        if (skill && !rage_natural_spell( skill->getName( ) ))
            return true;
    }
    return false;
}

bool rage_member( Character *ch )
{
    return ch && !ch->is_npc( ) && !ch->is_immortal( ) && ch->getClan( ) == clan_battlerager;
}

int rage_rank( Character *ch )
{
    if (!rage_member( ch ))
        return -1;
    return URANGE( 0, (int)ch->getPC( )->getClanLevel( ), RANK_COUNT - 1 );
}

bool rage_divine( Character *ch )
{
    return rage_member( ch )
           && (ch->getProfession( ) == prof_cleric || ch->getProfession( ) == prof_paladin);
}

bool rage_god( Character *ch )
{
    using namespace Scripting;

    if (!ch || !FeniaManager::wrapperManager)
        return false;

    static IdRef ID_TMP( "tmp" ), ID_RELIGION( "religion" ), ID_FUNC( "isRageGod" );

    try {
        // A member of a missing namespace throws: check every level, or each
        // prayer would croak.
        Register tmp = *Context::root[ID_TMP];
        if (tmp.type != Register::OBJECT)
            return false;

        Register religion = *tmp[ID_RELIGION];
        if (religion.type != Register::OBJECT)
            return false;

        Register fn = *religion[ID_FUNC];
        if (fn.type != Register::FUNCTION)
            return false;

        RegisterList args;
        args.push_back( Register( ch->getReligion( )->getName( ) ) );
        return fn.toFunction( )->invoke( religion, args ).toBoolean( );

    } catch (const ::Exception &e) {
        FeniaManager::getThis( )->croak( 0, Register( DLString( "religion.isRageGod" ) ), e );
    }

    return false;
}

int rage_zeal( Character *ch )
{
    int rank = rage_rank( ch );
    if (rank < 0)
        return OUTSIDER_ZEAL;

    int power = clan_char_power( ch );
    return power >= 0 ? power : DEFAULT_ZEAL[rank];
}

int rage_deflect( Character *ch )
{
    int eff = gsn_spellbane->getEffective( ch );
    if (ch->is_npc( ))
        return eff;
    return eff * rage_zeal( ch ) / 100;
}

int rage_prayer_deflect( Character *ch )
{
    if (rage_rank( ch ) < PRAYER_DEFLECT_RANK)
        return 0;
    return rage_deflect( ch ) / 2;
}

bool rage_prayer_accepted( Character *caster, Character *vch, const DLString &skillName )
{
    if (vch->is_npc( ))
        return false;

    if (skillName == HYMN)
        return true;

    int rank = rage_rank( vch );
    if (rank < 0 || !rage_god( caster ))
        return false;

    if (listed( HEALS, skillName ))
        return rank <= HEALS_MAX_RANK;

    if (listed( CURES, skillName ))
        return rank <= CURES_MAX_RANK;

    return false;
}

bool rage_cast_allowed( Character *ch, const DLString &skillName )
{
    return rage_divine( ch )
           && (listed( HEALS, skillName ) || listed( CURES, skillName ) || listed( DIVINE_EXTRA, skillName ));
}

bool rage_skill_forbidden( Character *ch, Skill *skill )
{
    if (!rage_member( ch ))
        return false;

    if (skill->getSpell( ) && skill->getSpell( )->isCasted( ))
        return !rage_cast_allowed( ch, skill->getName( ) );

    return skill->hasGroup( group_arcane ) || skill->hasGroup( group_transportation );
}

bool rage_magic_allowed( Character *ch, RageMagic kind )
{
    int rank = rage_rank( ch );
    if (rank < 0)
        return true;

    switch (kind) {
    case RAGE_POTION:   return rank <= 5;
    case RAGE_PORTAL:   return rank <= 2;
    case RAGE_LANGUAGE: return rank <= 2;
    case RAGE_CARDS:    return rank <= 5;
    }

    return false;
}

void rage_magic_refuse( Character *ch )
{
    ch->pecho( _("Твоя клятва ярости слишком глубока: эта магия тебе больше не дозволена.") );
}

void rage_burn( Character *ch, int dam )
{
    if (dam <= 0 || ch->hit <= 1)
        return;

    int before = ch->hit;
    int low = ch->max_hit / 5;
    ch->hit = max( 1, ch->hit - dam );

    if (!ch->is_npc( ) && before >= low && ch->hit < low)
        msp_sound( ch, "alert/lowhp", 100, 1, 80 );
}

bool rage_own_magic( Character *ch )
{
    bool burned = number_percent( ) <= rage_deflect( ch );
    int dam = ch->max_hit / (burned ? 10 : 20);

    if (burned) {
        oldact( _("Аура ярости выжигает эту магию дотла, и боль скручивает тебя!"), ch, 0, 0, TO_CHAR );
        oldact( _("Аура ярости $c2 вспыхивает и выжигает магию дотла."), ch, 0, 0, TO_ROOM );
    }
    else {
        oldact( _("Клятва ярости напоминает о себе острой болью."), ch, 0, 0, TO_CHAR );
    }

    int before = ch->hit;
    rage_burn( ch, dam );
    if (before > 1 && ch->hit == 1)
        achievement( ch, "the_oath_remembers" );
    return burned;
}

/** When each divine member last drew mana from a deflect, by character id. */
static std::map<long long, time_t> lastFeed;

void rage_feed_priests( Character *caster, Character *vch, int mana )
{
    int gain = mana / 2;

    if (!caster || !vch || !vch->in_room || gain <= 0 || !rage_member( vch ))
        return;

    // The aura feeds on hostile magic only, never on a friend's.
    if (caster == vch || is_same_group( caster, vch ))
        return;

    time_t now = dreamland->getCurrentTime( );
    int round = std::max( 1, dreamland->getPulseViolence( ) / dreamland->getPulsePerSecond( ) );

    for (Character *rch = vch->in_room->people; rch; rch = rch->next_in_room) {
        if (rch == caster || !rage_divine( rch ) || rch->mana >= rch->max_mana)
            continue;
        // A priest fighting on the caster's side gets nothing from his ally's spell.
        if (is_same_group( caster, rch ))
            continue;

        auto last = lastFeed.find( rch->getID( ) );
        if (last != lastFeed.end( ) && now - last->second < round)
            continue;

        lastFeed[rch->getID( )] = now;
        rch->mana = std::min( rch->mana + gain, (int)rch->max_mana );

        if (rch == vch)
            rch->pecho( _("Отведенное тобой колдовство вливается в тебя силой богов Ярости.") );
        else
            rch->pecho( _("Аура ярости %1$C2 отводит колдовство, и его сила вливается в тебя."), vch );
    }
}

bool rage_area_bane( Character *caster, Character *vch, bool prayer, bool retaliate, bool quiet, int mana )
{
    if (!vch->isAffected( gsn_spellbane ))
        return false;

    int chance = (prayer ? rage_prayer_deflect( vch ) : rage_deflect( vch )) / 2;
    if (chance <= 0 || number_percent( ) > chance)
        return false;

    if (!quiet) {
        oldact( _("Твоя аура ярости отводит от тебя это колдовство."), vch, 0, 0, TO_CHAR );
        oldact( _("Аура ярости $c2 отводит колдовство в сторону."), vch, 0, 0, TO_ROOM );
    }

    rage_feed_priests( caster, vch, mana );

    if (retaliate && !prayer && caster && caster != vch
        && !is_safe_nomessage( vch, caster ) && !is_safe_nomessage( caster, vch ))
    {
        gsn_spellbane->improve( vch, true, caster );
        SkillDamage( vch, caster, gsn_spellbane, DAM_NEGATIVE, vch->getModifyLevel( ), DAMF_MAGIC ).hit( true );
    }

    return true;
}
