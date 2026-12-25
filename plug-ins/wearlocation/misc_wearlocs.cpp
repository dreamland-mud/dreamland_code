/* $Id$
 *
 * ruffina, 2004
 */
#include "misc_wearlocs.h"
#include "behavior.h"
#include "wearloc_utils.h"

#include "skillreference.h"
#include "room.h"
#include "affect.h"
#include "character.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "player_utils.h"
#include "object.h"

#include "stats_apply.h"
#include "weapons.h"
#include "save.h"
#include "loadsave.h"
#include "act.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"

GSN(second_weapon);
GSN(hand_to_hand);
GSN(exotic);

WEARLOC(tail);
WEARLOC(hair);


/*
 * stuck-in
 */
void StuckInWearloc::affectsOnEquip( Character *ch, Object *obj )
{
}

void StuckInWearloc::affectsOnUnequip( Character *ch, Object *obj )
{
}

/*
 * Pulling a lodged missile (arrow, caltrap shard...) back out of the wound
 * hurts -- and a blinded character can't reliably find the shaft to grab it.
 */
static const DLString STUCK_MSG_SELF = "{RТы со стоном выдергиваешь %2$O4 из раны.{x";
static const DLString STUCK_MSG_ROOM = "%1$^C1 со стоном выдергивает %2$O4 из раны.";

const DLString &StuckInWearloc::getMsgSelfRemove( Object * ) const
{
    return STUCK_MSG_SELF;
}

const DLString &StuckInWearloc::getMsgRoomRemove( Object * ) const
{
    return STUCK_MSG_ROOM;
}

bool StuckInWearloc::canRemove( Character *ch, Object *obj, int flags )
{
    if (!DefaultWearlocation::canRemove( ch, obj, flags ))
        return false;

    // Blinded, you fumble for the shaft and rarely grab it on the first try.
    if (!ch->is_immortal( ) && IS_AFFECTED(ch, AFF_BLIND) && number_percent( ) < 50) {
        if (IS_SET(flags, F_WEAR_VERBOSE))
            ch->pecho(_("Ничего не видя, ты никак не можешь нащупать и выдернуть %1$O4."), obj);
        return false;
    }

    return true;
}

bool StuckInWearloc::remove( Object *obj, int flags )
{
    Character *ch = obj->carried_by;

    // Base remove dispatches canRemove (the blind check above) and prints the
    // wound-flavoured messages on success.
    if (!DefaultWearlocation::remove( obj, flags ))
        return false;

    // The wound bites back: lose a chunk of hp, capped at hit-1 so it can never
    // kill on the spot. Gods don't bleed for testing.
    if (ch != 0 && !ch->is_immortal( )) {
        int dam = URANGE( 0, ch->hit - 1, ch->max_hit / 20 + obj->level / 4 );
        ch->hit -= dam;
    }

    return true;
}

/*
 * horse part of centaurs
 */

int HorseWearloc::canWear( Character *ch, Object *obj, int flags )
{
    int rc = DefaultWearlocation::canWear( ch, obj, flags );
    
    if (rc != RC_WEAR_OK)
        return rc;

    if (RIDDEN(ch)) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            echo_master(ch, _("Ты не цирков%1$Gой|ой|ая %1$Gконь|конь|лошадь! Попроси всадника спешиться."), ch);
        }
        return RC_WEAR_CONFLICT;
    }

    return RC_WEAR_OK;
}

bool HorseWearloc::canRemove( Character *ch, Object *obj, int flags )
{
    int rc = DefaultWearlocation::canRemove( ch, obj, flags );
    if (!rc)
        return rc;

    if (RIDDEN(ch)) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            echo_master(ch, _("Ты не цирков%1$Gой|ой|ая %1$Gконь|конь|лошадь! Попроси всадника спешиться."), ch);
        }
        return false;
    }

    return true;
}

/*
 * hair 
 */
bool HairWearloc::matches( Character *ch )
{
    return true;
}

void HairWearloc::affectsOnEquip( Character *ch, Object *obj ) { 
}

