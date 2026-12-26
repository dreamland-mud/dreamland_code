/* $Id$
 *
 * ruffina, 2004
 */
#include "movement.h"
#include "jumpmovement.h"
#include "movetypes.h"
#include "move_utils.h"
#include "autotrackhook.h"

#include "feniamanager.h"
#include "fenia_utils.h"
#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "areaquestutils.h"
#include "core/behavior/behavior_utils.h"
#include "affecthandler.h"
#include "skillmanager.h"
#include "skill.h"
#include "npcharacter.h"
#include "pcharacter.h"
#include "room.h"
#include "core/object.h"
#include "affect.h"

#include "../loadsave/behavior_utils.h"
#include "interp.h"
#include "fight_position.h"
#include "fight_exception.h"
#include "loadsave.h"
#include "instances.h"
#include "multimessage.h"
#include "merc.h"

#include "def.h"
#include "l10n.h"
#include "lang.h"

Movement::Movement( Character *ch ) 
{
    this->ch = ch;
    this->horse = MOUNTED(ch);
    this->rider = RIDDEN(ch);
    this->from_room = ch->in_room;
    this->to_room = NULL;
    this->movetype = MOVETYPE_WALK;
    this->doLook = true;
}

// Fired on the destination room while the walker is still next door, BEFORE the
// step commits -- unlike Greet/Dive, which fire on or after arrival. A room
// behavior or a Fenia onEntryNear on the room index may warn the walker of what
// lies ahead and, by returning true, VETO the step: the walker stays put and the
// move is silently abandoned (the handler owns any message). Default -- no
// handler -- is a no-op and the move proceeds. Used for impending doom: a
// character who can sense a death tile balks at its threshold instead of walking
// in blind (deathtrap behavior, gated on perception). movetype tells a flee from
// a deliberate step, but a transfer or recall reports the same "normal" as a walk
// and cannot be told apart here.
static bool rprog_entrynear( Character *wch, Room *to_room, const char *movetype )
{
    if (!to_room)
        return false;

    if (behavior_trigger( to_room, "EntryNear", "RCs", to_room, wch, movetype ))
        return true;

    FENIA_CALL( to_room, "EntryNear", "Cs", wch, movetype );
    return false;
}

int Movement::move( )
{
    rc = RC_MOVE_UNDEF;
    
    if (moveRecursive( ))
        rc = RC_MOVE_OK;
    else if (rc == RC_MOVE_UNDEF)
        rc = RC_MOVE_FAIL;

    return rc;
}

bool Movement::moveRecursive( )
{
    if (!canLeave( ch ) || (ch->mount && !canLeave( ch->mount )))
        return false;

    if (!findTargetRoom( ))
        return false;

    // A sealed private copy lets a mortal out only by death, quit or the
    // script that unseals it. Every kind of move ends up here. A Movement
    // object holds no actor field of its own: jumps (transfer, recall, gate,
    // summon) carry it, a step's actor is the walker.
    JumpMovement *jump = dynamic_cast<JumpMovement *>( this );
    Character *actor = jump ? jump->getActor( ) : ch;
    // A mount carries its rider: the rider is held by the same seal.
    Character *held = 0;
    if (instance_seals( ch, actor, from_room, to_room ))
        held = ch;
    else if (ch->mount && instance_seals( ch->mount, actor, from_room, to_room ))
        held = ch->mount;

    if (held) {
        held->pecho( MultiMessage(
            "There is no way back from here, only forward.",
            "Отсюда нет пути назад, только вперед.",
            "Звідси немає шляху назад, тільки вперед." ) );
        return false;
    }

    // Threshold hook: the destination room may warn the walker and veto the step
    // (impending doom). Walker is still in from_room here; a veto leaves them put.
    if (rprog_entrynear( ch, to_room, movetypes[movetype].name ))
        return false;

    // A handler that relocated or killed the walker (rather than just warning)
    // must not fall through into the move -- mirrors the post-move guard below.
    if (ch->in_room != from_room)
        return false;

    if (!moveAtomic( ))
        return false;

    callProgs( ch );
    if (ch->in_room != to_room)
        return false;
        
    callProgs( ch->mount );
    moveFollowers( ch );
    moveFollowers( ch->mount );
    callProgsFinish( ch );
    callProgsFinish( ch->mount );

    return true;
}

bool Movement::canLeave( Character *wch )
{
    return true;
}

