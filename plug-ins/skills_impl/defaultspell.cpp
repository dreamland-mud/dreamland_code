/* $Id: defaultspell.cpp,v 1.1.2.13.6.18 2010-09-01 21:20:46 rufina Exp $
 *
 * ruffina, 2004
 */
#include <math.h>
#include <string.h>
#include <jsoncpp/json/json.h>

#include "player_utils.h"
#include "defaultspell.h"
#include "configurable.h"
#include "skillreference.h"
#include "spelltarget.h"
#include "spellmanager.h"
#include "skillgroup.h"
#include "defaultskillgroup.h"
#include "skill_utils.h"
#include "feniaskillaction.h"
#include "religion.h"

#include "fenia/exceptions.h"
#include "affect.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "object.h"
#include "room.h"
#include "magic.h"
#include "fight.h"
#include "fight_exception.h"
#include "stats_apply.h"
#include "commonattributes.h"
#include "religionutils.h"
#include "movetypes.h"
#include "directions.h"
#include "terrains.h"
#include "move_utils.h"
#include "doors.h"
#include "profflags.h"
#include "subclassrules.h"
#include "commandflags.h"
#include "objthrow.h"
#include "merc.h"
#include "loadsave.h"
#include "act.h"

#include "def.h"
#include "clanreference.h"
#include "clanownshook.h"
#include "rageoath.h"
#include "l10n.h"

GSN(spellbane);
GSN(garble);
GSN(spell_craft);
GSN(improved_maladiction);
GSN(improved_benediction);
GSN(holy_remedy);
GSN(mastering_spell);
GSN(magic_concentrate);

PROF(cleric);
PROF(paladin);

GROUP(maladictions);
GROUP(benedictions);
GROUP(curative);
GROUP(healing);
GROUP(combat);
GROUP(clan);
GROUP(transportation);

RELIG(none);

CLAN(shalafi);


DefaultSpell::DefaultSpell( ) 
        : Spell(),
          target( TAR_IGNORE, &target_table ), 
          position( POS_STANDING, &position_table ), 
          type( SPELL_NONE, &spell_types ),
          casted( true ),
          ranged(true),
          flags(0, &spell_flags),
          order(0, &order_flags),
          damtype(0, &damage_table),
          damflags(0, &damage_flags)
{
}

long long DefaultSpell::getID() const
{
    int myId = 0;

    if (getSkill()->getSkillHelp())
        myId = getSkill()->getSkillHelp()->getID();

    if (myId <= 0)
        throw Scripting::Exception(getSkill()->getName() + ": spell ID not found or zero");

    return (myId << 4) | 5;

}

void DefaultSpell::setSkill( SkillPointer skill )
{
    this->skill = skill;
    SpellManager::registrate( Pointer( this ) );
}

void DefaultSpell::unsetSkill( )
{
    SpellManager::unregistrate( Pointer( this ) );
    skill.clear( );
}

void DefaultSpell::run( Character *ch, SpellTarget::Pointer spt, int level )
{
    int sn;
    
    if (!spt)
        return;

    if (FeniaSkillActionHelper::executeSpellRun(this, ch, spt, level))
        return;
        
    sn = skill->getIndex( );

    switch (spt->type) {
    case SpellTarget::NONE:
        run( ch, spt->arg, sn, level );
        break;
    case SpellTarget::CHAR:
        run( ch, spt->victim, sn, level );
        break;
    case SpellTarget::OBJECT:
        run( ch, spt->obj, sn, level );
        break;
    case SpellTarget::ROOM:
        run( ch, spt->room, sn, level );
        break;
    default:
        break;
    }
}

bool DefaultSpell::preRun( Character *ch, SpellTargetPointer spt, int level )
{
    bool rc = true;

    if (!spt)
        return true;

    // Figure out the applicable preRunXXX method and let it veto. When no such
    // method is defined, or it returns nothing, 'rc' stays true and the cast goes on.
    FeniaSkillActionHelper::executeSpellPreRun(this, ch, spt, level, rc);
    return rc;
}

bool DefaultSpell::apply( Character *ch, SpellTargetPointer spt, int level )
{
    bool rc;                                      
    
    if (!spt)
        return false;

    if (FeniaSkillActionHelper::executeSpellApply(this, ch, spt, level, rc))
        return rc;
        
    switch (spt->type) {
    case SpellTarget::NONE:
        rc = apply( ch, spt->arg, level );
        break;
    case SpellTarget::CHAR:
        rc = apply( ch, spt->victim, level );
        break;
    case SpellTarget::OBJECT:
        rc = apply( ch, spt->obj, level );
        break;
    case SpellTarget::ROOM:
        rc = apply( ch, spt->room, level );
        break;
    default:
        rc = false;
        break;
    }

    return rc;
}

/*
 * how far can we cast
 * returns number of rooms
 */
int DefaultSpell::getMaxRange( Character *ch ) const
{
    if (!ranged)
        return 0;

    if (type == SPELL_NONE || type == SPELL_DEFENSIVE)
        return 0;

    if (position.getValue( ) == POS_STANDING)
        return 0;

    if (!target.isSet(TAR_CHAR_ROOM))
        return 0;

    int level = ch ? skill_level(**getSkill(), ch) : 1; 
        
    // max range depends on skill level, but 6 rooms is max like old acid blast 
    return URANGE(1,level / 10,6);
}

/*
 * Find a char for spell usage. Allowed syntax: vict, dir.vict, dir vict
 */