void HairWearloc::affectsOnUnequip( Character *ch, Object *obj ) { }
int HairWearloc::canWear( Character *ch, Object *obj, int flags ) {
    if (find( ch ) != NULL) {
        if (IS_SET(flags, F_WEAR_VERBOSE))
            echo_master(ch, _("В твоих волосах уже запуталось что-то другое."));
        return RC_WEAR_CONFLICT;
    }
    return DefaultWearlocation::canWear( ch, obj, flags );
}

/*
 * personal flavor slot
 */
const DLString XMLAttributeWearslot::ATTR_NAME = "wearslot";

const DLString & XMLAttributeWearslot::getLabel( ) const
{
    return label;
}

void XMLAttributeWearslot::setLabel( const DLString &l )
{
    label = l;
}

int PersonalWearloc::canWear( Character *ch, Object *obj, int flags )
{
    if (find( ch ) != NULL) {
        if (IS_SET(flags, F_WEAR_VERBOSE))
            echo_master(ch, _("В твоем личном слоте уже что-то есть."));
        return RC_WEAR_CONFLICT;
    }
    return DefaultWearlocation::canWear( ch, obj, flags );
}

/* Pure flavor: item stats never apply, in either direction. */
void PersonalWearloc::affectsOnEquip( Character *ch, Object *obj )
{
}

void PersonalWearloc::affectsOnUnequip( Character *ch, Object *obj )
{
}

/*
 * The slot label is whatever the owner named it ("на руке", "в зубах", ...),
 * shown verbatim to every viewer regardless of language: it is player content,
 * not a catalog string. Falls back to the trilingual msgDisplay default until
 * the owner sets one. ch here is the equipment OWNER (see Wearlocation::display),
 * which is exactly whose label we want.
 */
DLString PersonalWearloc::displayLocation(Character *ch, Object *obj, lang_t lang)
{
    if (ch != 0 && !ch->is_npc( )) {
        XMLAttributeWearslot::Pointer attr =
            ch->getPC( )->getAttributes( ).findAttr<XMLAttributeWearslot>( XMLAttributeWearslot::ATTR_NAME );

        if (attr && !attr->getLabel( ).empty( ))
            return attr->getLabel( );
    }

    return DefaultWearlocation::displayLocation( ch, obj, lang );
}

/*
 * shield
 */
int ShieldWearloc::canWear( Character *ch, Object *obj, int flags )
{
    Object *weapon;
    int rc;
    
    if (( rc = DefaultWearlocation::canWear( ch, obj, flags ) ) != RC_WEAR_OK)
        return rc;

    weapon = wear_wield->find( ch );
    
    // Race size, not the current one: a +size item or spell would let both on,
    // and nothing takes either off when it wears out.
    if (weapon 
        && ch->getRace( )->getSize( ) < SIZE_LARGE 
        && !ch->is_npc()
        && IS_WEAPON_STAT(weapon, WEAPON_TWO_HANDS))
    {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            echo_master(ch, _("Твои руки заняты оружием!"));
            ch->recho(_("%^C1 крутит в руках %O4, но одновременно с оружием это надеть никак не выходит."), ch, obj);
        }
        return RC_WEAR_CONFLICT;
    }

    return RC_WEAR_OK;
}

/*
 * sheath (random weapons wearloc)
 */

bool SheathWearloc::matches( Character *ch )
{
    return true;
}

bool SheathWearloc::displayFlags(Character *ch, Object *obj)
{
    return false;
}

/** 
 * Sheath wearloc shows shortened item name for auto-generated weapons, stored during
 * generation as eqName property. Prefixes and suffixes are hidden.
 */
DLString SheathWearloc::displayName(Character *ch, Object *obj, lang_t lang)
{
    // Per-language short forms are stored next to the Russian one by the generator.
    // A viewer whose language has no stored form gets the full default name rather
    // than the Russian noun.
    DLString eqName;
    if (lang == LANG_RU)
        eqName = obj->getProperty("eqName");
    else if (lang == LANG_EN)
        eqName = obj->getProperty("eqName_en");
    else if (lang == LANG_UA)
        eqName = obj->getProperty("eqName_ua");

    if (!eqName.empty())
        return eqName.ruscase('1');

    return DefaultWearlocation::displayName(ch, obj, lang);
}

/**
 * Sheath wearloc looks different depending on item type or item proto properties.
 */
