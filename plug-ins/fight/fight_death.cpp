/* $Id: fight_death.cpp,v 1.1.2.17 2010-09-01 21:20:44 rufina Exp $
 *
 * ruffina, 2004
 */
/***************************************************************************
 * Все права на этот код 'Dream Land' пренадлежат Igor {Leo} и Olga {Varda}*
 * Некоторую помощь в написании этого кода, а также своими идеями помогали:*
 *    Igor S. Petrenko            {NoFate, Demogorgon}                           *
 *    Koval Nazar            {Nazar, Redrum}                                    *
 *    Doropey Vladimir            {Reorx}                                           *
 *    Kulgeyko Denis            {Burzum}                                           *
 *    Andreyanov Aleksandr  {Manwe}                                           *
 *    и все остальные, кто советовал и играл в этот MUD                           *
 ***************************************************************************/

#include <jsoncpp/json/json.h>
#include "so.h"
#include "plugin.h"
#include "wrapperbase.h"
#include "feniamanager.h"
#include "reglist.h"
#include "regcontainer.h"
#include "register-impl.h"
#include "lex.h"
#include "fenia_utils.h"
#include "string_utils.h"
#include "core/behavior/behavior_utils.h"
#include "../loadsave/behavior_utils.h"
#include "schedulertask.h"
#include "dlscheduler.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "core/object.h"
#include "religion.h"
#include "playerattributes.h"
#include "commonattributes.h"
#include "pcharactermanager.h"
#include "player_account.h"
#include "room.h"
#include "affect.h"
#include "liquid.h"

#include "configurable.h"
#include "dreamland.h"
#include "save.h"
#include "interp.h"
#include "wiznet.h"
#include "messengers.h"
#include "infonet.h"
#include "areaquestutils.h"
#include "desire.h"
#include "act.h"
#include "loadsave.h"
#include "instances.h"
#include "fight_extract.h"
#include "merc.h"
#include "damage.h"
#include "fight.h"
#include "pvp.h"
#include "skillmanager.h"
#include "vnum.h"
#include "def.h"
#include "l10n.h"
#include "msp.h"

using namespace std;

// Temporary kill statistics.
player_kill_stat_t player_kill_stat;

// A set of PK looting rules defined in fight/loot.json.
Json::Value loot;
CONFIGURABLE_LOADED(fight, loot)
{
    loot = value;
}

// Combat AI profiles (fight/combat_ai.json). Read only by Fenia, through
// .config("fight/combat_ai"): see dreamland_fenia "utils/combat ai".
CONFIGURABLE_DECL(fight, combat_ai)

// Boss signature moves and phase scenes (fight/boss_mods.json), split out of
// combat_ai.json so hot combat_ai reads stay small. Read only by Fenia.
CONFIGURABLE_DECL(fight, boss_mods)

// World bosses, the heralds of the Paths (fight/world_boss.json): numbers,
// rooms and news texts. Read only by Fenia, see dreamland_fenia "utils/worldboss".
CONFIGURABLE_DECL(fight, world_boss)

// Drugs and alcohol (fight/drugs.json): stages, dependence, remedies.
// Read only by Fenia, through .config("fight/drugs"): see dreamland_fenia
// "utils/drugs".
CONFIGURABLE_DECL(fight, drugs)

// Law-abidance (fight/law.json): ethos scaling, bands, wanted-clear lines.
// Read only by Fenia, through .config("fight/law"): see dreamland_fenia
// "utils/law".
CONFIGURABLE_DECL(fight, law)

enum {
    LOOT_DESTROY,
    LOOT_DROP,
    LOOT_KEEP,
    LOOT_WEAR,
};

enum {
    FLOOT_PURGE = (A),
};

#define GHOST_MIN_LEVEL (PK_MIN_LEVEL + 10)

RELIG(shamash);
GSN(poured_liquid);
LIQ(blood);

/*-----------------------------------------------------------------------------------------*
 * death autocommands 
 *-----------------------------------------------------------------------------------------*/
DESIRE(bloodlust);

class DeathAutoCommands {
public:
    DeathAutoCommands( Character *killer, Character *ch )
                 : killer( killer ), ch( ch ), corpse( 0 )
    {
    }

    void run( )
    {
        if (!killer || !ch->is_npc( ) || killer->in_room != ch->in_room)
            return;

        findCorpse( );

        // Groupmates glance in before the killer loots, whoever landed the blow:
        // a charmed pet's kill shows its master the corpse too.
        groupLook( );

        if (!applicable( ))
            return;

        autoLook( );
        autoLoot( );
        autoGold( );
        autoBlood( );
        autoSacrifice( );
    }

protected:
    void findCorpse( )
    {
        for (Object *obj = killer->in_room->contents; obj; obj = obj->next_content)
            if (obj->item_type == ITEM_CORPSE_NPC 
                && obj->value3() == ch->getNPC( )->pIndexData->vnum) 
            {
                corpse = obj;
                break;
            }
    }

    virtual bool applicable( )
    {
        if (!killer || killer->is_npc( ))
            return false;

        if (!ch->is_npc( ))
            return false;

        if (killer->in_room != ch->in_room)
            return false;
        
        return true;
    }