Character * 
DefaultSpell::getCharSpell( Character *ch, const DLString &argument, int *door, int *range, ostringstream &errbuf )
{
    DLString argDoor, argVict;

    if (direction_range_argument(argument, argDoor, argVict, *door)) {
        return find_char(ch, argVict.c_str(), *door, range, errbuf);
    }
    
    return get_char_room(ch, argVict);
}

/* Catalog file-key for every cast flavour line, whether it came from
 * skill-groups/*.xml or clans/*.xml -- showFlavour cannot tell them apart and one
 * key keeps identical wording from needing two entries. They are XML data, not a
 * cpp __FILE__, so they cannot use the _() macro; wrap them in a MultiMessage under
 * this key instead. A missing entry falls back to RU byte-for-byte. */
static const DLString GROUPS_L10N_FILE = "skill-groups";

/* The three lists are index-parallel: entry N of msgSelf, msgVict and msgRoom describe
 * the same gesture. Picking them independently would show the room one caster doing
 * three different things, so they travel as a triple. */
static void append_flavours( const StringList &self, const StringList &vict,
                             const StringList &room, std::vector<DefaultSpell::CastFlavour> &result )
{
    for (unsigned int i = 0; i < self.size( ); i++) {
        DefaultSpell::CastFlavour f;
        f.self = self[i];
        f.vict = i < vict.size( ) ? vict[i] : DLString::emptyString;
        f.room = i < room.size( ) ? room[i] : DLString::emptyString;
        result.push_back( f );
    }
}

/* Gesture-free flavour for NPC casters without hands (spell/handless_flavour.json).
 * Group and clan lines talk about fingers and palms, which reads absurd on a hoofed
 * or legless beast. An array of {self, vict, room} objects, one gesture each. */
struct HandlessFlavourRow {
    DLString self, vict, room;

    void fromJson( const Json::Value &value )
    {
        self = value["self"].asString( );
        vict = value["vict"].asString( );
        room = value["room"].asString( );
    }
};

static json_vector<HandlessFlavourRow> handlessFlavours;

CONFIGURABLE_LOADED(spell, handless_flavour)
{
    handlessFlavours.fromJson( value );
}

void DefaultSpell::collectFlavours( Character *ch, std::vector<CastFlavour> &result ) const
{
    for (auto g: const_cast<Skill *>(*skill)->getGroups( ).toArray( )) {
        DefaultSkillGroup *group = dynamic_cast<DefaultSkillGroup *>(skillGroupManager->find( g ));
        if (!group)
            continue;

        // The 'clan' group spans rulers, shapeshifters, shadow walkers and Shalafi
        // mages, so its own lines can only say something generic. When the caster's
        // clan carries its own gestures, they win for that group.
        if (g == group_clan && ch->getClan( )) {
            StringList self, vict, room;
            ch->getClan( )->getCastMessages( self, vict, room );
            if (!self.empty( )) {
                append_flavours( self, vict, room, result );
                continue;
            }
        }

        // Alignment-tiered flavour: an evil / neutral caster gets the group's dark
        // or neutral gestures when it defines them; good casters -- and any group
        // that leaves a tier empty -- fall back to the base (light) lines. Keeps the
        // light benediction flavour off evil/neutral clerics without touching groups
        // that define no tiers.
        if (IS_EVIL(ch) && !group->msgSelfEvil.toList( ).empty( ))
            append_flavours( group->msgSelfEvil.toList( ), group->msgVictEvil.toList( ),
                             group->msgRoomEvil.toList( ), result );
        else if (IS_NEUTRAL(ch) && !group->msgSelfNeutral.toList( ).empty( ))
            append_flavours( group->msgSelfNeutral.toList( ), group->msgVictNeutral.toList( ),
                             group->msgRoomNeutral.toList( ), result );
        else
            append_flavours( group->msgSelf.toList( ), group->msgVict.toList( ),
                             group->msgRoom.toList( ), result );
    }

    // A handless NPC swaps the whole pool for the gesture-free lines. NPCs only: a
    // player's body comes from their race and players keep the group lines. Spells
    // that had no flavour at all keep the garbled-words fallback, and an empty or
    // missing config leaves the group lines in place.
    if (result.empty( ) || !ch->is_npc( ) || IS_SET( ch->parts, PART_HANDS ))
        return;

    std::vector<CastFlavour> handless;
    for (auto &row: handlessFlavours) {
        if (row.self.empty( ))
            continue;

        CastFlavour f;
        f.self = row.self;
        f.vict = row.vict;
        f.room = row.room;
        handless.push_back( f );
    }

    if (!handless.empty( ))
        result.swap( handless );
}

void DefaultSpell::showFlavour( Character *ch, Character *victim, const CastFlavour &f ) const
{
    if (!f.self.empty( ))
        ch->pecho( MultiMessage( f.self, GROUPS_L10N_FILE ), ch );

    for (Character *rch = ch->in_room->people; rch; rch = rch->next_in_room) {
        if (rch == ch)
            continue;
        // The victim's own line always goes: a body left behind reads it.
        if (rch != victim && rider_has_line( rch, ch, victim ))
            continue;

        const DLString &msg = (rch == victim && !f.vict.empty( )) ? f.vict : f.room;
        if (msg.empty( ))
            continue;

        // Sleepers (and below) don't see the cast; resting and above do.
        rch->pecho( POS_RESTING, MultiMessage( msg, GROUPS_L10N_FILE ), ch );
    }
}

/*
 * Utter mystical words for a spell.
 */