DLString SheathWearloc::displayLocation(Character *ch, Object *obj, lang_t lang)
{
    return getConfig(obj).msgDisplay.getForLang(lang);
}

void SheathWearloc::onFight(Character *ch, Object *obj)
{
    // Unequip odd weapons first.
    Object *wield = wear_wield->find(ch);
    if (wield && wield->reset_mob != ch->getID()) 
        wear_wield->unequip(wield);

    if (wear_wield->find(ch))
        return;
        
    // Change location from sheath to wield; no need to remove and reapply the affects.
    // Route through the base helper so the draw lines resolve per viewer from the
    // catalog (keyed under defaultwearlocation.cpp) instead of leaking RU.
    echoRemoveMessages(ch, obj);

    obj->wear_loc = wear_wield;
}

const DLString &SheathWearloc::getMsgSelfRemove(Object *obj) const
{
    return getConfig(obj).msgSelfRemove;
}

const DLString &SheathWearloc::getMsgRoomRemove(Object *obj) const
{
    return getConfig(obj).msgRoomRemove;
}

const DLString &SheathWearloc::getMsgSelfWear(Character *ch, Object *obj) const
{
    // Self-wear is pecho'd straight (no _() catalog wrap), so resolve the
    // wearer's own language here or EN/UA players get the collapsed value.
    return getConfig(obj).msgSelfWear.getForLang(Player::lang(ch));
}

const DLString &SheathWearloc::getMsgRoomWear(Object *obj) const
{
    return getConfig(obj).msgRoomWear;
}

/** Decide which group of messages to show for the item. */
const SheathConfig & SheathWearloc::getConfig(Object *obj) const
{
    DLString key;

    if (!obj)
        key = "back";
    else if (!obj->getProperty("eqKey").empty())
        key = obj->getProperty("eqKey");
    else if (IS_WEAPON_STAT(obj, WEAPON_TWO_HANDS))
        key = "back";
    else {
        switch (obj->value0()) {
            case WEAPON_SWORD:
            case WEAPON_DAGGER:
                key = "scabbard";
                break;
            case WEAPON_SPEAR:
            case WEAPON_POLEARM:
            case WEAPON_STAFF:
            case WEAPON_LANCE:   // retired class, a saved item may still carry it
            case WEAPON_BOW:
                key = "back";
                break;
            default:
                key = "belt";
                break;
        }
    }

    return config.find(key)->second;
}

/*
 * wield 
 */
bool WieldWearloc::remove( Object *obj, int flags )
{
    Object *dual;

    if (!DefaultWearlocation::remove( obj, flags ))
        return false;

    if (IS_SET(flags, F_WEAR_REPLACE))
        return true;

    if (( dual = wear_second_wield->find( obj->carried_by ) )) 
        dual->wear_loc.assign( this );
    
    return true;
}

int WieldWearloc::canWear( Character *ch, Object *obj, int flags )
{
    int rc;
    
    if (( rc = DefaultWearlocation::canWear( ch, obj, flags ) ) != RC_WEAR_OK)
        return rc;
        
    // No weight cap for the primary hand (weight-cost-sweep D9); the off hand
    // keeps str_app.wield2, see SecondWieldWearloc::canWear.

    // 'config twohands': take the shield off by itself to free the hand.
    Object *shield;
    if (IS_WEAPON_STAT(obj, WEAPON_TWO_HANDS)
        && IS_SET(flags, F_WEAR_VERBOSE)
        && !ch->is_npc( )
        && IS_SET(ch->getPC( )->config, CONFIG_TWOHANDS)
        && ch->getRace( )->getSize( ) < SIZE_LARGE
        && !(ch->getRace( )->getSize( ) < SIZE_HUGE && wear_second_wield->find( ch ))
        && ( shield = wear_shield->find( ch ) ))
    {
        wear_shield->remove( shield, F_WEAR_VERBOSE );
    }

    // Charmed mobs obey the player's rule: an ordered pet can't hold a
    // two-hander next to an off-hand weapon. Other mobs keep the reset leeway.
    if (IS_WEAPON_STAT(obj, WEAPON_TWO_HANDS)
        && (!ch->is_npc( ) || IS_CHARMED(ch))
        && ((ch->getRace( )->getSize( ) < SIZE_LARGE && wear_shield->find( ch ))
            || (ch->getRace( )->getSize( ) < SIZE_HUGE && wear_second_wield->find( ch ))))
    {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            echo_master(ch, _("Чтобы вооружиться этим, у тебя должны быть свободны обе руки."));
            ch->recho(_("%1$^C1 пытается вооружиться %2$O5, но %1$P3 не хватает обеих свободных рук."), ch, obj);
        }
        return RC_WEAR_LARGE;
    }

    return RC_WEAR_OK;
}