    void autoLoot( )
    {
        if (!corpse || !corpse->contains) 
            return;

        if (IS_SET(killer->act, PLR_AUTOLOOT)){
            if (!killer->can_see( corpse )) {
                if (IS_AFFECTED(killer, AFF_BLIND))
                    killer->pecho(_("{WТы пытаешься вслепую ограбить труп, но ничего не выходит.{x"));
                else
                    killer->pecho(_("{WТы пытаешься ограбить труп, но почему-то не находишь его.{x"));
                return;
            }
            else {
                // Pull each item by id, skipping red-hot (incandescent) ones. An
                // incandescent item burns whoever picks it up (get.cpp oprog_get) and can
                // kill the looter the instant autoloot grabs it -- leave it in the corpse
                // to be taken by hand, deliberately. get_obj_list resolves the item by id.
                static int gsn_incandescent = SkillManager::getThis( )->lookup("incandescent");
                Room *startRoom = killer->in_room;
                bool announced = false;
                Object *obj_next;
                for (Object *obj = corpse->contains; obj; obj = obj_next) {
                    obj_next = obj->next_content;

                    if (gsn_incandescent >= 0 && obj->isAffected(gsn_incandescent))
                        continue;

                    if (!announced) {
                        killer->pecho(_("{WТы методично обдираешь все вещи с трупа:{x"));
                        announced = true;
                    }
                    interpret_raw(killer, "get", "%lld %lld", obj->getID(), corpse->getID());

                    if (killer->isDead( ) || killer->in_room != startRoom)
                        return;
                }
            }
        }
    }

    void autoLook( )
    {
        if (!corpse || !corpse->contains)
            return;

        // 'autolook' config option retired -- players always glance into the corpse.
        if (!killer->is_npc( )) {
            if (!killer->can_see( corpse )) {
                if (IS_AFFECTED(killer, AFF_BLIND))
                    killer->pecho(_("{WТебе хочется осмотреть труп, но ты ничего не видишь!{x"));
                else
                    killer->pecho(_("{WТы пытаешься осмотреть труп, но почему-то не находишь его.{x"));
                return;
            }
            else {
                interpret_raw(killer, "look", "in %lld", corpse->getID());
            }
        }
    }

    void groupLook( )
    {
        if (!corpse || !corpse->contains)
            return;

        // Collect first: a look trigger may move someone out of the room list.
        list<Character *> lookers;
        for (Character *rch = killer->in_room->people; rch; rch = rch->next_in_room)
            if (rch != killer && !rch->is_npc( ) && IS_AWAKE( rch ) && is_same_group( rch, killer ))
                lookers.push_back( rch );

        Room *room = killer->in_room;
        for (auto &rch: lookers)
            if (!rch->isDead( ) && rch->in_room == room && rch->can_see( corpse ))
                interpret_raw(rch, "look", "in %lld", corpse->getID());
    }

    void autoGold( )
    {
        if (!corpse || !corpse->contains)
            return;

        // 'autogold' config option retired -- players always loot coins from the corpse.
        if (!killer->is_npc( )) {
            Object *money = get_obj_list_type( killer, ITEM_MONEY, corpse->contains );

            if (money)
                interpret_raw(killer, "get", "%lld %lld", money->getID(), corpse->getID());
        }
    }

    void autoBlood( )
    {
        // 'config noautoblood' opts out of both the flavour and the bloodlust gain.
        if (IS_SET(killer->getPC( )->config, CONFIG_NOAUTOBLOOD))
            return;

        if (desire_bloodlust->applicable( killer->getPC( ) )
        && !(IS_BLOODLESS(ch)))
        {
            // The "drink the last drops of life" flavour only fits a transformed
            // vampire -- a vampire in human form saw it on every kill (Ash's bug).
            // Bloodlust still accrues as before, regardless of form.
            if (IS_VAMPIRE( killer )) {
                oldact(_("{R$c1 выпивает последние капли жизни из $C2!{x"), killer, 0,ch,TO_ROOM);
                oldact(_("{RТы выпиваешь последние капли жизни из $C2!{x"), killer, 0,ch,TO_CHAR);
            }
            desire_bloodlust->gain( killer->getPC( ), 3 );
        }
    }

    void autoSacrifice( )
    {
        if (!corpse)
            return;
        
        if (!IS_SET(killer->act, PLR_AUTOSAC))
            return;

        if (IS_SET(killer->act, PLR_AUTOLOOT) && corpse->contains)
            return;

        interpret_raw( killer, "sacrifice", "%lld", corpse->getID());
    }

    Character *killer;
    Character *ch;
    Object *corpse;
};


/*-----------------------------------------------------------------------------------------*
 * death penalties
 *-----------------------------------------------------------------------------------------*/
PROF(samurai);

class PlayerDeleteTask : public SchedulerTask {
public:
    typedef ::Pointer<PlayerDeleteTask> Pointer;
    
    PlayerDeleteTask( PCharacter *p, Character *k, const MultiMessage &m )
                      : pvict( p ), killer( k ), msgWiznet( m )
    {
    }
    virtual void run( )
    {
        pvict->pecho(_("Милостивая Варда больше не сможет тебя возродить."));
        pvict->pecho(_("Ты превращаешься в призрак в последний раз и навсегда покидаешь этот мир."));
        oldact(_("$c1 УМЕ$gРЛО|Р|РЛА, и навсегда покину$gло|л|ла этот мир.\n\r"), pvict,0,0,TO_ROOM);
        
        // Immortal wiznet + Telegram stay RU (policy); Discord = EN; the info
        // channel renders per viewer, with the news frame prepended in each
        // language so %C1 (the victim) still resolves per recipient.
        DLString msgRu = fmtLang(LANG_RU, msgWiznet, pvict, killer);
        wiznet( 0, 0, 0, msgRu.c_str());
        MultiMessage info(
            DLString("{CNews: ") + msgWiznet.getMessage(LANG_EN),
            DLString("{CВести: ") + msgWiznet.getMessage(LANG_RU),
            DLString("{CВісті: ") + msgWiznet.getMessage(LANG_UA));
        infonet( pvict, 0, info, pvict, killer );
        send_to_discord_stream(":ghost: " + fmtLang(LANG_EN, msgWiznet, pvict, killer));
        send_telegram( msgRu.c_str());

        Player::quitAndDelete( pvict );
    }
    virtual int getPriority( ) const
    {
        return SCDP_IOWRITE - 100;
    }

private:
    PCharacter *pvict;
    Character *killer;
    MultiMessage msgWiznet;
};