void DefaultSpell::utter( Character *ch, Character *victim )
{
    std::vector<CastFlavour> flavours;
    collectFlavours( ch, flavours );

    // A prayer keeps its own line in the same pool as the group flavours, so a cleric
    // still names their god about as often as they show a gesture (Trello 1518).
    bool fPrayer = isPrayer( ch );
    int total = flavours.size( ) + (fPrayer ? 1 : 0);

    if (total == 0) {
        utterGarbled( ch );
        return;
    }

    int pick = number_range( 0, total - 1 );

    if (fPrayer && pick == (int)flavours.size( )) {
        utterPrayer( ch );
        return;
    }

    showFlavour( ch, victim, flavours[pick] );

    // The flavour line says nothing about which spell it is, so spell craft would lose
    // its whole payoff. Only onlookers who beat the roll get the naming line.
    if (!fPrayer)
        utterRecognized( ch );
}

void DefaultSpell::utterPrayer(Character *ch)
{
    if (ch->is_npc()) {
        ch->recho(_("%^C1 молится своим богам."), ch);
    } else if (ch->getReligion() == god_none) {
        ch->pecho(_("Ты неумело молишься, прося богов о помощи."));  
        ch->recho(_("%^C1 неумело молится, прося богов о помощи."), ch); 
    } else {
        // getNameFor(viewer) picks the god's name in the viewer's language. recho would
        // resolve it once for the caster and leak it to every onlooker, so each onlooker
        // gets their own line, with recho's filters (awake, can sense the caster).
        ReligionReference &god = ch->getReligion();
        ch->pecho(_("Ты возносишь молитву %N3."), god->getNameFor(ch).c_str());

        for (Character *rch = ch->in_room->people; rch; rch = rch->next_in_room)
            if (rch != ch && rch->position >= POS_RESTING && rch->can_sense(ch)
                && !rider_has_line(rch, ch))
                rch->pecho(_("%^C1 возносит молитву %N3."), ch, god->getNameFor(rch).c_str());
    }
}

void DefaultSpell::utterGarbled(Character *ch)
{
    Character *rch;
    DLString utterance = spell_utterance(*skill);
    MultiMessage pat = _("$c1 бормочет '$t'.");

    for (rch = ch->in_room->people; rch; rch = rch->next_in_room) {
        if (rch != ch && !rider_has_line( rch, ch )) {
            int chance = (gsn_spell_craft->getEffective( rch ) * 9) / 10;

            if (chance < number_percent( ))
                oldact( pat, ch, utterance.c_str(), rch, TO_VICT );
            else
                oldact( pat, ch, skill->getNameFor( rch ).c_str( ), rch, TO_VICT );
        }
    }
}

void DefaultSpell::utterRecognized(Character *ch)
{
    Character *rch;
    MultiMessage pat = _("$c1 бормочет '$t'.");

    for (rch = ch->in_room->people; rch; rch = rch->next_in_room) {
        if (rch == ch || rider_has_line( rch, ch ))
            continue;

        int chance = (gsn_spell_craft->getEffective( rch ) * 9) / 10;

        if (chance >= number_percent( ))
            oldact( pat, ch, skill->getNameFor( rch ).c_str( ), rch, TO_VICT );
    }
}

/**
 * Apply spell level penalties for prayers, return 'false' to prevent casting.
 */
bool DefaultSpell::canPray(Character *ch, int &slevel)
{
    if (ch->is_npc())
        return true;

    if (!skill->getSpell() || !skill->getSpell()->isCasted())
        return true;

    if (!skill->getSpell()->isPrayer(ch))
        return true;

    if (ch->getReligion() != god_none)
        return true;

    // Divine non-believers get a spell level penalty.
    int mlevel = ch->getModifyLevel();
    if (mlevel > 1) {
        int penalty = 100 - mlevel * 2;
        slevel = slevel * penalty / 100;
    }

    if (slevel <= 0) {
        ch->pecho(_("Никто из богов больше не откликнется на твои молитвы, пока ты не изберешь себе {hh1религию{x."));
        return false;
    }

    Religion *randomGod = ReligionUtils::setRandomGod(ch);
    if (randomGod)
        ch->pecho(_("Твою просьбу исполняет %N1 и советует поскорее выбрать себе {hh1религию{x."), randomGod->getNameFor(ch).c_str());

    return true;
}

/** The tail every spell level ends with: Shalafi atheist bonus, int or wis, skill level bonuses. */
static int spell_level_bonuses( Character *ch, Skill *skill, int slevel, bool prayer )
{
    if (ch->getReligion( ) == god_none && ch->getClan( ) == clan_shalafi)
        slevel += 2;

    if (prayer)
        slevel = max( 1, slevel + get_wis_app( ch ).slevel );
    else
        slevel = max( 1, slevel + get_int_app( ch ).slevel );

    return slevel + skill_level_bonus( *skill, ch );
}

int spell_level_steady( Character *ch, Skill *skill, int mlevel )
{
    if (ch->is_npc( ))
        return mlevel;

    int slevel = mlevel - class_spell_penalty( ch, mlevel );
    bool prayer = skill->getSpell( ) && skill->getSpell( )->isPrayer( ch );

    // canPray without its messages and its random god.
    if (prayer && skill->getSpell( )->isCasted( ) && ch->getReligion( ) == god_none) {
        if (mlevel > 1)
            slevel = slevel * (100 - mlevel * 2) / 100;
        if (slevel <= 0)
            return 0;
    }

    if (ch->getClan( ) == clan_shalafi)
        slevel = max( slevel, (slevel + mlevel) / 2 );

    return spell_level_bonuses( ch, skill, slevel, prayer );
}

/*
 * apply spell level modifiers
 */
