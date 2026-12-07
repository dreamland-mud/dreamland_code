/* $Id$
 *
 * ruffina, 2004
 */
#include <set>
#include <map>

#include "logstream.h"
#include "defaultwearlocation.h"
#include "wearloc_codes.h"
#include "player_utils.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "core/behavior/behavior_utils.h"
#include "skillreference.h"
#include "skillmanager.h"
#include "room.h"
#include "affect.h"
#include "character.h"
#include "pcharacter.h"
#include "affectflags.h"
#include "core/object.h"

#include "skill_utils.h"
#include "rageoath.h"
#include "../loadsave/behavior_utils.h"
#include "interp.h"
#include "save.h"
#include "loadsave.h"
#include "act.h"
#include "merc.h"
#include "def.h"
#include "material.h"
#include "l10n.h"
#include "fenia_utils.h"
#include "tohit.h"

WEARLOC(none);
GSN(spellbane);

/*-------------------------------------------------------------------
 * DefaultWearlocation
 *------------------------------------------------------------------*/
DefaultWearlocation::DefaultWearlocation( ) 
                      : itemType( 0, &item_table ),
                        itemWear( 0, &wear_flags ),
                        needRib( true )

{
}

const DLString & DefaultWearlocation::getName( ) const
{
    return Wearlocation::getName( );
}

bool DefaultWearlocation::isValid( ) const
{
    return true;
}

bool DefaultWearlocation::givesAffects() const
{
    return true;
}

void DefaultWearlocation::setName( const DLString &name )
{
    this->name = name;
}

void DefaultWearlocation::loaded( )
{
    wearlocationManager->registrate( Pointer( this ) );
}

void DefaultWearlocation::unloaded( )
{
    wearlocationManager->unregistrate( Pointer( this ) );
}

/*-------------------------------------------------------------------
 * misc. utils 
 *------------------------------------------------------------------*/
void DefaultWearlocation::saveDrops( Character *ch )
{
    if (ch->is_npc( )
            && !IS_CHARMED(ch)
            && ch->in_room != 0)
    {
        save_mobs( ch->in_room );
    }
}

/*-------------------------------------------------------------------
 * matches 
 *------------------------------------------------------------------*/
bool DefaultWearlocation::matches( Character *ch )
{
    return needRib && ch->getWearloc( ).isSet( this );
}

bool DefaultWearlocation::matches( Object *obj )
{
    if (obj->item_type == itemType.getValue( ))
        return true;
        
    if (obj->can_wear( itemWear.getValue( ) ))
        return true;

    return false;
}

/*-------------------------------------------------------------------
 * reset 
 *------------------------------------------------------------------*/
void DefaultWearlocation::reset( Object *obj )
{
    Character *ch = obj->carried_by;

    triggersOnEquip( ch, obj );

    affectsOnEquip( ch, obj );
}

/*-------------------------------------------------------------------
 * find 
 *------------------------------------------------------------------*/
Object * DefaultWearlocation::find( Character *ch )
{
    Object *obj;

    for (obj = ch->carrying; obj != 0; obj = obj->next_content)
        if (obj->wear_loc == this)
            return obj;

    return 0;
}

/*-------------------------------------------------------------------
 * equip 
 *------------------------------------------------------------------*/
bool DefaultWearlocation::equip( Object *obj )
{
    Character *ch = obj->carried_by;

    if (!canEquip( ch, obj ))
        return false;
    
    if (find( ch ))
        LogStream::sendError( ) << "Equip_char: " << ch->getNameC() << " already equipped (" << getName( ) << ")." << endl;
    
    obj->wear_loc.assign( this );
    
    // The item's affects are not on the wearer yet, and the wear_loc above already
    // says they are: an equip trigger must not move stats through the character.
    // Behaviors hang new affects with affect_to_obj_unapplied.
    triggersOnEquip( ch, obj );

    affectsOnEquip( ch, obj );

    // Cold iron burns a faery (and pins its blink, see material_cold_iron_pins).
    // Checked after the item's own affects, so an item granting iron res spares the wearer.
    // Only on a real equip: reset() at login re-equips silently.
    if (material_cold_iron_pins( ch, obj->getMaterial( ).c_str( ), ch->imm_flags, ch->res_flags )) {
        ch->pecho( _("{1{CХолодное железо обжигает тебе кожу!{2") );
        ch->recho( _("%1$^C1 вздрагивает от прикосновения холодного железа."), ch );
    }
    
    saveDrops( ch );

    return true;
}