class DeathPenalties {
public:
    DeathPenalties( Character *killer, Character *ch )
             : killer( killer ), ch( ch )
    {
        if (!ch->is_npc( ))
            pch = ch->getPC( );
    }

    bool run( ) 
    {
        if (!applicable( ))
            return false;

        pch->death++;

        return penaltyDelete( ) 
               || penaltyConstitution( )
               || penaltyCharisma( );
    }

protected:
    virtual bool applicable( ) 
    {
        if (ch->is_npc( )) 
            return false;
        
        if (!killer)
            return false;
            
        if (ch != killer
            && !(killer->is_npc( ) && !killer->master && !killer->leader)
            && !IS_SET(ch->act, PLR_WANTED))
            return false;

        return true;
    }

    bool penaltyConstitution( )
    {
        if (pch->getProfession( ) == prof_samurai)
            return false;

        if (pch->getReligion() == god_shamash)
            return false;

        if (pch->death % 5)
            return false;

        pch->perm_stat[STAT_CON]--;

        if (pch->perm_stat[STAT_CON] >= 3) {
            pch->pecho(_("Ты чувствуешь, как твое телосложение уменьшается после этой смерти."));
            return false;
        }
        
        pch->perm_stat[STAT_CON] = 10;

        DLScheduler::getThis( )->putTaskNOW(
            PlayerDeleteTask::Pointer( NEW, pch, killer,
                _("%C1 теряет слишком много очков телосложения и навсегда покидает этот мир.") ) );
        return true;
    }

    bool penaltyCharisma( )
    {
        if (pch->getProfession( ) == prof_samurai) {
            // death was already incremented: this fires on every third death.
            if ((pch->death % 3) == 0) {
                pch->perm_stat[STAT_CHA]--;
                pch->pecho(_("Ты чувствуешь, как твое обаяние уменьшается после этой смерти."));
            }
        }

        return false;
    }

    bool penaltyDelete( )
    {
        if (pch->getProfession( ) != prof_samurai)
            return false;
            
        if (pch->death < 10)
            return false;
            
        pch->death = 0;

        DLScheduler::getThis( )->putTaskNOW(
            PlayerDeleteTask::Pointer( NEW, pch, killer,
                _("%C1 десятый раз гибнет смертью самурая и навсегда покидает этот мир") ) );
        return true;
    }

    Character *killer;
    Character *ch;
    PCharacter *pch;
};

class DeathEventHandler : public Plugin, public EventHandler {
public:
    typedef ::Pointer<DeathEventHandler> Pointer;

    virtual void initialization()
    {
        eventBus->subscribe(typeid(CharDeathEvent), Pointer(this));
    }

    virtual void destruction()
    {
        eventBus->unsubscribe(typeid(CharDeathEvent), Pointer(this));
    }

    virtual void handleEvent(const type_index &eventType, const Event &event) const
    {
        const CharDeathEvent &evt = static_cast<const CharDeathEvent &>(event);
        Character *victim = evt.victim;
        Character *killer = evt.killer;
        bitstring_t flags = evt.flags;
        DLString label = evt.label;
        int damtype = evt.damtype;

        raw_kill( victim, flags, killer, label, damtype );
    }
};

static void loot_transform( Object *obj, Character *ch )
{
    // ROT_DEATH flag is only effective when the second owner dies (i.e. not the original mob that was reset with this item). 
    // Keys are the only historic exception to this rule and begin to rot immediately after mob's death.
    if (IS_SET(obj->extra_flags, ITEM_ROT_DEATH)) {
        if (ch->is_npc() && obj->reset_mob == ch->getID() && obj->item_type != ITEM_KEY) {
            // Do nothing, this was the original owner.
        } else {
            // Sic transit
            obj->timer = number_range( 5, 10 );
            REMOVE_BIT(obj->extra_flags, ITEM_ROT_DEATH);
        }
    }

    REMOVE_BIT(obj->extra_flags, ITEM_VIS_DEATH);

    switch (obj->item_type) {
    case ITEM_POTION:
        obj->timer = number_range( 500, 1000 );
        break;
    case ITEM_SCROLL:
        obj->timer = number_range( 1000, 2500 );
        break;
    case ITEM_WEAPON:
        if (ch->is_npc( ))
            obj->condition = min(obj->condition, number_range( 30, 80 ));
        break;
    case ITEM_ARMOR:
        if (ch->is_npc( ))
            obj->condition = min(obj->condition, number_range( 10, 70 ));
        break;
    case ITEM_FOOD:
        if (ch->is_npc( ))
            obj->condition = min(obj->condition, number_range( 10, 50 ));
        break;
    }
}

static int loot_position( Object *obj, Character *ch, int flags = 0 )
{
    if (obj->wear_loc == wear_tattoo) 
        return LOOT_WEAR;

    if (IS_SET( obj->extra_flags, ITEM_INVENTORY )) 
        return LOOT_DESTROY;
   
    if (obj->pIndexData->limit != -1 && obj->pIndexData->count > obj->pIndexData->limit) 
        return LOOT_DESTROY;
    
    if (IS_SET(flags, FLOOT_PURGE)) {
        if (IS_SET(obj->extra_flags, ITEM_NOPURGE) 
            || IS_SET(obj->pIndexData->extra_flags, ITEM_NOPURGE))
            return LOOT_DROP;

        return LOOT_DESTROY;
    }
    else {
        if (!ch->is_npc( ) && ch->getPC( )->getAttributes( ).isAvailable( "fullloot" ))
            return LOOT_DROP;
        
        return LOOT_KEEP;
    }
}