/*
 * A weapon held in both hands says so in 'equipment': the staff grip, or a
 * two-hander with the off hand free on a body below huge (huge bodies swing it
 * one-handed). Only the main hand: SecondWieldWearloc inherits this.
 */
DLString WieldWearloc::displayLocation(Character *ch, Object *obj, lang_t lang)
{
    if (ch && obj && wear_wield->find( ch ) == obj) {
        bool twoHander = IS_WEAPON_STAT( obj, WEAPON_TWO_HANDS )
                         && ch->getRace( )->getSize( ) < SIZE_HUGE
                         && !wear_shield->find( ch ) && !wear_hold->find( ch )
                         && !wear_second_wield->find( ch );

        if (twoHander || staff_in_grip( ch ))
            return lmsg( lang, "in both hands", "в обеих руках", "в обох руках" );
    }

    return DefaultWearlocation::displayLocation( ch, obj, lang );
}

int WieldWearloc::wear(  Object *obj, int flags )
{
    int rc;
    
    if (( rc = DefaultWearlocation::wear( obj, flags ) ) != RC_WEAR_OK)
        return rc;

    if (obj->wear_loc != this)
        return rc;
    
    if (IS_SET(flags, F_WEAR_VERBOSE))
        reportWeaponSkill( obj->carried_by, obj );

    return RC_WEAR_OK;
}

void WieldWearloc::reportWeaponSkill( Character *ch, Object *obj )
{
    int skill, sn;
    MultiMessage msg;

    sn = get_weapon_sn( obj, ch );

    if (sn == gsn_hand_to_hand)
        return;

    skill = ch->getSkill( sn );

    if (skill >= 100)
        msg = _("$o1 становится частью тебя!");
    else if (skill > 85)
        msg = _("Ты чувствуешь себя с $o5 абсолютно уверенно.");
    else if (skill > 70)
        msg = _("Ты хорошо владеешь $o5.");
    else if (skill > 50)
        msg = _("Ты довольно посредственно владеешь $o5.");
    else if (skill > 25) {
        if (sn != gsn_exotic)
            msg = _("Ты чувствуешь себя неуклюже, вооружившись $o5.{/Попрактикуйся еще в умении владеть этим типом оружия.");
        else
            msg = _("Ты все еще не готов{Sfа{Sx как следует владеть $o5.{/Владение экзотическим оружием зависит от твоего опыта и интеллекта.");
    } else {
        if (sn != gsn_exotic)
            msg = _("Ты понятия не имеешь, как орудовать $o5.{/Возможно, стоит попрактиковаться в умении владеть этим типом оружия.");
        else
            msg = _("Ты пока не готов{Sfа{Sx как следует владеть $o5.{/Владение экзотическим оружием зависит от твоего опыта и интеллекта.");
    }
    oldact( msg, ch, obj, 0, TO_CHAR );
}

/*
 * second wield
 */
bool SecondWieldWearloc::remove( Object *obj, int flags )
{
    return DefaultWearlocation::remove( obj, flags );
}

bool SecondWieldWearloc::matches( Character *ch )
{
    if (!DefaultWearlocation::matches( ch ))
        return false;

    if (!gsn_second_weapon->usable( ch )) 
        return false;

    return true;
}