// Rebuild the wearer's eqAffects cache from scratch: the union of grant-typed
// affects (a real skill type, index > 0) on every worn item's PROTOTYPE affect
// list. Cheap -- worn items x their few affects -- and always correct, so it runs
// after any equip or unequip (the only events that change the worn set).
// Perma-affects derived model, #2758 phase 2.
//
// Two deliberate restrictions, both correctness-critical (fable review
// 2026-08-29):
//  * givesAffects() only -- skips wear_none and the flavor slots (hair/personal/
//    tail), whose items apply nothing; scanning them would let a grant item parked
//    in the purchasable personal slot confer its grant for free.
//  * pIndexData->affected only -- BOTH grant channels (<grant> in area XML and
//    oedit addgrant) write PROTOTYPE affects. Instance affects legitimately carry
//    a real skill type as long-standing bookkeeping (WeaponGenerator types every
//    generated weapon's affects with its weapon-class skill; ruler items; ~17
//    runObj spell affects). Those are NOT grants; unioning them would make wearers
//    isAffected(katana/bless/curse/...) and break real gates (katana craft
//    cooldown, "already blessed", etc.). So the instance list is never scanned
//    for grants -- only for bare stealth bits, below.
//
// A stealth trait carried on an item as a bare affect_flags bit with no skill type
// is invisible to the loop above, so it would neither show in the gear-affect panel
// (#1103 enumerates eqAffects) nor, for the combat-stripped traits, be re-armable.
// Map the bit to its skill so a bare-bit stealth item joins eqAffects the same as a
// <grant>. Skill names match the affect handlers.
//
// sneak/hide/fade/invis ALSO appear in creation.cpp's item_stealth_skills: item_stealth_refresh
// keeps a real re-armed affect installed on the wearer, so isAffected() stays truthful.
//
// Camouflage is harvested here for DISPLAY ONLY and is deliberately NOT in item_stealth_skills:
// its AffectHandler has no onRefresh (only onEntryChar), so a re-arm entry would install nothing;
// and camo is stripped by BOTH combat (do_visible) and movement (check_camouflage / Walkment), so
// a re-arm would ping-pong wearoff messages on movement for a wearer without camouflage-move. The
// command form is already a real affect (Fenia skillcommand/camouflage); the poncho keeps its bare
// bit and only gains a permanent gear-affect line. Consequence: with no real affect ever installed,
// this eqAffects entry makes isAffected(camouflage) fold true for the whole time the poncho is worn
// even after the raw bit is stripped -- so the camouflage command and ambush must gate on the raw
// affected_by bit, not isAffected (they do).
static const struct { int bit; const char *skill; } item_stealth_bit_skills[] = {
    { AFF_SNEAK,      "sneak" },
    { AFF_HIDE,       "hide" },
    { AFF_FADE,       "fade" },
    { AFF_INVISIBLE,  "invisibility" },
    { AFF_IMP_INVIS,  "improved invis" },
    { AFF_CAMOUFLAGE, "camouflage" },   // display-only; NOT re-armed, see note above
    { 0, 0 }
};

static void eq_stealth_bits( Character *ch, Affect *paf )
{
    if (paf->bitvector.getTable( ) != &affect_flags)
        return;

    bitstring_t b = paf->bitvector;
    for (int i = 0; item_stealth_bit_skills[i].skill != 0; i++)
        if (IS_SET( b, item_stealth_bit_skills[i].bit )) {
            Skill *s = skillManager->findExisting( item_stealth_bit_skills[i].skill );
            if (s != 0)
                ch->eqAffects.set( s->getIndex( ) );
        }
}