static Object * corpse_create( Character *ch )
{
    Object *corpse;
    DLString name;

    if (ch->is_npc( ) && IS_SET( ch->form, FORM_INSTANT_DECAY )) {
        ch->in_room->echo( POS_RESTING, _("%1$^C1 превраща%1$nется|ются в прах и развеива%1$nется|ются по ветру, не оставляя после себя трупа."), ch );
        return NULL;
    }    
    
    name = ch->getNameP( '2' );
    corpse = create_object(
                    get_obj_index(
                        ch->is_npc( ) ? OBJ_VNUM_CORPSE_NPC : OBJ_VNUM_CORPSE_PC), 0);

    if (ch->is_npc( )) {
        corpse->timer = number_range( 3, 6 );
    }
    else {
        corpse->timer = number_range( 20, 25 );
        corpse->setOwner( ch->getNameC() );
    }

    corpse->from = name;
    corpse->cost = 0;
    corpse->level = ch->getRealLevel( );
    // Substitute the victim's name into the corpse short descr and description
    // for every language, using the name declined in that same language, so a
    // viewer sees a clean single-language corpse instead of a raw "%s".
    for (int l = LANG_MIN; l < LANG_MAX; l++) {
        lang_t lang = (lang_t)l;
        DLString lname = ch->getNameP('2', lang);
        corpse->setShortDescr( fmt(0, corpse->getShortDescr(lang).c_str(), lname.c_str()), lang );
        corpse->setDescription( fmt(0, corpse->getDescription(lang).c_str(), lname.c_str()), lang );
    }

    if (IS_EDIBLE_FORM(ch->form))
        corpse->value0((1 << ch->getSize( )) - 1);

    corpse->value1(ch->getModifyLevel( ));
    corpse->value2(ch->parts);

    if (ch->is_npc( ))
        corpse->value3(ch->getNPC( )->pIndexData->vnum);
    else
        corpse->value3(ch->getPC( )->getHometown( )->getPit( ));
    
    corpse->value4(ch->alignment);
    switch ( ch->getSize( ) ) {
        default:
        case 0:
            corpse->weight = number_range(20, 120);
            break;
        case 1:
            corpse->weight = number_range(140, 800);
            break;
        case 2:
            corpse->weight = number_range(800, 2200);
            break;
        case 3:
            corpse->weight = number_range(3000, 6000);
            break;
        case 4:
            corpse->weight = number_range(6500, 10000);
            break;
        case 5:
            corpse->weight = number_range(11000, 18000);
            break;
        case 6:
            corpse->weight = number_range(20000, 30000);
            break;
    }
    
    return corpse;
}

static void corpse_looting( Object *corpse, Character *ch, Character *killer )
{
    if (!corpse)
        return;

    if (!killer)
        return;
        
    if (ch->is_npc( ))
        return;

    if (killer->is_npc())
        return;

    list<Object *> items = corpse->getItems();

    if (IS_SET(ch->act, PLR_WANTED)) {
        corpse->killer = "!anybody!";
        corpse->count = items.size() * loot["wantedCountPercent"].asInt() / 100;
    }
    else {
        corpse->killer = killer->getNameC();
        corpse->count = loot["maxTotalCount"].asInt();
    }

    // Mark items with a "looting" property based on the rules. 
    const DLString mark("loot");

    for (auto &obj: items) {
        obj->removeProperty(mark);

        if (obj->item_type == ITEM_MONEY)
            obj->setProperty(mark, loot["money"].asString());
        else if (obj->pIndexData->limit > 0)
            obj->setProperty(mark, loot["limits"].asString());
        else if (!obj->getProperty("tier").empty())
            obj->setProperty(mark, loot["randoms"].asString());
        else if (obj->item_type == ITEM_PILL 
                || obj->item_type == ITEM_SCROLL
                || obj->item_type == ITEM_POTION
                || obj->item_type == ITEM_WAND
                || obj->item_type == ITEM_STAFF
                || obj->item_type == ITEM_WARP_STONE)
            obj->setProperty(mark, loot["magic"].asString());
        else if (obj->item_type == ITEM_RECIPE)
            obj->setProperty(mark, loot["recipes"].asString());
        else
            obj->setProperty(mark, loot["other"].asString());
    }
}

static void corpse_money( Object *corpse, Character *ch )
{
    Object *money;
    
    if (ch->gold <= 0 && ch->silver <= 0)
        return;
    
    money = Money::create( ch->gold, ch->silver );

    if (corpse)
        obj_to_obj( money, corpse );
    else
        obj_to_room( money, ch->in_room );

    ch->gold = 0;
    ch->silver = 0;
}

// Where this char's corpse goes: low-level PCs to their altar, others stay.
static Room * corpse_target_room( Character *ch )
{
    Room *corpse_room = 0;

    if (!ch->is_npc( ) && ch->getModifyLevel( ) < GHOST_MIN_LEVEL) 
        corpse_room = get_room_instance( ch->getPC()->getHometown( )->getAltar( ), ch->in_room );
    
    if (!corpse_room)
        corpse_room = ch->in_room;

    return corpse_room;
}

static void corpse_place( Object *corpse, Character *ch )
{
    if (!corpse)
        return;

    obj_to_room( corpse, corpse_target_room( ch ) );
}