int
DefaultSpell::getSpellLevel( Character *ch, SpellTarget::Pointer &target )
{
    int slevel;
    int chance;
    int mlevel = ch->getModifyLevel( );
    bool fPrayer = isPrayer(ch);
    bool masteryRefund = false;
    
    if (ch->is_npc( ))
        return mlevel;

    slevel = mlevel - class_spell_penalty( ch, mlevel );

    // Too old to be a cleric-atheist.
    if (!canPray(ch, slevel))
        return -1;

    // shalafi get half penalty
    if (ch->getClan( ) == clan_shalafi)
        slevel = max(slevel, (slevel + mlevel)/2);
        
    if (gsn_spell_craft->usable( ch )) {
        if (number_percent() < gsn_spell_craft->getEffective( ch )) {
            slevel = mlevel;
            gsn_spell_craft->improve( ch, true );
        }
        else
            gsn_spell_craft->improve( ch, false );
    }

    if (skill->hasGroup(group_maladictions)
        && (chance = gsn_improved_maladiction->getEffective( ch )))
    {
        if (number_percent( ) < chance) {
            slevel = mlevel;
            slevel += chance / 20;
            oldact(_("Твои глаза на мгновение вспыхивают {1{rбагровым{2."), ch, 0, 0, TO_CHAR );
            oldact(_("Глаза $c2 на мгновение вспыхивают {1{rбагровым{2."), ch, 0, 0, TO_ROOM );                
            gsn_improved_maladiction->improve( ch, true );
        }
        else
            gsn_improved_maladiction->improve( ch, false );
    }

    if (skill->hasGroup(group_benedictions)
        &&  (chance = gsn_improved_benediction->getEffective( ch ))) 
    {
        if (number_percent() < chance) {
            slevel = mlevel;
            slevel += chance / 20;
            oldact(_("Твои глаза на мгновение вспыхивают {1{Yзолотом{2."), ch, 0, 0, TO_CHAR );
            oldact(_("Глаза $c2 на мгновение вспыхивают {1{Yзолотом{2."), ch, 0, 0, TO_ROOM );                 
            gsn_improved_benediction->improve( ch, true );
        }
        else
            gsn_improved_benediction->improve( ch, false );
    }

    if (skill->hasGroup(group_healing) 
        || skill->hasGroup(group_curative))
    {
        chance = gsn_holy_remedy->getEffective( ch );

        if (number_percent( ) < chance) {
            slevel = mlevel;
            slevel += chance / 20;
            oldact(_("Свет на мгновение пронизывает твои ладони."), ch, 0, 0, TO_CHAR );
            oldact(_("Свет на мгновение пронизывает ладони $c2."), ch, 0, 0, TO_ROOM );
            gsn_holy_remedy->improve( ch, true );
        }
    }
    
    /*
     * Magic Concentrate, by Kind, updated by Taiphoen.
     * Applicable to ranged, offensive, casted, non-prayer spells.
     * Scales the damage of this cast, never its level: saves and riders
     * use the real level (PK balance P3).
     *   f(x) = A0 / (1 + x / B0)
     *     A0 = a / (B0 * Ln(1 + a / B0))
     *      A0 - gain at zero distance, same room
     *      x  - rooms to the target
     *      B0 - free parameter
     *      a  - max range of the spell
     */
    int maxRange = getMaxRange(ch);               
    if ( ch->isAffected(gsn_magic_concentrate) &&
         !fPrayer &&
         flags.isSet(SPELL_MAGIC) &&
         maxRange > 0 )
    {
        int a, x;
        double A0, B0, f;

        a  = max( 1, maxRange );
        x  = max( 0, target->range );
        B0 = 12;
        A0 = a / (B0 * log( 1 + a / B0 ));
        f  = A0 / (1 + x / B0);

        target->damPercent = (int) round( f * 100 );
        oldact(_("Яркая искра вспыхивает между твоих ладоней, фокусируя магический заряд."), ch, 0, 0, TO_CHAR );
        oldact(_("Яркая искра вспыхивает между ладоней $c2, фокусируя магический заряд."), ch, 0, 0, TO_ROOM );            
    }

    if (gsn_mastering_spell->usable( ch, false )) {
        if (number_percent() < gsn_mastering_spell->getEffective( ch )) {
            // Clan upgrade: a wider range, and a tenth of the mana back (below).
            if (clan_char_owns( ch, "mastering-spell+" )) {
                slevel += number_range( 1, 5 );
                masteryRefund = true;
            }
            else
                slevel += ( number_range( 1, 4 ) );

            gsn_mastering_spell->improve( ch, true );
        }
        else
            gsn_mastering_spell->improve( ch, false );
    }
    
    slevel = spell_level_bonuses( ch, *skill, slevel, fPrayer );

    // ccast charges the full cost right after this and nothing when slevel <= 0.
    if (masteryRefund && slevel > 0)
        ch->mana += skill->getMana( ch ) / 10;

    return slevel;
}

/*
 * Parse spell targets.
 * Valid combinations are:
 *
 * one of TAR_IGNORE, TAR_CREATE_OBJ, TAR_CREATE_MOB, TAR_ROOM, TAR_PEOPLE
 * TAR_CHAR_WORLD and TAR_OBJ_*
 * TAR_CHAR_SELF and TAR_OBJ_*
 * TAR_CHAR_ROOM and TAR_OBJ_*
 * TAR_OBJ_*
 * TAR_ROOM|TAR_PEOPLE and TAR_CHAR_SELF
 */

static bool is_self_name( const DLString &arg, Character *ch )
{
    if (arg.empty( ))
        return false;
    
    if (arg == "self" || arg == "я")
        return true;

    if (is_name( arg.c_str( ), ch->getNameP( '7' ).c_str( ) ))
        return true;

    if (get_char_room( ch, arg ) == ch)
        return true;

    return false;
}