static void rebuild_eq_affects( Character *ch )
{
    // setRegistry clears the bits (like clear() did) AND installs the skill
    // registry -- without it toArray()/toSet()/toString() early-out to empty on a
    // null registry, so any code that ENUMERATES the cache (the affects command and
    // web panel gear-affect lines) would silently see nothing. isSet()/set() work
    // regardless, which is why the perma-affects gate never needed the registry.
    ch->eqAffects.setRegistry( skillManager );

    // Spellbane refuses magic items in canEquip, but the login reset() path
    // re-applies worn gear without going through canEquip. Read it after the
    // clear above, so only a real spellbane affect counts, not a gear grant.
    bool antiMagic = ch->isAffected( gsn_spellbane );

    for (Object *obj = ch->carrying; obj != 0; obj = obj->next_content) {
        if (!obj->wear_loc->givesAffects( ))
            continue;

        if (antiMagic && IS_SET( obj->extra_flags, ITEM_MAGIC ))
            continue;

        for (auto &paf: obj->pIndexData->affected) {
            Skill *g = paf->type.getElement( );
            if (g != 0 && g->getIndex( ) > 0) {
                ch->eqAffects.set( g->getIndex( ) );
                continue;
            }

            // Bare affect_flags stealth bit, no skill type: map it to its skill so
            // item_stealth_refresh can own it (see item_stealth_bit_skills above).
            eq_stealth_bits( ch, paf );
        }

        // Stealth bits on the INSTANCE too: any instance source puts them
        // there -- tattoos (all obj 77, design affects added per instance),
        // generated sneak/hide affixes, jeweler constellations. Bits only,
        // never the skill type, for the reason given above. affect_remove_obj
        // refreshes this cache when such an affect leaves a worn item.
        for (auto &paf: obj->affected)
            eq_stealth_bits( ch, paf );
    }
}

void DefaultWearlocation::affectsOnEquip( Character *ch, Object *obj )
{
    for (auto &paf: obj->pIndexData->affected)
        affect_modify( ch, paf, true );

    for (auto &paf: obj->affected)
        affect_modify( ch, paf, true );

    rebuild_eq_affects( ch );
}

static bool oprog_cant_equip( Object *obj, Character *ch )
{
    FENIA_CALL( obj, "CantEquip", "C", ch )
    FENIA_NDX_CALL( obj, "CantEquip", "OC", obj, ch )
    return false;
}

static bool oprog_equip( Object *obj, Character *ch )
{
    if (behavior_trigger(obj, "Equip", "OC", obj, ch))
        return true;

    FENIA_CALL( obj, "Equip", "C", ch )
    FENIA_NDX_CALL( obj, "Equip", "OC", obj, ch )
    BEHAVIOR_VOID_CALL( obj, equip, ch )
    return false;
}

static bool oprog_wear( Object *obj, Character *ch )
{
    if (behavior_trigger(obj, "Wear", "OC", obj, ch))
        return true;

    FENIA_CALL( obj, "Wear", "C", ch )
    FENIA_NDX_CALL( obj, "Wear", "OC", obj, ch )
    BEHAVIOR_VOID_CALL( obj, wear, ch )
    return false;
}

static bool oprog_remove( Object *obj, Character *ch )
{
    if (behavior_trigger(obj, "Remove", "OC", obj, ch))
        return true;

    FENIA_CALL( obj, "Remove", "C", ch )
    FENIA_NDX_CALL( obj, "Remove", "OC", obj, ch )
    BEHAVIOR_VOID_CALL( obj, remove, ch )
    return false;
}