static void corpse_fill( Object *corpse, Character *ch, int flags = 0 )
{
    Object *obj, *obj_next;
    DLString worn;

    for (obj = ch->carrying; obj; obj = obj_next) {
        obj_next = obj->next_content;
        
        switch (loot_position( obj, ch, flags )) {
        case LOOT_DESTROY:
            extract_obj( obj );
            continue;

        case LOOT_DROP:
            obj_from_char( obj );
            obj_to_room( obj, ch->in_room );
            break;

        case LOOT_KEEP:
            // Remember where the item have been worn to correctly format 'get' command messages.
            worn = obj->wear_loc != wear_none ? 
                        obj->wear_loc->getName() : DLString::emptyString;
            obj_from_char( obj );

            if (corpse) {
                obj->from = worn;
                obj_to_obj( obj, corpse );
            } else 
                obj_to_room( obj, ch->in_room );
            break;

        case LOOT_WEAR:
            break;
        }

        loot_transform( obj, ch );
    }
}    

static void corpse_reequip( Character *victim )
{
    for (Object *obj = victim->carrying; obj; obj = obj->next_content) {
        Wearlocation *wearloc = obj->wear_loc.getElement();
        wearloc->unequip(obj);
        wearloc->equip( obj );
    }
}

/*
 * This char's corpse lying in room, created after object id minId
 * (0 = any age). Matches what corpse_create writes: the RU genitive name in
 * 'from', the mob vnum in value3 for NPCs, the owner for PCs.
 */
static Object * corpse_find( Character *ch, Room *room, long long minId )
{
    if (!room)
        return 0;

    DLString name = ch->getNameP( '2' );

    for (Object *obj = room->contents; obj; obj = obj->next_content) {
        if (obj->getID( ) <= minId || obj->from != name)
            continue;

        if (ch->is_npc( )
            && obj->item_type == ITEM_CORPSE_NPC
            && obj->value3( ) == ch->getNPC( )->pIndexData->vnum)
            return obj;

        if (!ch->is_npc( )
            && obj->item_type == ITEM_CORPSE_PC
            && obj->getOwner( ) == ch->getNameC( ))
            return obj;
    }

    return 0;
}

/*
 * Today's C++ corpse: create, money, place, fill, looting. If a failed Fenia
 * maker already made a corpse (created after fenia_min_id), finish that one
 * instead of making a second body. Returns the room the corpse landed in,
 * or 0 for no corpse.
 */
static Room * make_corpse_legacy( Character *killer, Character *ch, long long fenia_min_id )
{
    Object *corpse = 0;

    if (fenia_min_id > 0) {
        corpse = corpse_find( ch, corpse_target_room( ch ), fenia_min_id );
        if (!corpse)
            corpse = corpse_find( ch, ch->in_room, fenia_min_id );
        // Fenia .create() parks a new object in its storage room (vnum 9,
        // ROOM_VNUM_FENIA_STORAGE) until it is placed; place it properly.
        if (!corpse) {
            corpse = corpse_find( ch, get_room_instance( 9 ), fenia_min_id );
            if (corpse) {
                obj_from_room( corpse );
                corpse_place( corpse, ch );
            }
        }
    }

    bool reused = corpse != 0;

    if (!reused)
        corpse = corpse_create( ch );

    corpse_money( corpse, ch );

    if (!reused)
        corpse_place( corpse, ch );

    corpse_fill( corpse, ch );
    corpse_looting( corpse, ch, killer );

    return corpse && corpse->in_room ? corpse->in_room : 0;
}

/*
 * Ask Fenia .tmp.corpse.make(vict, killer, label, damtype) to make the corpse
 * (docs/combat/FENIA_MAKE_CORPSE_PLAN.md). It answers with a number: N > 0 --
 * done, corpse in room N as seen from the death room (a private copy has the
 * vnums of the public rooms); -1 -- done, no corpse. Anything else, no function
 * bound, or a throw means "not handled" and the C++ corpse is made instead.
 * invoked tells whether the maker actually ran (it may have left a corpse).
 */
static bool corpse_fenia( Character *killer, Character *ch, const DLString &label, int damtype, Room *deathRoom, Room *&corpseRoom, bool &invoked )
{
    using namespace Scripting;

    invoked = false;

    if (!FeniaManager::wrapperManager)
        return false;

    static IdRef ID_TMP("tmp"), ID_CORPSE("corpse"), ID_FUNC("make");

    try {
        // Check each level: dereferencing a member of a missing (NONE)
        // namespace throws, which would croak on every death.
        Register tmp = *Context::root[ID_TMP];
        if (tmp.type != Register::OBJECT)
            return false;

        Register ns = *tmp[ID_CORPSE];
        if (ns.type != Register::OBJECT)
            return false;

        Register function = *ns[ID_FUNC];
        if (function.type != Register::FUNCTION)
            return false;

        RegisterList args;
        args.push_back(FeniaManager::wrapperManager->getWrapper(ch));
        args.push_back(killer ? FeniaManager::wrapperManager->getWrapper(killer) : Register());
        args.push_back(Register(label));
        args.push_back(Register(damtype));

        invoked = true;
        Register result = function.toFunction()->invoke(ns, args);

        if (result.type != Register::NUMBER)
            return false;

        int rc = result.toNumber();
        if (rc > 0) {
            corpseRoom = get_room_instance( rc, deathRoom );
            return true;
        }
        if (rc == -1) {
            corpseRoom = 0;
            return true;
        }

    } catch (const ::Exception &e) {
        FeniaManager::getThis()->croak(0, Register(DLString("corpse.make")), e);
    }

    return false;
}