SpellTarget::Pointer 
DefaultSpell::locateTargets( Character *ch, const DLString &arg, std::ostringstream &buf )
{
    char carg[MAX_STRING_LENGTH];
    Character *victim;
    SpellTarget::Pointer result( NEW );

    strcpy( carg, arg.c_str( ) );
    
    if (target.isSet(TAR_EXIT)) {
        // Find exit or extra exit visible to the character.            

        result->type = SpellTarget::EXIT;
        result->room = ch->in_room;

        if (arg.empty()) {
            buf << l(ch, "Укажи название двери или выхода, например: {yворота{x, {yвосток{x или {yю{x.");
            result->error = TARGET_ERR_EXIT_NOT_FOUND;
            return result;
        }
                         
        EXTRA_EXIT_DATA *peexit = ch->in_room->extra_exits.find(arg.c_str());

        if (peexit && ch->can_see(peexit)) {
            result->extraExit = peexit->keyword.get(LANG_EN);
            result->doorOrExtraExit = result->extraExit;
            return result;
        }

        result->argdoor = find_exit(ch, arg.c_str(), FEX_NO_INVIS | FEX_NO_EMPTY);
        if (result->argdoor < 0) {
            buf << l(ch, "Ты не видишь здесь выхода с таким названием.");
            result->error = TARGET_ERR_EXIT_NOT_FOUND;
            return result;
        }

        result->doorOrExtraExit = dirs[result->argdoor].name;
        return result;
    }

    if (target.isSet( TAR_ROOM|TAR_PEOPLE )) {
        if (arg.empty( )) {
            result->type = SpellTarget::ROOM;
            result->room = ch->in_room;
            return result;
        }
        
        if (target.isSet( TAR_CHAR_SELF )) {
            if (!is_self_name( arg, ch )) {
                buf << l(ch, "Это заклинание нельзя использовать на других.");
                result->error = TARGET_ERR_NOT_ON_OTHERS;
                return result;
            }

            result->type = SpellTarget::CHAR;
            result->victim = ch;
            return result;
        }

        // Ignore specified target for room spells, to allow for scrolls with multiple target types.
        result->type = SpellTarget::ROOM;
        result->room = ch->in_room;
        return result;
    }

    if (target.isSet( TAR_CHAR_WORLD )) {
        if (arg.empty( )) {
            buf << l(ch, "Для этого заклинания нужно указать имя персонажа в качестве цели.");
            result->error = TARGET_ERR_CAST_ON_WHOM;
            return result;
        }

        victim = get_char_world( ch, carg, FFIND_DOPPEL );

        if (victim) {
            result->type = SpellTarget::CHAR;
            result->victim = victim;
            return result;
        }
        
        SpellTarget::Pointer objresult = locateTargetObject( ch, arg, buf );
        if (objresult)
            return objresult;
        
        buf.str( "" );
        buf << l(ch, "Увы, никого с таким именем обнаружить не удается.");
        result->error = TARGET_ERR_CHAR_NOT_FOUND;
        return result;
    }
    
    if (target.isSet( TAR_CHAR_SELF )) {
        if (!arg.empty( ) && !is_self_name( arg, ch )) {
            SpellTarget::Pointer objresult = locateTargetObject( ch, arg, buf );
            if (objresult)
                return objresult;

            buf.str( "" );
            buf << l(ch, "Это заклинание нельзя использовать на других.");
            result->error = TARGET_ERR_NOT_ON_OTHERS;
            return result;
        }

        result->type = SpellTarget::CHAR;
        result->victim = ch;
        return result;
    }

    if (target.isSet( TAR_CHAR_ROOM )) {
        victim = NULL;
        result->range = 0;

        // Empty argument: defaults to your victim in battle for offensive spells, or to yourself for defensive spells.
        if (arg.empty( )) {
            if (getSpellType( ) == SPELL_OFFENSIVE) 
                victim = ch->fighting;
            else {
                victim = ch;
                result->range = -1;
            }

            if (!victim) {
                // Victim still not found, e.g. offensive spell cast outside of battle.
                buf.str( "" );
                buf << l(ch, "Нужно указать цель для заклинания.");
                result->error = TARGET_ERR_CAST_ON_WHOM;
                return result;
            }

        }
        // Non-empty argument: locate victim.
        else {
            int maxrange = getMaxRange( ch );
            
            if (maxrange > 0) {
                victim = getCharSpell( ch, arg, &result->door, &maxrange, buf );

                if (victim) {
                    if (ch->isAffected(gsn_garble ) && number_percent( ) < 10)
                        victim = ch;
                        
                    // Notrack mobs can't answer a snipe; bosses and legends
                    // (tier 1-2) are fought face to face only. Bow and
                    // throwing weapon hold the same rule in Fenia.
                    int victTier = victim->is_npc() ? victim->getNPC()->getTier() : 0;
                    if (victim->is_npc() && victim->in_room != ch->in_room
                        && (IS_SET(victim->act, ACT_NOTRACK) || (victTier > 0 && victTier <= 2)))
                    {
                        buf << fmt( ch, _("Это заклинание не подействует на %1$s на таком расстоянии."),
                                    ch->sees( victim, '4' ).c_str() );
                        result->error = TARGET_ERR_TOO_FAR;
                        return result;
                    }
                    
                    result->range = std::max( 0, getMaxRange( ch ) - maxrange );
                    result->castFar = true;

                } else if (result->door >= 0 && result->door < DIR_SOMEWHERE) {
                    // Victim not found, but a range spell was likely casted.
                    result->error = TARGET_ERR_CHAR_NOT_FOUND;
                    return result;
                }
            }
            else {
                victim = get_char_room( ch, carg );

                // "dir.victim" for a spell that has no range: say so instead of
                // the generic "no one by that name" below.
                DLString argDoor, argVict;
                int door;
                if (!victim && direction_range_argument( arg, argDoor, argVict, door )) {
                    buf.str( "" );
                    buf << l(ch, "Это заклинание нельзя направить в соседнюю местность.");
                    result->error = TARGET_ERR_TOO_FAR;
                    return result;
                }
            }
        }

        if (victim) {
            result->type = SpellTarget::CHAR;
            result->victim = victim;
            return result;
        }
        
        result->range = -1;

        SpellTarget::Pointer objresult = locateTargetObject( ch, arg, buf );
        if (objresult)
            return objresult;
            
        buf.str( "" );
        buf << l(ch, "Увы, никого с таким именем в этой местности обнаружить не удается.");
        result->error = TARGET_ERR_CAST_ON_WHOM;
        return result;
    }

    SpellTarget::Pointer objresult = locateTargetObject( ch, arg, buf );
    if (objresult && objresult->obj)
        return objresult;

    if (target.isSet( TAR_IGNORE|TAR_CREATE_OBJ )) {
        result->type = SpellTarget::NONE;
        result->arg = arg;
        return result;
    }

    if (target.isSet( TAR_CREATE_MOB )) {
        if (!arg.empty( )) {
            if (!( victim = get_char_room( ch, arg ) )) {
                buf.str("");
                buf << l(ch, "Увы, никого с таким именем перепризвать не удается.");
                result->error = TARGET_ERR_SUMMON_WHO; 
                return result;
            }

            result->type = SpellTarget::CHAR;
            result->victim = victim;
        }
        else {
            result->type = SpellTarget::NONE;
            result->arg = arg;
        }

        return result;
    }
    
    if (buf.str( ).empty( ))
        buf << l(ch, "Для этого заклинания нужно указать цель.");

    result->error = TARGET_ERR_CAST_ON_WHOM;

    if (objresult && objresult->error)
        result->error = objresult->error;

    return result;
}