bool DefaultWearlocation::canEquip( Character *ch, Object *obj )
{
    // Backstop for the paths that skip canWear (Fenia obj.equip, equip_char,
    // corpse re-equip). Arrows still stick in a pet. A pet wears a collar on
    // neck_1 and nothing else, and a collar goes on nothing but a pet.
    if (wear_is_owned_pet( ch ) && getName( ) != "stuck_in" && !wear_pet_allows( ch, obj, this ))
        return false;

    if (wear_is_pet_collar( obj ) && !wear_pet_allows( ch, obj, this ))
        return false;

    if (obj->isAntiAligned( ch )) {
        echo_master(ch, _("Твоя натура не позволяет тебе носить %O4."), obj);
        ch->recho(_("%1$^C1 безуспешно пытается надеть %2$O4."), ch, obj);
        return false;
    }
    
    if (obj->getRealShortDescr( ).empty() && obj->wasAntiAligned( ch )) {
        echo_master(ch, _("Твоя натура все еще не позволяет тебе носить %O4, сперва нужно изменить внешний вид этой вещи."), obj);
        ch->recho(_("%1$^C1 безуспешно пытается надеть %2$O4."), ch, obj);
        return false;
    }

    if (IS_SET( obj->extra_flags, ITEM_MAGIC ) && ch->isAffected( gsn_spellbane )) {
        // Never lethal (rage_burn), not through the damage pipeline: its
        // vulnerability bonus would push a capped hit past the last point.
        oldact(_("Магия $o2 аннигилирует с твоим спеллбаном!"), ch, obj, 0, TO_CHAR);
        oldact(_("Магия $o2 аннигилирует со спеллбаном $c2!"), ch, obj, 0, TO_ROOM);
        rage_burn( ch, ch->max_hit / 5 );
        interpret_raw( ch, "cb", "Меня ударило магической вещью!" );
        return false;
    }

    int badMaterials = material_types_forbidden( ch );
    if (badMaterials != 0 && material_is_typed( obj, badMaterials )) {
        echo_master(ch, _("Ты не сможешь надеть %O4: друиды не носят ничего металлического."), obj);
        ch->recho(_("%1$^C1 безуспешно пытается надеть %2$O4."), ch, obj);
        return false;    
    }

    if (material_silver_forbidden( ch, obj )) {
        echo_master(ch, _("Ты не сможешь надеть %O4: серебро жжет кожу вампира."), obj);
        ch->recho(_("%1$^C1 отдергивает руки от %2$O2, будто от раскаленного железа."), ch, obj);
        return false;
    }
  
    if (!obj_owner_enforce( obj, ch ))
        return false;

    if (obj->behavior && !obj->behavior->canEquip( ch ))
        return false;
    
    if (oprog_cant_equip( obj, ch ))
        return false;

    return true;
}

void DefaultWearlocation::triggersOnEquip( Character *ch, Object *obj )
{
    oprog_equip( obj, ch );

    // A generated or crafted piece's worn buff (property "wornbuff"), whatever its vnum.
    if (!obj->getProperty( "wornbuff" ).empty( ))
        gprog( "onEquipWornBuff", "OC", obj, ch );

    switch (obj->item_type) {
    case ITEM_LIGHT:
        if (ch->in_room != 0)
            ch->in_room->updateLight();
        break;

    case ITEM_ARMOR:
        for (int i = 0; i < 4; i++)
            ch->armor[i] -= armorCoef * armor_worn_value(obj, i);
        break;
    }
}

// Backstop: take back every affect this object put on the wearer, the moment the
// object leaves the equipment slot by ANY path -- the remove command, decay,
// purge, destruction in combat -- because all of them funnel through unequip().
// An item-cast skill/spell affect declares its origin with af.source = obj (Fenia)
// or affectPermanent(name, obj), and is installed permanent-while-worn; this is
// what strips it again, so no per-item onRemove is needed and the buff can never
// linger after the item is gone. The affect's item source is persisted by prototype
// vnum (fwrite_affect writes the "Aff2" variant), and the match is by vnum, so it
// survives relog/reboot and treats item stacks and re-acquired copies correctly.
//
// Deliberately NOT folded into affectsOnUnequip(): that also runs on the enchant
// reverse-then-reapply dance (affect_to_obj / affect_enhance), where the wearer's
// affects must survive untouched.
// Is the character currently WEARING (not merely carrying) an object of this
// prototype vnum? Used to keep a shared worn-affect alive while any granting
// item is still on.
//
// A worn buff (property "wornbuff") rides generic generator vnums shared by many
// different items, so the vnum alone proves nothing: when wornBuff is given, a
// generated or crafted piece (measure_m) counts only if it casts that same buff.
static bool wearing_object_vnum( Character *ch, int vnum, const DLString &wornBuff )
{
    for (Object *o = ch->carrying; o != 0; o = o->next_content) {
        if (o->wear_loc == wear_none || !o->pIndexData || o->pIndexData->vnum != vnum)
            continue;

        if (!wornBuff.empty( )) {
            DLString hers = o->getProperty( "wornbuff" );

            if (hers != wornBuff && (!hers.empty( ) || !o->getProperty( "measure_m" ).empty( )))
                continue;
        }

        return true;
    }
    return false;
}