/*
 * Safety net after either path: nothing but tattoos (and no money) may stay
 * on the body. Leftovers go into this char's corpse in the corpse room, or
 * onto the floor, the same way corpse_fill would have put them.
 */
static void corpse_sweep_leftovers( Character *ch, Room *corpseRoom, long long minId )
{
    bool leftover = ch->gold > 0 || ch->silver > 0;

    for (Object *obj = ch->carrying; obj && !leftover; obj = obj->next_content)
        if (obj->wear_loc != wear_tattoo)
            leftover = true;

    if (!leftover)
        return;

    LogStream::sendWarning( ) << "corpse: sweeping leftovers from " << ch->getNameC( ) << endl;

    Object *corpse = corpse_find( ch, corpseRoom, minId );

    corpse_money( corpse, ch );
    corpse_fill( corpse, ch );
}

/*
 * A player who dies inside a private copy wakes at the hometown altar, out in
 * the public world (extract_dead_player). The corpse waits in the copy's exit
 * room, so nobody has to break back in. With no altar, or an altar inside the
 * same copy (the Galeon chapel), both stay in the copy. A copy opened with
 * corpses "stay" keeps the corpse where it fell, for the group, and it dies
 * with the copy.
 * Runs after either corpse maker. Returns the room the corpse is in now.
 */
static Room * corpse_leave_copy( Character *ch, Room *corpseRoom, long long minId )
{
    if (ch->is_npc( ) || !corpseRoom || !corpseRoom->isInstanced( ))
        return corpseRoom;

    if (instance_option_string( corpseRoom->area, "corpses" ) == "stay")
        return corpseRoom;

    Room *altar = get_room_instance( ch->getPC( )->getHometown( )->getAltar( ), corpseRoom );
    if (!altar || altar->area == corpseRoom->area)
        return corpseRoom;

    Object *corpse = corpse_find( ch, corpseRoom, minId );
    if (!corpse)
        return corpseRoom;

    Room *exitRoom = instance_exit_room( corpseRoom->area );
    obj_from_room( corpse );
    obj_to_room( corpse, exitRoom );
    return exitRoom;
}

/*
 * Make a corpse out of a character.
 */
static void make_corpse( Character *killer, Character *ch, const DLString &label, int damtype )
{
    if (ch->is_mirror( ))
        return;

    // Items leave the body in silence (trello CfBE2ybI): their Remove triggers
    // and wear-offs still run, but announce nothing. Save/restore, so a nested
    // death inside a Remove trigger can't clear the outer window.
    struct DyingGuard {
        Character *ch;
        bool saved;
        DyingGuard( Character *c ) : ch( c ), saved( c->dying ) { ch->dying = true; }
        ~DyingGuard( ) { ch->dying = saved; }
    } dyingGuard( ch );

    Room *deathRoom = ch->in_room;
    Room *corpseRoom = 0;
    bool invoked = false;
    long long feniaMinId = 0;
    
    dreamland->removeOption( DL_SAVE_OBJS );
    dreamland->removeOption( DL_SAVE_MOBS );

    // A death nested inside the maker (it killed the victim again) takes
    // the C++ path, so the maker can't recurse into itself.
    bool handled = false;
    if (!dyingGuard.saved) {
        feniaMinId = dreamland->genID( );
        handled = corpse_fenia( killer, ch, label, damtype, deathRoom, corpseRoom, invoked );
    }

    if (!handled)
        corpseRoom = make_corpse_legacy( killer, ch, invoked ? feniaMinId : 0 );

    corpse_sweep_leftovers( ch, corpseRoom, invoked ? feniaMinId : 0 );
    corpseRoom = corpse_leave_copy( ch, corpseRoom, invoked ? feniaMinId : 0 );
    ch->getClan( )->makeMonument( ch, killer, damtype );

    dreamland->resetOption( DL_SAVE_OBJS );
    dreamland->resetOption( DL_SAVE_MOBS );

    save_items( deathRoom );
    save_mobs( deathRoom );

    if (corpseRoom && corpseRoom != deathRoom)
        save_items( corpseRoom );
}

Object * bodypart_create( int vnum, Character *ch, Object *corpse )
{
    Object *obj;
    DLString body_name;
    bitstring_t body_form = 0;
    int body_level = 0, body_vnum = 0;
    Room *body_room;
    
    // Get body part owner name and other details. 
    // For body parts created upon 'ch' death - take details directly from character.
    // For parts chopped off from existing corpses - guess from the corpse short description.
    if (ch) {
        body_name = ch->getNameP( '2' );
        body_form = ch->form;
        body_level = ch->getModifyLevel( );
        body_room = ch->in_room;
        body_vnum = ch->is_npc( ) ? ch->getNPC( )->pIndexData->vnum : 0;
    }
    else if (corpse) {
        body_name = corpse->getShortDescr( '1', LANG_DEFAULT ).replaces( "труп ", "" );
        if (body_name.size( ) == corpse->getShortDescr( '1', LANG_DEFAULT ).size( ))
            body_name = "";
        
        if (corpse->value3()) {
            MOB_INDEX_DATA *pBodyOwner;
            if (( pBodyOwner = get_mob_index( corpse->value3() ) ))
                body_form = pBodyOwner->form;
        }

        body_level = corpse->value1();
        body_room = corpse->getRoom( );
        body_vnum = corpse->value3();
    }
    else {
        body_room = get_room_instance( ROOM_VNUM_LIMBO );
    }

    obj        = create_object( get_obj_index( vnum ), 0 );
    obj->timer = number_range( 4, 7 );
    
    // Format body part name, adding owner name to its description, e.g. "отрезанная рука Керрада"
    // If there're no format symbols in the body part names, just concatenate owner name to it.
    // Do this per language: when the owner character is known, use its name declined
    // in that language; for parts guessed from an existing corpse, reuse the derived
    // (default-language) name across all languages.
    for (int l = LANG_MIN; l < LANG_MAX; l++) {
        lang_t lang = (lang_t)l;
        DLString nm = ch ? ch->getNameP('2', lang) : body_name;

        if (String::contains(obj->getShortDescr(lang), "%"))
            obj->setShortDescr( fmt(0, obj->getShortDescr(lang).c_str(), nm.c_str()), lang);
        else
            obj->setShortDescr(obj->getShortDescr(lang) + DLString::SPACE + nm, lang);

        if (String::contains(obj->getDescription(lang), "%"))
            obj->setDescription(fmt(0, obj->getDescription(lang).c_str(), nm.c_str()), lang);
        else
            obj->setDescription(obj->getDescription(lang) + DLString::SPACE + nm, lang);
    }

    obj->from = body_name;
    obj->level = body_level;

    if (obj->item_type == ITEM_FOOD) {
        if (IS_SET(body_form, FORM_POISON))
            obj->value3(1);
        else if (!IS_EDIBLE_FORM(body_form))
            obj->item_type = ITEM_TRASH;
    }
    
    obj->value4(body_vnum);
    obj_to_room( obj, body_room );

    return obj;
}