SpellTarget::Pointer
DefaultSpell::locateTargetObject( Character *ch, const DLString &arg, std::ostringstream &buf )
{
    char carg[MAX_STRING_LENGTH];
    Object *obj;
    SpellTarget::Pointer null;
    SpellTarget::Pointer result( NEW );
    
    strcpy( carg, arg.c_str( ) );
    
    if (target.isSet( TAR_OBJ_INV|TAR_OBJ_EQUIP|TAR_OBJ_ROOM|TAR_OBJ_WORLD )) {
        obj = NULL;

        if (ch->is_npc( )) {
            buf << l(ch, "Ты не можешь использовать заклинания, направленные на предметы.");
            result->error = TARGET_ERR_CAST_ON_WHAT;
            return result;
        }
    
        if (arg.empty( )) {
            buf << l(ch, "Для этого заклинания нужно выбрать предмет в качестве цели.");
            result->error = TARGET_ERR_CAST_ON_WHAT;
            return result;
        }
        
        if (target.isSet(TAR_OBJ_ROOM) && target.isSet(TAR_OBJ_INV|TAR_OBJ_EQUIP))
            obj = get_obj_here(ch, carg);
        if (!obj && !target.isSet(TAR_OBJ_ROOM) && target.isSet( TAR_OBJ_EQUIP ) && target.isSet( TAR_OBJ_INV ))
            obj = get_obj_wear_carry( ch, carg, 0 );
        if (!obj && target.isSet( TAR_OBJ_EQUIP ))
            obj = get_obj_wear( ch, carg );
        if (!obj && target.isSet( TAR_OBJ_INV )) 
            obj = get_obj_carry( ch, carg );
        if (!obj && target.isSet( TAR_OBJ_ROOM )) 
            obj = get_obj_room( ch, carg );
        if (!obj && target.isSet( TAR_OBJ_WORLD ))
            obj = get_obj_world( ch, carg );
        
        if (obj) {
            result->type = SpellTarget::OBJECT;
            result->obj = obj;
            return result;
        }

        if (target.isSet(TAR_OBJ_ROOM) && target.isSet(TAR_OBJ_INV|TAR_OBJ_EQUIP))
            buf << l(ch, "Увы, нигде рядом с тобой такого предмета нет.");
        else if (target.isSet( TAR_OBJ_INV|TAR_OBJ_EQUIP ))
            buf << l(ch, "Увы, в инвентаре или экипировке такого предмета найти не удается.");
        else if (target.isSet( TAR_OBJ_ROOM ))
            buf << l(ch, "Увы, в этой местности такого предмета найти не удается.");
        else if (target.isSet( TAR_OBJ_WORLD ))
            buf << l(ch, "Увы, во всей Тэре такого предмета найти не удается.");

        result->error = TARGET_ERR_OBJ_NOT_FOUND;
        return result;
    }

    return null;
}