static int get_area_help_id(AreaIndexData *area)
{
    DLString aname(area->getName());
    aname.colourstrip();

    for (auto &help: area->helps) {
        if (is_name(aname.c_str(), help->getAllKeywordsString().c_str())) {
            if (help->getID() > 0 && help->getLevel() < LEVEL_IMMORTAL)
                return help->getID();
        }
    }

    return -1;
}

AutotrackHook autotrack_hook = 0;

void Movement::place( Character *wch )
{
    Room *old_room = wch->in_room;
    msgOnMove( wch, true );
    
    if (wch->fighting)
        stop_fighting( wch, true );

    char_from_room( wch );
    char_to_room( wch, to_room );

    // Area index, not Area: a private copy of a zone is still that zone.
    if (old_room->areaIndex() != to_room->areaIndex()
            && IS_AWAKE( wch ) 
            && !IS_SET(to_room->areaIndex()->area_flag, AREA_HIDDEN)
            && !eyes_blinded( wch )
            && !eyes_darkened( wch ))
    {
        int helpId = get_area_help_id(to_room->areaIndex());
        DLString zoneName = to_room->areaIndex()->getName(viewerLang(wch), '1');
        if (helpId >= 0)
            wch->pecho(_("Ты попадаешь в зону '{c{hh%d%s{x'.\r\n"), helpId, zoneName.c_str());
        else
            wch->pecho(_("Ты попадаешь в зону '{c{hh%s{x'.\r\n"), zoneName.c_str());
    }
 
    if (doLook)
        interpret_raw( wch, "look", "move" );

    msgOnMove( wch, false );

    // The look runs scripts: one may have taken the walker elsewhere.
    if (doLook && autotrack_hook && wch->in_room == to_room)
        autotrack_hook( wch );
}

static void rafprog_leave( Room *room, Character *ch )
{
    for (auto &paf: room->affected.findAllWithHandler())
        if (paf->type->getAffect())
            paf->type->getAffect()->onLeave(SpellTarget::Pointer(NEW, room), paf, ch);
}

static void rafprog_entry( Room *room, Character *ch, const char *movetype, int danger )
{
    for (auto &paf: room->affected.findAllWithHandler())
        if (paf->type->getAffect())
            paf->type->getAffect( )->onEntry(SpellTarget::Pointer(NEW, room), paf, ch, movetype, danger);
}

static void rprog_leave(Room *from_room, Character *walker, Room *to_room, const char *movetype)
{
    FENIA_VOID_CALL( from_room, "Leave", "CRs", walker, to_room, movetype );
}

static bool mprog_greet( Character *rch, Character *walker )
{
    // A quest giver that cannot see the walker (dark room, invisibility) must not
    // start or advance a quest: the step handlers stay silent for an unseen
    // walker, so the quest would begin with no dialogue at all.
    if (rch->is_npc( ) && rch->can_see( walker ))
        aquest_trigger(rch, walker, "Greet", "CC", rch, walker);

    if (behavior_trigger(rch, "Greet", "CC", rch, walker))
        return true;

    FENIA_CALL( rch, "Greet", "C", walker );
    FENIA_NDX_CALL( rch->getNPC( ), "Greet", "CC", rch, walker );
    BEHAVIOR_VOID_CALL( rch->getNPC( ), greet, walker );
    return false;
}

static bool oprog_greet( Object *obj, Character *walker )
{
    aquest_trigger(obj, walker, "Greet", "OC", obj, walker);
    FENIA_CALL( obj, "Greet", "C", walker );
    FENIA_NDX_CALL( obj, "Greet", "OC", obj, walker );
    BEHAVIOR_VOID_CALL( obj, greet, walker );
    return false;
}

static bool oprog_entry( Object *obj )
{    
    FENIA_CALL( obj, "Entry", "" );
    FENIA_NDX_CALL( obj, "Entry", "O", obj );
    BEHAVIOR_VOID_CALL( obj, entry );
    return false;
}