static void killed_npc_gain( Character *killer, NPCharacter *victim )
{
    victim->getNPC( )->pIndexData->killed++;

    if (killer && !killer->is_npc()) {
        int vnum = victim->getNPC()->pIndexData->vnum;
        DLString playerName = killer->getPC()->getName();

        auto &kill_stat = player_kill_stat[playerName][vnum];
        kill_stat.first++; // total counter
        kill_stat.second = dreamland->getCurrentTime(); // last kill time
    }
}

static void ghost_gain( Character *victim )
{
    if (!victim->is_npc( )) {
        SET_DEATH_TIME(victim);

        if (victim->getModifyLevel( ) >= GHOST_MIN_LEVEL) {
            victim->pecho(_("Ты лишаешься тела на несколько минут."));
            set_ghost( victim );
        }
    }
}

static bool oprog_death( Character *victim, Character *killer )
{
    Object *obj, *obj_next;
    
    for (obj = victim->carrying; obj != 0; obj = obj_next) {
        obj_next = obj->next_content;    
        
        FENIA_CALL( obj, "Death", "CC", victim, killer )
        FENIA_NDX_CALL( obj, "Death", "OCC", obj, victim, killer )
        BEHAVIOR_CALL( obj, death, victim )
    }

    return false;
}

// onKill obj trigger for items the killer carries, e.g. a quest tool that
// takes a trophy. Fires only once the death is certain; can't abort it.
static void oprog_kill( Character *killer, Character *victim, const DLString &label )
{
    Object *obj, *obj_next;

    for (obj = killer->carrying; obj != 0; obj = obj_next) {
        obj_next = obj->next_content;

        FENIA_VOID_CALL( obj, "Kill", "CCs", killer, victim, label.c_str( ) )
        FENIA_NDX_VOID_CALL( obj, "Kill", "OCCs", obj, killer, victim, label.c_str( ) )
    }
}

// A wanted poster paid out: credit the Ruler who posted it, if online.
// Only a kill counts: not a deathtrap or the victim's own wounds. Such a
// death keeps the mark, so the poster still pays on the real kill.
static void wanted_poster_paid( Character *ch, Character *victim )
{
    if (victim->is_npc( ))
        return;

    XMLAttributes &attrs = victim->getPC( )->getAttributes( );
    XMLStringAttribute::Pointer by = attrs.findAttr<XMLStringAttribute>( "achtrack_wantedby" );
    if (!by)
        return;

    if (!IS_SET(victim->act, PLR_WANTED)) {
        attrs.eraseAttribute( "achtrack_wantedby" );
        return;
    }

    if (!ch || ch == victim)
        return;

    DLString name = by->getValue( );
    attrs.eraseAttribute( "achtrack_wantedby" );

    PCharacter *poster = PCharacterManager::findPlayer( name );
    if (poster && poster != victim)
        achievement( poster, "wanted" );
}

static bool mprog_death( Character *victim, Character *killer )
{
    aquest_trigger(victim, killer, "Death", "CC", victim, killer);
    FENIA_CALL( victim, "Death", "C", killer );
    FENIA_NDX_CALL( victim->getNPC( ), "Death", "CC", victim, killer );
    BEHAVIOR_CALL( victim->getNPC( ), death, killer );
    return false;
}

static bool mprog_kill( Character *killer, Character *victim )
{
    FENIA_CALL( killer, "Kill", "C", victim );
    FENIA_NDX_CALL( killer->getNPC( ), "Kill", "CC", killer, victim );
    BEHAVIOR_CALL( killer->getNPC( ), kill, victim );
    return false;
}


/*
 * Main death handler.
 */ 