static void strip_object_sourced_affects( Character *ch, Object *obj )
{
    if (ch == 0 || obj->pIndexData == 0)
        return;

    int vnum = obj->pIndexData->vnum;
    list<Affect *> doomed;

    // unequip() has already set obj->wear_loc = wear_none above, so obj never
    // counts as a still-worn source below. An affect this item sourced is kept
    // while ANOTHER still-worn item also sources it: a matched set (two items
    // granting the same non-stacking affect, e.g. giant strength on both the
    // gauntlets and the armbands) holds the buff until the last piece comes off.
    // Two identical worn copies (same vnum) are handled too -- wearing_object_vnum
    // finds the other copy.
    for (auto &paf: ch->affected) {
        if (!paf->sources.hasObject( vnum ))
            continue;

        DLString skillName = paf->type->getName( );
        DLString wornBuff = obj->getProperty( "wornbuff" ) == skillName ? skillName : DLString::emptyString;

        bool keptByAnother = false;
        for (int srcVnum: paf->sources.objectVnums())
            if (wearing_object_vnum( ch, srcVnum, wornBuff )) {
                keptByAnother = true;
                break;
            }

        if (!keptByAnother)
            doomed.push_back( paf );
    }

    // Show each affect type's wear-off once (one item spell may add several affects
    // of a single type -- inspire = hitroll + saves), then remove every match.
    set<int> announced;
    for (auto &paf: doomed) {
        bool verbose = announced.insert( (int)paf->type ).second;
        affect_remove( ch, paf, verbose );
    }
}

/*-------------------------------------------------------------------
 * unequip
 *------------------------------------------------------------------*/
void DefaultWearlocation::unequip( Object *obj )
{
    Character *ch = obj->carried_by;

    obj->wear_loc.assign( wear_none );

    affectsOnUnequip( ch, obj );

    triggersOnUnequip( ch, obj );

    strip_object_sourced_affects( ch, obj );

    saveDrops( ch );
}

void DefaultWearlocation::affectsOnUnequip( Character *ch, Object *obj )
{
    for (auto &paf: obj->pIndexData->affected) {
        affect_modify( ch, paf, false );
        affect_check(ch, paf);
    }

    for (auto &paf: obj->affected) {
        affect_modify( ch, paf, false );
        affect_check(ch, paf);
    }

    rebuild_eq_affects( ch );
}

void DefaultWearlocation::triggersOnUnequip( Character *ch, Object *obj )
{
    // On extraction (quit) skip the object's Remove trigger. extract_char runs
    // after quit.cpp has already saved the character, so nothing a Remove hook does
    // here is persisted; firing them only spams the leaving player and the room with
    // fade lines from the bespoke onRemove handlers on grant/clan/set items (trello
    // Xcs5Tfvv). Affect strips are already silenced at the AffectHandler::onRemove
    // choke point; this covers the Fenia/behavior Remove triggers that never reach it.
    if (ch == 0 || !ch->extracted)
        oprog_remove( obj, ch );

    switch (obj->item_type) {
    case ITEM_LIGHT:
        if (ch->in_room != 0)
            ch->in_room->updateLight();
        break;

    case ITEM_ARMOR:
        for (int i = 0; i < 4; i++)
            ch->armor[i] += armorCoef * armor_worn_value(obj, i);
        break;
    }
}