void Movement::callProgs( Character *wch )
{
    Character *fch, *fch_next;
    Object *obj;

    if (!wch)
        return;
    
    try {
        rafprog_leave( from_room, wch );
        rprog_leave( from_room, wch, to_room, movetypes[movetype].name );

        // Players who do not see the walker come in (samurai zanshin): the
        // filter keeps the global trigger off the common path.
        bool unseenEntry = gprog_registered( "onUnseenEntry" );

        for (fch = to_room->people; fch!=0; fch = fch_next) {
            fch_next = fch->next_in_room;

            /* greet progs for items carried by people in room */
            for ( obj = fch->carrying; obj != 0; obj = obj->next_content )
                    oprog_greet( obj, wch );

            /* greet programs for people */
            if (IS_AWAKE(fch)) {
                mprog_greet( fch, wch );

                if (unseenEntry && !fch->is_npc( ) && fch != wch
                        && fch->in_room == to_room && wch->in_room == to_room
                        && !fch->can_see( wch ))
                {
                    // A kill must reach the VictimDeathException catch below,
                    // like a greet attack does; anything else is a script bug.
                    try {
                        gprog_nocatch( "onUnseenEntry", "CCs", fch, wch, movetypes[movetype].name );
                    } catch (const VictimDeathException &) {
                        throw;
                    } catch (const ::Exception &e) {
                        FeniaManager::getThis( )->croak( 0, Scripting::Register( "onUnseenEntry" ), e );
                    }
                }
            }
        }

        /* entry programs for items */
        for (obj = wch->carrying; obj; obj=obj->next_content)
            oprog_entry( obj );

    } catch (const VictimDeathException &ex) {
        // ignore
    }
}

static void rprog_greet( Room *to_room, Character *ch, Room *from_room, const char *movetype )
{
    aquest_trigger(to_room, ch, "Greet", "CRs", ch, from_room, movetype );
    FENIA_VOID_CALL( to_room, "Greet", "CRs", ch, from_room, movetype );
}

static void mprog_leave( Character *ch, Room *from_room, Room *to_room, const char *movetype )
{
    for (Character *rch = from_room->people; rch; rch = rch->next_in_room) {
        FENIA_VOID_CALL( rch, "Leave", "CRs", ch, to_room, movetype );
        FENIA_NDX_VOID_CALL( rch->getNPC( ), "Leave", "CCRs", rch, ch, to_room, movetype );
    }
}

static void afprog_entry( Character *ch )
{
    for (auto &paf: ch->affected.findAllWithHandler())
        if (paf->type->getAffect())
            paf->type->getAffect( )->onEntry(SpellTarget::Pointer(NEW, ch), paf);
}

bool rprog_dive(Character *wch, int danger)
{
    Room *room = wch->in_room;

    if (behavior_trigger(room, "Dive", "RCi", room, wch, danger))
        return true;

    FENIA_CALL( room, "Dive", "Ci", wch, danger );
    return false;
}

static bool mprog_entry( Character *walker )
{
    FENIA_CALL( walker, "Entry", "" );
    FENIA_NDX_CALL( walker->getNPC( ), "Entry", "C", walker );
    BEHAVIOR_VOID_CALL( walker->getNPC( ), entry );
    return false;
}

void Movement::callProgsFinish( Character *wch )
{
    Object *obj, *obj_next;
    
    if (!wch)
        return;

    try {
        mprog_leave( wch, from_room, to_room, movetypes[movetype].name );

        for (obj = to_room->contents; obj; obj = obj_next) {
            obj_next = obj->next_content;
            oprog_greet( obj, wch );
        }

        mprog_entry( wch );
        rprog_greet( to_room, wch, from_room, movetypes[movetype].name );
        rafprog_entry( to_room, wch, movetypes[movetype].name, movetypes[movetype].danger );
        afprog_entry( wch );
        rprog_dive( wch, movetypes[movetype].danger );

    } catch (const VictimDeathException &ex) {
        // ignore
    }
}

void Movement::msgSelfParty( Character *wch, const char *msgSelf, const char *msgParty )
{
    msgEcho( wch, wch, msgSelf );

    if (wch->mount == ch)
        msgEcho( wch->mount, wch->mount, msgParty );
}

void Movement::msgSelfParty( Character *wch, const char *sEn, const char *sRu, const char *sUa,
                                             const char *pEn, const char *pRu, const char *pUa )
{
    msgEcho( wch, wch, lmsg( viewerLang( wch ), sEn, sRu, sUa ) );

    if (wch->mount == ch)
        msgEcho( wch->mount, wch->mount, lmsg( viewerLang( wch->mount ), pEn, pRu, pUa ) );
}

void Movement::msgSelfRoom( Character *wch, const char *msgSelf, const char *msgOther )
{
    msgEcho( wch, wch, msgSelf );
    msgRoom( wch, msgOther );
}