int SecondWieldWearloc::canWear( Character *ch, Object *obj, int flags )
{
    int rc;
    Object *wield;
    
    if (( rc = DefaultWearlocation::canWear( ch, obj, flags ) ) != RC_WEAR_OK)
        return rc;
    
    if (wear_shield->find( ch )) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            ch->pecho(_("Твои руки уже заняты щитом."));
            ch->recho(_("%^C1 пытается ухватить %O4, но одновременно со щитом это надеть не получается."), ch, obj);
        }
        return RC_WEAR_CONFLICT;
    }

    if (wear_hold->find( ch )) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            ch->pecho(_("В твоей левой руке уже что-то зажато."));
            ch->recho(_("%1$^C1 пытается ухватить %2$O4, но в %1$P2 левой руке уже что-то зажато."), ch, obj);
        }
        return RC_WEAR_CONFLICT;
    }

    if (IS_WEAPON_STAT(obj, WEAPON_TWO_HANDS) && ch->getRace( )->getSize( ) < SIZE_HUGE) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            ch->pecho(_("Ты не можешь взять двуручное оружие в левую руку!"));
            ch->recho(_("%^C1 пытается взять %O4 в левую руку, но такое под силу только гигантам."), ch, obj);
        }
        return RC_WEAR_LARGE;
    }

    if (!( wield = wear_wield->find( ch ) )) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            ch->pecho(_("У тебя нет даже первичного оружия!"));
            ch->recho(_("%^C1 пытается взять %O4 в левую руку, но понимает, что сначала стоит взять что-то в правую."), ch, obj);
        }
        return RC_WEAR_CONFLICT;
    }

    if (IS_WEAPON_STAT(wield, WEAPON_TWO_HANDS) && ch->getRace( )->getSize( ) < SIZE_HUGE) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            ch->pecho(_("Обе руки заняты двуручным оружием!"));
            ch->recho(_("%1$^C1 пытается ухватить %2$O4, но %1$P2 руки уже заняты двуручным оружием."), ch, obj);
        }
        return RC_WEAR_LARGE;
    }

    if (too_heavy_to_wield( ch, obj, true )) {
        if (IS_SET(flags, F_WEAR_VERBOSE)) {
            ch->pecho(_("Это оружие слишком тяжело для тебя, чтобы использовать его как вторичное."));
            ch->recho(_("%^C1 пытается взять %O4 в левую руку, но сил явно не хватает."), ch, obj);
        }
        return RC_WEAR_HEAVY;
    }

    return RC_WEAR_OK;
}

/*
 * tattoo
 */
int TattooWearloc::canWear( Character *ch, Object *obj, int flags )
{
    if (!ch->is_immortal( )) 
        return RC_WEAR_NOMATCH;
    else
        return DefaultWearlocation::canWear( ch, obj, flags );
}

bool TattooWearloc::canRemove( Character *ch, Object *obj, int flags )
{
    if (IS_SET(flags, F_WEAR_VERBOSE))
        echo_master(ch, _("Лишь Божественные Силы могут избавить тебя от %O2."), obj);

    return false;
}

/*
 * tail 
 */
void TailWearloc::affectsOnEquip( Character *ch, Object *obj ) 
{ 
}

void TailWearloc::affectsOnUnequip( Character *ch, Object *obj ) 
{ 
}

int TailWearloc::canWear( Character *ch, Object *obj, int flags ) {
    if (find( ch ) != NULL) {
        if (IS_SET(flags, F_WEAR_VERBOSE))
            echo_master(ch, _("На твой хвост уже что-то надето."));
        return RC_WEAR_CONFLICT;
    }
    return DefaultWearlocation::canWear( ch, obj, flags );
}

/*
 * utils
 */

bool obj_is_worn(Object *obj)
{
    return obj->wear_loc->givesAffects();
}

bool wear_is_owned_pet(Character *ch)
{
    return ch != 0
           && ch->is_npc( )
           && ch->master != 0
           && !ch->master->is_npc( )
           && ch->master->getPC( )->pet == ch;
}

BHV(collar);

bool wear_is_pet_collar(Object *obj)
{
    return obj != 0 && obj->pIndexData != 0
           && obj->pIndexData->behaviors.isSet( bhv_collar );
}

bool wear_pet_allows(Character *ch, Object *obj, Wearlocation *loc)
{
    return wear_is_owned_pet( ch )
           && wear_is_pet_collar( obj )
           && loc != 0 && wear_neck_1 == loc;
}