/*-------------------------------------------------------------------
 * remove 
 *------------------------------------------------------------------*/
const DLString MSG_SELF = "Ты снимаешь %2$O4.";

const DLString &DefaultWearlocation::getMsgSelfRemove(Object *obj) const
{
    if (!msgSelfRemove.empty())
        return msgSelfRemove;

    return MSG_SELF;
}

const DLString MSG_ROOM = "%1$^C1 снимает %2$O4.";

const DLString &DefaultWearlocation::getMsgRoomRemove(Object *obj) const
{
    if (!msgRoomRemove.empty())
        return msgRoomRemove;

    return MSG_ROOM;
}

void DefaultWearlocation::echoRemoveMessages( Character *ch, Object *obj ) const
{
    ch->recho( _(getMsgRoomRemove(obj)), ch, obj );
    ch->pecho( _(getMsgSelfRemove(obj)), ch, obj );
}

bool DefaultWearlocation::remove( Object *obj, int flags )
{
    Character *ch = obj->carried_by;

    if (!canRemove( ch, obj, flags ))
        return false;

    if (IS_SET(flags, F_WEAR_VERBOSE))
        echoRemoveMessages( ch, obj );
    
    unequip( obj );

    if (waitstateRemove > 0)
        ch->setWait( waitstateRemove );

    return true;
}

bool DefaultWearlocation::remove( Character *ch, int flags )
{
    Object *obj;
    
    if (IS_SET(flags, F_WEAR_REPLACE))
        if (pair->canWear( ch, flags ))
            return true;
    
    if (!matches( ch ))
        return false;

    if (!( obj = find( ch ) ))
        return true;
    
    return remove( obj, flags );
}

bool DefaultWearlocation::canRemove( Character *ch, Object *obj, int flags )
{
    if (IS_SET(obj->extra_flags, ITEM_NOREMOVE)) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            echo_master(ch, _("Ты не можешь снять %O4, на этой вещи проклятие."), obj);
        }
        return false;
    }
    
    return true;
}

bool DefaultWearlocation::canRemove( Character *ch, int flags )
{
    Object *obj;

    if (!matches( ch ))
        return false;

    if (!( obj = find( ch ) ))
        return true;

    return canRemove( ch, obj, flags );
}

/*-------------------------------------------------------------------
 * wear 
 *------------------------------------------------------------------*/
int DefaultWearlocation::wear( Object *obj, int flags )
{
    int rc;
    Character *ch = obj->carried_by;
    
    if (( rc = canWear( ch, obj, flags ) ) != RC_WEAR_OK)
        return rc;
    
    if (IS_SET(flags, F_WEAR_REPLACE)
        && !remove( ch, flags )
        && !pair->remove( ch, flags & ~F_WEAR_REPLACE ))
        return RC_WEAR_NOREPLACE;

    if (wearAtomic( ch, obj, flags ) || pair->wearAtomic( ch, obj, flags ))
        return RC_WEAR_OK;

    return RC_WEAR_NOREPLACE;
}

void DefaultWearlocation::triggersOnWear( Character *ch, Object *obj )
{
    oprog_wear( obj, ch );
}

const DLString &DefaultWearlocation::getMsgSelfWear(Character *ch, Object *obj) const
{
    return msgSelfWear.getForLang( Player::lang( ch ) );
}

const DLString &DefaultWearlocation::getMsgRoomWear(Object *obj) const
{
    return msgRoomWear;
}