bool DefaultSpell::checkPosition( Character *ch ) const
{
    const Skill *theSkill = skill.getPointer();
    int pos = ch->position.getValue( );

    // No buffing in a fight. A defender keeps POS_STANDING for the whole fight
    // (set_fighting(victim, ch, false) never promotes it), so the position
    // alone lets stand-only buffs through: autobuff spells need this explicit
    // fighting check. Other stand spells keep the plain position rule.
    if (ch->fighting && pos > POS_FIGHTING && theSkill->isAutobuff( ))
        pos = POS_FIGHTING;

    if (pos < position.getValue( )) {
        // Position-appropriate refusal. The old code printed the "during combat"
        // line for EVERY too-low position, so resting/sitting/sleeping casters were
        // told they were fighting. Mirror Command::checkPosition's per-position
        // messages (naming the spell via %K1).
        switch (pos) {
            case POS_FIGHTING:
                ch->pecho(_("Заклинание '%K1' нельзя использовать во время сражения."), theSkill);
                break;
            case POS_SLEEPING:
                ch->pecho(_("Во сне заклинание '%K1' не произнести."), theSkill);
                break;
            case POS_RESTING:
            case POS_SITTING:
                ch->pecho(_("Чтобы произнести заклинание '%K1', надо встать."), theSkill);
                break;
            default:
                ch->pecho(_("Ты не в том состоянии, чтобы произнести заклинание '%K1'."), theSkill);
                break;
        }
        return false;
    }

    return true;
}

/**
 * See if this spell can be casted when ordered:
 * - charmed mobs cannot cast offensive stuff or spells marked with 'player_only'
 * - charmed players can cast everything
 */
bool DefaultSpell::properOrder(Character *ch) const
{
    if (!IS_CHARMED(ch))
        return true;

    if (order.isSet(ORDER_NEVER))
        return false;

    if (!ch->is_npc() && !order.isSet(ORDER_EXCEPT_PK))
        return true;

    if (order.isSet(ORDER_PLAYER_ONLY))
        return false;    

    if (getSpellType() == SPELL_OFFENSIVE)
        return false;

    return true;
}

bool DefaultSpell::targetIsObj() const
{
    return target.isSet(TAR_OBJ_EQUIP|TAR_OBJ_INV|TAR_OBJ_ROOM|TAR_OBJ_WORLD);
}

bool DefaultSpell::targetIsRoom() const
{
    return target.isSet(TAR_ROOM);
}

bool DefaultSpell::targetIsChar() const
{
    return target.isSet(TAR_CHAR_ROOM|TAR_CHAR_SELF|TAR_CHAR_WORLD);
}

bool DefaultSpell::targetIsRanged() const
{
    return target.isSet(TAR_CHAR_ROOM);
}

bool DefaultSpell::isPrayer( Character *caster ) const
{
    if (!isCasted( ))
        return false;

    // Shalafi clan members always use magic.
    if (caster->getClan() == clan_shalafi)
        return false;
        
    // For spells that are exclusively marked as 'magic' or 'prayer', ignore caster's class flags.
    if (flags.isSet(SPELL_MAGIC) && !flags.isSet(SPELL_PRAYER))
        return false;

    if (!flags.isSet(SPELL_MAGIC) && flags.isSet(SPELL_PRAYER))
        return true;

    // If marked as both or neither, let caster's class determine spell origin.
    return caster->getProfession( )->getFlags( caster ).isSet(PROF_DIVINE);
}

/*
 * spellbane
 * - prayers:
 *        + no reaction if casted nearby or ranged
 *        + block everything defensive targeted on you w/o damage
 *      + pass everyting offensive w/o messages
 *
 * - magical spells:
 *        + deflect everything defensive on you, with msg and small damage on pk
 *        + slightly damage pk if anything is casted nearby but not on you 
 *          or your foe, or your clanmate
 *        + throw dice to deflect offensive on you, results: 
 *          pass all, partial, partial with spellbane, none with spellbane
 *        + partially block (with serious damage on pk) all offensive directed to 
 *          the victim you or your group is fighting with, near and ranged
 *
 *  - pets of btr block all defensive casts
 *
 *  Battlerager oath (rageoath.h): the deflect chance scales with the member's rank,
 *  offensive prayers bounce off from rank 3, beneficial prayers pass only from a
 *  Rage-god priest and only a rank-dependent list, transport rolls like magic,
 *  and room spells roll per victim in baneVictim.
 */
void DefaultSpell::baneMessage( Character *ch, Character *vch ) const
{
    if (isPrayer( ch )) {
        oldact(_("Твои боги не благосклонны к $C3."), ch, 0, vch, TO_CHAR);
        oldact(_("Боги $c2 не благосклонны к тебе."), ch, 0, vch, TO_VICT);
        oldact(_("Боги $c2 не благосклонны к $C3."), ch, 0, vch, TO_NOTVICT);
    }
    else if (ch != vch) {
        oldact(_("$C1 отклоняет твое заклинание!"), ch, 0, vch, TO_CHAR);
        oldact(_("Ты отклоняешь заклинание $c2!"), ch, 0, vch, TO_VICT);
        oldact(_("$C1 отклоняет заклинание $c2!"), ch, 0, vch, TO_NOTVICT);
    }
    else {
        oldact(_("Ты отклоняешь заклинание!"), ch, 0, vch, TO_VICT);
        oldact(_("$C1 отклоняет заклинание!"), ch, 0, vch, TO_NOTVICT);
    }
}

void DefaultSpell::baneDamage( Character *ch, Character *vch, int dam ) const
{
    if (is_safe_nomessage( vch, ch ))
        return;
        
    if (is_safe_nomessage( ch, vch )) 
        return;
    
    gsn_spellbane->improve( vch, true, ch );
    damage_nocatch( vch, ch, ( dam ), gsn_spellbane, DAM_NEGATIVE, true, DAMF_MAGIC );
}

void DefaultSpell::baneAround( Character *ch, int failChance, int dam ) const
{
    if (ch->is_npc( ) && !IS_CHARMED(ch))
        return;

    // A newbie's buff near a battlerager is no challenge to him: only a newbie
    // already in a fight with him gets the aura's answer.
    bool newbie = !ch->is_npc( ) && Player::isNewbie( ch->getPC( ) );

    for (Character *rch = ch->in_room->people; rch; rch = rch->next_in_room) {
        if (newbie && ch->fighting != rch && rch->fighting != ch)
            continue;

        baneAction( ch, rch, failChance, dam );
    }
}