// Trilingual self+room: the mover reads the self line in their own language and
// every other watcher reads the room line in theirs (viewerLang), so a movement
// message no longer leaks Russian to an English or Ukrainian client.
void Movement::msgSelfRoom( Character *wch, const char *sEn, const char *sRu, const char *sUa,
                                            const char *oEn, const char *oRu, const char *oUa )
{
    msgEcho( wch, wch, lmsg( viewerLang( wch ), sEn, sRu, sUa ) );

    for (Character *rch = wch->in_room->people; rch; rch = rch->next_in_room)
        if (rch != wch)
            msgEcho( rch, wch, lmsg( viewerLang( rch ), oEn, oRu, oUa ) );
}

void Movement::msgRoomNoParty( Character *wch, const char *msgRoom )
{
    for (Character *rch = wch->in_room->people; rch; rch = rch->next_in_room)
        if (rch != wch && rch != wch->mount)
            msgEcho( rch, wch, msgRoom );
}

void Movement::msgRoomNoParty( Character *wch, const char *msgRoomSingle, const char *msgRoomMounted )
{
    for (Character *rch = wch->in_room->people; rch; rch = rch->next_in_room)
        if (rch != wch && rch != wch->mount) {
            if (ch->mount) {
                if (ch->mount == wch)
                    msgEcho( rch, wch, msgRoomMounted );
            }
            else
                msgEcho( rch, wch, msgRoomSingle );
        }
}

void Movement::msgRoomNoParty( Character *wch, const char *en, const char *ru, const char *ua )
{
    for (Character *rch = wch->in_room->people; rch; rch = rch->next_in_room)
        if (rch != wch && rch != wch->mount)
            msgEcho( rch, wch, lmsg( viewerLang( rch ), en, ru, ua ) );
}

void Movement::msgRoomNoParty( Character *wch, const char *sEn, const char *sRu, const char *sUa,
                                               const char *mEn, const char *mRu, const char *mUa )
{
    for (Character *rch = wch->in_room->people; rch; rch = rch->next_in_room)
        if (rch != wch && rch != wch->mount) {
            if (ch->mount) {
                if (ch->mount == wch)
                    msgEcho( rch, wch, lmsg( viewerLang( rch ), mEn, mRu, mUa ) );
            }
            else
                msgEcho( rch, wch, lmsg( viewerLang( rch ), sEn, sRu, sUa ) );
        }
}

void Movement::msgRoom( Character *wch, const char *msg )
{
    for (Character *rch = wch->in_room->people; rch; rch = rch->next_in_room)
        if (rch != wch)
            msgEcho( rch, wch, msg );
}

void Movement::msgSelfMaster( Character *wch, const char *msgSelf, const char *msgMaster )
{
    msgEcho( wch, wch, msgSelf );

    if (IS_CHARMED(wch))
        msgEcho( wch->master, wch, msgMaster );
}

void Movement::msgSelfMaster( Character *wch, const char *sEn, const char *sRu, const char *sUa,
                                              const char *mEn, const char *mRu, const char *mUa )
{
    msgEcho( wch, wch, lmsg( viewerLang( wch ), sEn, sRu, sUa ) );

    if (IS_CHARMED(wch))
        msgEcho( wch->master, wch, lmsg( viewerLang( wch->master ), mEn, mRu, mUa ) );
}

void Movement::msgSelf( Character *wch, const char *msgSelf )
{
    msgEcho( wch, wch, msgSelf );
}

void Movement::msgSelf( Character *wch, const char *en, const char *ru, const char *ua )
{
    msgEcho( wch, wch, lmsg( viewerLang( wch ), en, ru, ua ) );
}

bool Movement::canHear( Character *victim, Character *wch )
{
    if (!IS_AWAKE(victim))
        return false;

    return victim->can_sense( wch );
}

void Movement::msgEcho( Character *victim, Character *wch, const char *msg )
{
    if (canHear( victim, wch ))
        victim->pecho( msg, 
                       (RIDDEN(wch) ? wch->mount : wch),
                       (MOUNTED(wch) ? wch->mount : wch),
                       wch );
}

bool Movement::canOrderHorse( )
{
    if (IS_CHARMED(horse)) 
        return !horse->master || horse->master == ch;
    else
        return horse->is_npc( );
}