// A newbie is told what the piece just gave them, one line per plain stat
// bonus, so the numbers on the score sheet have a visible cause. Only the wear
// command path (F_WEAR_VERBOSE): login, reset and Fenia equip stay silent.
// Same affect lists affectsOnEquip applies: prototype plus instance.
static void newbie_wear_bonuses( Character *ch, Object *obj )
{
    if (ch->is_npc( ) || !obj->wear_loc->givesAffects( ) || !Player::isNewbie( ch->getPC( ) ))
        return;

    // Summed per location, in the order the item lists them. Every save apply
    // feeds the same stat, so they print as one "saves" line.
    std::vector<int> order;
    std::map<int, int> sums;
    auto collect = [&]( Affect *paf ) {
        int loc = paf->location;
        switch (loc) {
        case APPLY_STR: case APPLY_DEX: case APPLY_INT: case APPLY_WIS:
        case APPLY_CON: case APPLY_CHA:
        case APPLY_HIT: case APPLY_MANA: case APPLY_MOVE:
        case APPLY_HITROLL: case APPLY_DAMROLL: case APPLY_AC:
            break;
        case APPLY_SAVES: case APPLY_SAVING_ROD: case APPLY_SAVING_PETRI:
        case APPLY_SAVING_BREATH: case APPLY_SAVING_SPELL:
            loc = APPLY_SAVES;
            break;
        default:
            return;
        }
        if (paf->modifier == 0)
            return;
        if (sums.find( loc ) == sums.end( ))
            order.push_back( loc );
        sums[loc] += paf->modifier;
    };

    for (auto &paf: obj->pIndexData->affected)
        collect( paf );
    for (auto &paf: obj->affected)
        collect( paf );

    lang_t lang = viewerLang( ch );

    for (int loc: order) {
        int mod = sums[loc];
        if (mod == 0)
            continue;

        // Lower is better for armor class and saves, players only see the good-is-up scale.
        if (loc == APPLY_AC) {
            if (mod < 0)
                ch->pecho( _("Это улучшает тебе броню на %1$d."), -mod );
            else
                ch->pecho( _("Это ухудшает тебе броню на %1$d."), mod );
            continue;
        }

        DLString name = apply_flags.message( loc, '1', lang );

        // A save modifier is not a number a player can read on its own; the
        // identify card turns it into a percent. Here only the direction.
        if (loc == APPLY_SAVES) {
            if (mod < 0)
                ch->pecho( _("Это улучшает тебе %1$s."), name.c_str( ) );
            else
                ch->pecho( _("Это ухудшает тебе %1$s."), name.c_str( ) );
            continue;
        }

        if (mod > 0)
            ch->pecho( _("Это улучшает тебе %1$s на %2$d."), name.c_str( ), mod );
        else
            ch->pecho( _("Это ухудшает тебе %1$s на %2$d."), name.c_str( ), -mod );
    }
}

bool DefaultWearlocation::wearAtomic( Character *ch, Object *obj, int flags )
{
    if (canWear( ch, flags )) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            ch->pecho( getMsgSelfWear(ch, obj).c_str(), ch, obj );
            // The room line goes to every onlooker at once, so it has to resolve
            // per recipient rather than in the wearer's language -- same treatment
            // the remove path already gets. msgSelfWear above is a different case:
            // it reaches one reader, so the XMLMultiString lookup is enough.
            ch->recho( _(getMsgRoomWear(obj)), ch, obj );
        }

        triggersOnWear(ch, obj);
        if (equip( obj ) && IS_SET(flags, F_WEAR_VERBOSE))
            newbie_wear_bonuses( ch, obj );
        return true;
    }

    return false;
}

bool DefaultWearlocation::canWear( Character *ch, int flags )
{
    return matches( ch ) && !find( ch );
}