void DefaultSpell::baneForAssist( Character *ch, Character *vch ) const
{
    Character *fch = vch->fighting;

    for (Character *rch = vch->in_room->people; rch; rch = rch->next_in_room) {
        if (rch == vch || rch == ch)
            continue;

        if ((fch && is_same_group( fch, rch )) || rch->fighting == vch)
            baneAction( ch, rch, 100, 3 * rch->getModifyLevel( ) );
    }
}

bool DefaultSpell::baneAction( Character *ch, Character *bch, int failChance, int dam ) const
{
    if (!bch->isAffected( gsn_spellbane ))
        return false;

    if (is_safe_nomessage( bch, ch )) 
        return false;

    if ((failChance * number_percent( ) / 100) > rage_deflect( bch ))
        return false;
        
    baneMessage( ch, bch );
    baneDamage( ch, bch, dam );
    return true;
}

bool DefaultSpell::spellbane( Character *ch, Character *vch ) const
{
    // <flags>nobane</flags>: this spell goes through spellbane untouched.
    if (flags.isSet( SPELL_NOBANE ))
        return false;

    int mlevel = vch ? vch->getModifyLevel( ) : ch->getModifyLevel( );
    bool offensive = (type == SPELL_OFFENSIVE);
    bool defensive = (type == SPELL_DEFENSIVE);
    bool bannedVictim = (vch && vch->isAffected( gsn_spellbane ));
    // Being moved or reached by magic: the aura rolls whoever casts it.
    bool transport = getSkill( )->hasGroup( group_transportation );
    
    if (vch && vch->is_npc( ) && vch->master && vch->master->isAffected( gsn_spellbane )) {
        if (!offensive) {
            baneMessage( ch, vch );
            return true;
        }
    }

    if (isPrayer( ch ) && !transport) {
        if (!bannedVictim)
            return false;

        if (offensive) {
            int chance = rage_prayer_deflect( vch );
            if (chance <= 0 || number_percent( ) > chance)
                return false;

            baneMessage( ch, vch );
            rage_feed_priests( ch, vch, skill->getMana( ch ) );
            return true;
        }

        if (rage_prayer_accepted( ch, vch, getSkill( )->getName( ) ))
            return false;
        
        baneMessage( ch, vch );
        return true;
    }
    
    try {
        if (bannedVictim && defensive && !transport) {
            baneMessage( ch, vch );
            baneDamage( ch, vch, mlevel );
            return true;
        }

        if (bannedVictim) {
            int chance = rage_deflect( vch );
            int damage = offensive ? 3 * mlevel : mlevel;

            if (number_percent( ) > chance) { 
                gsn_spellbane->improve( vch, false, ch );
                return false;
            }
            
            baneMessage( ch, vch );
            // Hostile magic only: a buff the aura bounces feeds nobody, even one
            // from the transportation group (fly, mental block).
            if (offensive || (transport && !defensive))
                rage_feed_priests( ch, vch, skill->getMana( ch ) );
            baneDamage( ch, vch, damage );
            return true;
        }

        // A priest's transport past nobody's aura: prayers never stir the ones around.
        if (isPrayer( ch ))
            return false;
        
        if (!offensive) {
            baneAround( ch, 0, mlevel / 2 );
            return false;
        }

        // Offensive room spell: every victim rolls on its own in baneVictim.
        if (!vch)
            return false;
        
        baneForAssist( ch, vch );
        return false;

    } catch (const VictimDeathException &) {
        return true;
    }
}

bool DefaultSpell::baneVictim( Character *ch, Character *vch ) const
{
    return rage_area_bane( ch, vch, isPrayer( ch ), true, false, skill->getMana( ch ) );
}

bool DefaultSpell::blockedByNobuff( Character *ch, Character *victim ) const
{
    // Only beneficial (defensive) spells count as "buffs"; only a real player is
    // a "third party". PvE / hostile-mob casts are unaffected (cast-only v1).
    if (getSpellType( ) != SPELL_DEFENSIVE || !victim || ch->is_npc( ))
        return false;

    // The protected owner is the PC being targeted, or the PC master of a
    // targeted pet/charmy (Wolfram: "cast Fly on my pet").
    Character *owner = victim->is_npc( ) ? victim->master : victim;
    if (!owner || owner->is_npc( ) || !IS_SET(owner->add_comm, COMM_NOBUFF))
        return false;

    // Self / group / same-clan casts are always allowed (mirror spellbane's and
    // canGetRoomAffect's exclusions). getClan() never returns null; a clanless
    // player's clan is dispersed, so the clan test won't exempt clanless enemies.
    if (ch == owner || ch == victim || is_same_group( ch, owner ))
        return false;
    if (!ch->getClan( )->isDispersed( ) && ch->getClan( ) == owner->getClan( ))
        return false;

    return true;
}

int DefaultSpell::getBeats(Character *ch) const
{
    return skill->getBeats(ch);
}
int DefaultSpell::getMana( ) const
{
    return skill->getMana( ); 
}
int DefaultSpell::getTarget( ) const
{
    return target.getValue( );
}
int DefaultSpell::getSpellType( ) const
{
    return type.getValue( );
}
int DefaultSpell::getPosition() const
{
    return position;
}

SkillPointer DefaultSpell::getSkill( ) const
{
    return skill;
}
bool DefaultSpell::isCasted( ) const
{
    return casted.getValue( );
}