void raw_kill( Character* victim, bitstring_t flags, Character* ch, const DLString &label, int damtype )
{
    Character *realKiller = ch;

    // A spirit's rider kills as themself: loot, quests and PK go to them. XP
    // and the kill sound stay with the mob they ride. A spirit killing its own
    // rider's body, or dying by its own hand, is no kill of theirs.
    PCharacter *rider = mob_rider( ch );
    bool possessed = rider && ch != victim && rider != victim;

    // Transfer the killer flag to master if killer is a charmed npc.
    if (possessed)
        ch = rider;
    else if (ch && ch->is_npc() && ch->master && !ch->master->is_npc() && ch != victim)
        ch = ch->master;

    stop_fighting_death( victim );
    victim->unsetLastFightTime( );

    // The /api/sandbox test actor never really dies, and nobody hears of it: no
    // death triggers (Fenia onDeath, onKill, death cry, logs), corpse, penalties,
    // ghost or pfile. It is parked in LIMBO, out of the fight, and the servlet
    // ends the session when it sees the 'sandbox_died' mark.
    if (sandbox_actor( victim )) {
        victim->getPC( )->getAttributes( ).getAttr<XMLEmptyAttribute>( "sandbox_died" );
        // Drop affects so a DoT cannot keep "killing" the parked actor every tick.
        for (auto &paf: victim->affected.clone())
            affect_remove( victim, paf );
        victim->hit = 1;
        victim->position = POS_STANDING;
        victim->pecho( "[sandbox: died]" );
        Room *limbo = get_room_instance( ROOM_VNUM_LIMBO );
        if (limbo && victim->in_room != limbo) {
            char_from_room( victim );
            char_to_room( victim, limbo );
        }
        return;
    }

    // onDeath obj trigger for carried item can interrupt normal death handling.
    if (oprog_death( victim, ch ))
        return;
    
    if (ch)
        mprog_kill( ch, victim );

    // onDeath mob trigger can interrupt normal death handling.
    if (mprog_death( victim, ch ))
        return;

    // Last chance for the global onDeath handler to interrupt the death.
    if (gprog("onDeath", "CCisi", victim, ch, -1, label.c_str(), damtype))
        return;

    // From this point on the death has certainly happened.

    // MSP, before any extract or relocation takes the victim's descriptor
    // away: the fallen hear their death, and a player who felled a legend,
    // boss or champion (a pet's kill counts for its master) hears the win.
    if (!victim->is_npc( ))
        msp_sound( victim, "combat/death", 100, 1, 100 );
    else if (ch && ch != victim && !ch->is_npc( )) {
        int tier = victim->getNPC( )->getTier( );
        Descriptor *d = possessed ? realKiller->desc : ch->desc;
        if (d && tier >= 1 && tier <= 3)
            msp_sound( d, msp_voice( "combat/kill", victim ), 100, 1, 80 );
    }

    // Mob behaviors hear about the death only once nothing can cancel it, so a
    // handler never acts on a death that did not happen. Notification only, but
    // a handler that extracted the victim ends the death here: the object is
    // back in the pool.
    ExtractWatch victimWatch( victim );
    behavior_notify( victim, "Death", "CC", victim, ch );
    if (victimWatch.gone( ))
        return;

    // A charmed pet or servant dealt the blow that felled a boss.
    if (realKiller && realKiller != ch && !possessed && victim->is_npc() && victim->getNPC()->getTier() <= 2)
        achievement( ch, "good_boy" );

    if (ch && ch != victim)
        oprog_kill( ch, victim, label );

    DeathPenalties(ch, victim).run();

    // Experience gain! A possessed mob's kill earns its rider nothing (Kit 2026-12-08).
    if (ch)
        group_gain(possessed ? realKiller : ch, victim, realKiller);

    if (!IS_SET(flags, DEATH_MOB_EXTRACT))
        make_corpse( ch, victim, label, damtype );

    // MOB is killed.
    if (victim->is_npc( )) {
        killed_npc_gain( ch, victim->getNPC( ) );

        if (IS_SET(flags, DEATH_MOB_EXTRACT)) { // full extract w/o trace, e.g. disintegrate
            extract_char(victim, true);
            return;
        }

        victim->setDead( );
        DeathAutoCommands( ch, victim ).run( );   
        return;
    }

    // PLAYER is killed.

    // Notify various attributes about player death, e.g. quest data.
    victim->getPC( )->getAttributes( ).handleEvent( DeathArguments( victim->getPC( ), ch ) );

    // Read before extract_dead_player moves the victim to the altar.
    bool sparring = victim->in_room
        && IS_SET(victim->in_room->areaIndex()->area_flag, AREA_SPARRING);

    // Reset player and move them to the altar.    
    extract_dead_player( victim->getPC( ), FEXTRACT_COUNT );

    if (!sparring)
        wanted_poster_paid( ch, victim );

    // The death is certain and its penalties, corpse and wanted-loot rules are
    // done: law-abidance rewards and the wanted/thief marks are Fenia's
    // (global/onPostDeath/law). Player victims only.
    gprog("onPostDeath", "CCsi", victim, ch, label.c_str(), (int)sparring);

    ghost_gain( victim );
    
    corpse_reequip( victim );

    // Player kills another player: flag and clan stats gain.
    // Sparring areas keep only the victim's post-death protection.
    if (ch && !ch->is_npc() && ch != victim && sparring) {
        set_slain( victim );
    }
    else if (ch && !ch->is_npc() && ch != victim) {
        set_killer( ch );
        set_slain( victim );
        ch->getClan( )->handleVictory( ch->getPC( ), victim->getPC( ) );
        victim->getClan( )->handleDefeat( victim->getPC( ), ch->getPC( ) );

        // A pet's kill flags its master but doesn't count toward clan entry rules.
        if (realKiller == ch || possessed)
            pvp_count_kill( ch->getPC( ), victim->getPC( ) );

        ch->getPC()->save();
    }

    victim->getPC()->save();
}

extern "C"
{
    SO::PluginList initialize_fight( )
    {
        SO::PluginList ppl;

        Plugin::registerPlugin<DeathEventHandler>( ppl );
        return ppl;
    }
}