int DefaultWearlocation::canWear( Character *ch, Object *obj, int flags )
{
    if (wear_is_owned_pet( ch ) || wear_is_pet_collar( obj )) {
        if (!wear_pet_allows( ch, obj, this )) {
            if (IS_SET(flags, F_WEAR_VERBOSE)) {
                if (wear_is_owned_pet( ch ))
                    echo_master(ch, _("Питомцы не носят снаряжения, только ошейник."));
                else
                    echo_master(ch, _("%1$^O1 -- это ошейник, его носят только питомцы."), obj);
            }
            return RC_WEAR_PET;
        }

        // The collar goes on neck_1 itself, never on its pair: a body with
        // neck_2 only would pass the pair check below, and equip would then
        // refuse it in silence after wear reported success.
        if (!matches( ch )) {
            if (IS_SET(flags, F_WEAR_VERBOSE))
                echo_master(ch, _("%1$^C3 некуда надеть ошейник: у %1$Gнего|него|нее|них нет шеи."), ch);
            return RC_WEAR_NORIB;
        }

        // One collar: a second one must not slip onto the pair slot.
        if (find( ch ) && !IS_SET(flags, F_WEAR_REPLACE)) {
            if (IS_SET(flags, F_WEAR_VERBOSE))
                echo_master(ch, _("%1$^C1 уже нос%1$nит|ят ошейник."), ch);
            return RC_WEAR_CONFLICT;
        }
    }

    int wear_level = get_wear_level( ch, obj );

    if (wear_level > ch->getRealLevel( )) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            echo_master(ch, _("Тебе необходимо достичь %d уровня, чтобы использовать %O4."), wear_level, obj);
            ch->recho( _("%1$^C3 не хватает опыта, чтобы использовать %2$O4."), ch, obj );
            // A personal hero reward stranded above its owner's level (typically
            // after a remort) can be refit down at the quest-trader.
            if (obj->isPersonalQuestReward( ) && obj->hasOwner( ch ))
                ch->pecho( _("Это твоя геройская вещь -- перекуй ее под свой уровень у {hh125квестового торговца{x: {y{hcквест купить перековка{x.") );
        }
        return RC_WEAR_YOUNG;
    }

    if(obj->pIndexData->limit >= 0 && ch->getModifyLevel( ) > obj->level + 20){
         if (IS_SET(flags, F_WEAR_VERBOSE)) {
            echo_master(ch,_("Твой уровень слишком велик, чтобы использовать %1$O4."), obj );
            ch->recho( _("Уровень %1$^C2 слишком велик, чтобы использовать %2$O4."), ch, obj );
            achievement( ch, "overqualified" );
         }
        return RC_WEAR_YOUNG;
    }

    if (!matches( ch ) && !pair->matches( ch )) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            ch->pecho( msgSelfNoRib.getForLang( Player::lang( ch ) ).c_str( ), ch, obj );
            if (!msgRoomNoRib.empty())
                ch->recho( _(msgRoomNoRib), ch, obj );
            else
                ch->recho(_("%^C1 пытается надеть %O4 на несуществующую часть тела."), ch, obj);
        }
        return RC_WEAR_NORIB;
    }

    if (conflict->find( ch )) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) 
            echo_master(ch, _(msgSelfConflict), ch, obj);
        return RC_WEAR_CONFLICT;
    }
    
    if (IS_SET(flags, F_WEAR_REPLACE) 
        && !canRemove( ch, flags )
        && !pair->canRemove( ch, flags ))
        return RC_WEAR_NOREPLACE;

    return RC_WEAR_OK;
}

/*-------------------------------------------------------------------
 * display 
 *------------------------------------------------------------------*/
void DefaultWearlocation::display( Character *ch, Wearlocation::DisplayList &eq, lang_t lang )
{
    bool found = false;

    for (Object *obj = ch->carrying; obj != 0; obj = obj->next_content)
        if (obj->wear_loc == this) {
            eq.push_back( make_pair( displayLocation(ch, obj, lang), obj ) );
            found = true;
        }

    // An empty slot blocked by whatever occupies its conflict slot (shield or
    // hold under a second weapon) can't take anything, so don't list it as free.
    if (!found && displayAlways && matches( ch ) && !conflict->find( ch ))
        eq.push_back( make_pair( displayLocation(ch, NULL, lang), (Object *)NULL ) );
}

DLString DefaultWearlocation::displayLocation(Character *ch, Object *obj, lang_t lang)
{
    // 'lang' is the viewer's language; the slot label must NOT depend on the
    // equipment owner's own config (ch here is that owner).
    return msgDisplay.getForLang( lang );
}
