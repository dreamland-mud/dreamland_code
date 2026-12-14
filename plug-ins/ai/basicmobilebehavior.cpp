/* $Id: basicmobilebehavior.cpp,v 1.1.2.4.4.13 2014-09-19 11:33:42 rufina Exp $
 *
 * ruffina, 2005
 */

#include <algorithm>
#include <functional>

#include "logstream.h"
#include "basicmobilebehavior.h"
#include "register-impl.h"
#include "feniamanager.h"
#include "fight_exception.h"
#include "aitrigger.h"

#include "skillreference.h"
#include "npcharacter.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "room.h"
#include "doors.h"

#include "dreamland.h"
#include "fenia_utils.h"
#include "interp.h"
#include "loadsave.h"
#include "directions.h"
#include "merc.h"
#include "fight.h"
#include "act.h"
#include "fight_extract.h"
#include "save.h"

#include "roomtraverse.h"
#include "occupations.h"
#include "../loadsave/behavior_utils.h"

#include "def.h"
#include "l10n.h"

GSN(charm_person);
GSN(attract_other);
GSN(control_undead);
GSN(summon);

/*
 * MobileMemory
 */
MobileMemory::MobileMemory( ) : XMLMapBase<XMLLongLong>( false )
{
}

void MobileMemory::remember( Character *wch )
{
    if (wch->is_npc( ))
        return;

    (*this)[wch->getPC()->getName( )] = dreamland->getCurrentTime( );
}

bool MobileMemory::forget( Character *wch )
{
    iterator i;

    if (wch->is_npc( ))
        return false;

    if (( i = find( wch->getPC()->getName( ) )) != end( )) {
        erase( i );
        return true;
    }

    return false;
}

bool MobileMemory::memorized( Character *wch )
{
    if (wch->is_npc( ))
        return false;
    else
        return find( wch->getPC()->getName( ) ) != end( );
}

void MobileMemory::poll( int diff )
{
    iterator i;
    MobileMemory fresh;
    time_t now = dreamland->getCurrentTime( );

    for (i = begin( ); i != end( ); i++)
        if (now - i->second < diff)
            fresh[i->first] = i->second;
    
    clear( );

    for (i = fresh.begin( ); i != fresh.end( ); i++)
        (*this)[i->first] = i->second;
}

/*
 * Fenia mob AI hand-over, see aitrigger.h
 */
int ai_trigger(bool fCombat, Character *mob, const char *trigName, const char *fmt, ...)
{
    if (!gprog_registered(trigName))
        return AI_UNHANDLED;

    ExtractWatch watch( mob, true );

    va_list ap;
    va_start(ap, fmt);

    int rc;

    try {
        rc = vgprog_nocatch(trigName, fmt, ap) ? 1 : 0;
        va_end(ap);
    }
    catch (const VictimDeathException &) {
        va_end(ap);
        if (fCombat)
            throw;
        return 1;
    }
    catch (const ::Exception &e) {
        va_end(ap);
        // The decision counts as taken: the handler may have yelled, moved or
        // attacked before it broke, and running the C++ body on top would do it
        // twice. The croak reaches the logs and the immortals.
        FeniaManager::getThis()->croak(0, Scripting::Register(trigName), e);
        rc = 0;
    }

    // A handler that extracted its own mob, then returned false or broke, must
    // still stop the C++ caller: it would go on reading ch->in_room.
    if (watch.gone( ))
        return 1;

    return rc;
}

/*
 * BasicMobileBehavior 
 */
bool BasicMobileBehavior::isSaved( ) const
{
    return false;
}

// Shop keepers, shop pets, rats, the Rat God and Fenia global quest mobs
// can't be charmed, summoned or picked as quest targets.
bool BasicMobileBehavior::hasDestiny( )
{
    return mob_has_occupation( ch, OCC_SHOPPER )
        || mob_index_has_pet_destiny( ch->pIndexData )
        || mob_index_has_quest_destiny( ch->pIndexData );
}

int BasicMobileBehavior::getOccupation( )
{
    int occupation = OCC_NONE;
    
    if (!ch->pIndexData->religion.empty())
        SET_BIT(occupation, 1 << OCC_ADEPT);

    return occupation;
}

Character * BasicMobileBehavior::getMaster( Character *wch )
{
    if (IS_CHARMED(wch) && wch->master != wch)
        return getMaster( wch->master );
    else
        return wch;
}

/*
 * BasicMobileBehavior - lastFought 
 */
PCharacter *BasicMobileBehavior::getLastFoughtRoom( )
{
    Character *rch;
    
    if (!hasLastFought( ))
        return NULL;

    for (rch = ch->in_room->people; rch; rch = rch->next_in_room)
        if (isLastFought( rch ))
            return rch->getPC( );
    
    return NULL;
}

PCharacter *BasicMobileBehavior::getLastFoughtWorld( )
{
    return PCharacterManager::findPlayer( lastFought );
}

bool BasicMobileBehavior::hasLastFought( ) const
{
    return !lastFought.getValue( ).empty( );
}

void BasicMobileBehavior::clearLastFought( )
{
    lastFought = "";
    lostTrack = false;
    ch->last_fought = 0;
}

bool BasicMobileBehavior::isLastFought( Character *wch )
{
    return !wch->is_npc( ) && wch->getPC()->getName( ) == lastFought.getValue( );
}

void BasicMobileBehavior::rememberFought(Character *victim)
{
    memoryFought.remember(victim);
}

void BasicMobileBehavior::setLastFought( Character *wch )
{
    if (!wch->is_npc( )) {
        ch->last_fought = wch;        
        lastFought = wch->getPC()->getName( );
        lostTrack = false;
        
        if (!IS_SET(ch->act, ACT_NOTRACK)) {
            memoryFought.remember( wch );
            remember( ch->in_room );
        }
    }
}

const DLString &BasicMobileBehavior::getLastFoughtName( ) const
{
    return lastFought.getValue( );
}

bool BasicMobileBehavior::aiMemorized( Character *wch, bool fAttacked )
{
    return fAttacked ? memoryAttacked.memorized( wch ) : memoryFought.memorized( wch );
}

void BasicMobileBehavior::aiRemember( Character *wch, bool fAttacked )
{
    if (fAttacked)
        memoryAttacked.remember( wch );
    else
        memoryFought.remember( wch );
}

bool BasicMobileBehavior::aiForget( Character *wch, bool fAttacked )
{
    return fAttacked ? memoryAttacked.forget( wch ) : memoryFought.forget( wch );
}

/*
 * The peace command stops the fight: without this the mob still remembers
 * its foe and jumps them again on the next aggression tick.
 */
void BasicMobileBehavior::pacify( )
{
    clearLastFought( );
    memoryFought.clear( );
    memoryAttacked.clear( );
}

bool BasicMobileBehavior::getLostTrack( ) const
{
    return lostTrack.getValue( );
}

void BasicMobileBehavior::setLostTrack( bool value )
{
    lostTrack = value;
}

int BasicMobileBehavior::getHomeVnum( ) const
{
    return homeVnum.getValue( );
}

bool BasicMobileBehavior::goHome( bool fAlways, bool fForce )
{
    return backHome( fAlways, fForce );
}

bool BasicMobileBehavior::isAdrenalined( ) const
{
    return ch->getLastFightDelay( ) < AI_ADRENALINE_TIME;
}


/*
 * BasicMobileBehavior - last charm delay 
 */
bool BasicMobileBehavior::isAfterCharm( ) const
{
    if (IS_CHARMED(ch))
        return true;

    if (RIDDEN( ch ))
        return true;
        
    return getLastCharmTime() + AI_CHARM_RECOVER_TIME 
                    >= dreamland->getCurrentTime( );
}

long long BasicMobileBehavior::getLastCharmTime() const
{
    return lastCharmTime.getValue();
}

void BasicMobileBehavior::setLastCharmTime()
{
    lastCharmTime = dreamland->getCurrentTime( );
}

void BasicMobileBehavior::unsetLastCharmTime()
{
    lastCharmTime = 0;
}

/* A pet that leaves its owner (abandoned, released, owner gone) stays out of
 * the mob AI for a while, as if just uncharmed. Only the owner's pet: a charmie
 * whose charm breaks must turn on its charmer at once. */
void BasicMobileBehavior::stopfol( Character *master )
{
    if (master && !master->is_npc( ) && master->getPC( )->pet == ch)
        setLastCharmTime( );
}

/*
 * BasicMobileBehavior - returning to home position 
 */
void BasicMobileBehavior::remember( Room *room )
{
    if (homeVnum == 0)
        homeVnum = room->vnum;
}

// A mob with no way home: fAlways extracts it, otherwise it stays put.
static bool lost_home( NPCharacter *ch, bool fAlways )
{
    if (!fAlways)
        return false;

    oldact(_("$c1 ищет свой дом."), ch, 0, 0, TO_ROOM );
    extract_char( ch );
    return true;
}

// Mobs already reported with a missing home room: one log line per mob,
// not one per pulse. Not saved, a plugin reload starts it over.
static set<long long> wrongHomeLogged;

// fForce: the Fenia mob AI gave up a chase (evade) and carries the mob home
// past the no-recall and wimpy gates and the onRecallAI transport guards.
bool BasicMobileBehavior::backHome( bool fAlways, bool fForce )
{
    Room *home;
    int myHomeVnum = homeVnum != 0 ? homeVnum.getValue() : ch->reset_room;

    if (myHomeVnum == 0)
        return lost_home( ch, fAlways );
    
    home = get_room_instance( myHomeVnum, ch->in_room );

    if (!home) {
        if (wrongHomeLogged.insert( ch->getID( ) ).second)
            LogStream::sendError( ) << "Mob " << ch->pIndexData->vnum << " from " << ch->in_room->vnum << ": wrong home " << myHomeVnum << endl;
        return false;
    }
    
    // A sentinel can remember a room it was pushed into as home: forget it
    // and head for the reset room, or it settles in the wrong room for good.
    if (home == ch->in_room && !fForce && IS_SET(ch->act, ACT_SENTINEL)
        && homeVnum != 0 && homeVnum.getValue() != ch->reset_room && ch->reset_room != 0)
    {
        homeVnum = 0;
        home = get_room_instance( ch->reset_room, ch->in_room );
        if (!home)
            return false;
    }

    if (home == ch->in_room) {
        // A forced trip home is an evade: settle back in place even when
        // the chase never left the lair.
        if (fForce) {
            ch->position = ch->default_pos;
            homeVnum = 0;
            unsetLastCharmTime();
        }
        return false;
    }

    // Wimpy mobs are not in a hurry to get back.
    if (!fForce && IS_SET(ch->act, ACT_WIMPY) && ch->getLastFightDelay() <= Date::SECOND_IN_HOUR)
        return false;

    // Check if standing in the adjacent room and can just walk back there.
    int door = door_between_rooms(ch->in_room, home);
    if (door >= 0) {
        // See if it's safe to go back for a wimpy mob.
        if (!fForce && IS_SET(ch->act, ACT_WIMPY)) {
            interpret_cmd(ch, "scan", "");
            if (findMemoryFoughtRoom(home)) 
                return false;
        }

        EXIT_DATA *pexit = ch->in_room->exit[door];
        if (pexit && IS_SET(pexit->exit_info, EX_CLOSED) && !IS_SET(pexit->exit_info, EX_LOCKED))
            open_door_extra( ch, door, pexit );

        interpret_cmd(ch, dirs[door].name, "");
        if (ch->extracted)
            return true;
        if (ch->in_room == home) {
            ch->position = ch->default_pos;
            homeVnum = 0;
            unsetLastCharmTime();
            return false;
        }
    }

    // No-recall only forbids praying home, not walking one room back.
    if (!fForce && IS_SET(ch->in_room->room_flags, ROOM_NO_RECALL))
        return lost_home( ch, fAlways );

    // The walk branch above goes through Walkment and therefore obeys web,
    // entangle and the rest; this branch used to be a raw teleport that asked
    // nobody. Hand it to Fenia so it runs the same transportation guards every
    // other kind of travel runs, and can be retuned without a rebuild. With no
    // handler registered gprog returns false and the old behaviour stands.
    if (fForce || !gprog("onRecallAI", "CR", ch, home))
        transfer_char( ch, 0, home,
                       _("%1$^C1 молит Богов о возвращении."),
                       MultiMessage( ),
                       _("%1$^C1 появляется из дымки.") );

    // A handler is free to give up on a mob that has nowhere to return to.
    if (ch->extracted)
        return true;

    // Refused: keep homeVnum so the mob tries again once it is free.
    if (ch->in_room != home)
        return false;

    ch->position = ch->default_pos;
    homeVnum = 0;
    unsetLastCharmTime();
    return false;
}

/** Find everyone we fought with recently in a given room. */
bool BasicMobileBehavior::findMemoryFoughtRoom(Room *room)
{
    for (Character *rch = room->people; rch; rch = rch->next_in_room)
        if (memoryFought.memorized(rch))
            return true;
    return false;
}

bool BasicMobileBehavior::isHomesick( ) 
{
    if (ch->position <= POS_SLEEPING)
        return false;
        
    if (ch->zone == 0)
        return false;

    if (ch->in_room->areaIndex() == ch->zone) {
        // Mob in home zone and allowed to wander around.
        if (!IS_SET(ch->act, ACT_SENTINEL))
            return false;

        // Sentinel mob in home zone, still in its native room.
        if (ch->reset_room == ch->in_room->vnum)
            return false;
    }

    if (ch->switchedFrom)
        return false;
    
    if (ch->fighting || hasLastFought( ))
        return false;

    if (IS_CHARMED(ch) || RIDDEN(ch))        
        return false;

    if (IS_ROOM_AFFECTED(ch->in_room, AFF_ROOM_CURSE))
        return false;

    // Prevent cursed mobs from recalling, but ignore 'native' curse set in mob index data.
    // TODO: this check won't work anymore after race affects revamp
    if (ch->affected.findAllWithBits(&affect_flags, AFF_CURSE).size() > 0)
        return false;

    return true;
}

/*-------------------------------------------------------------------------
 * BasicMobileBehavior - triggers 
 *------------------------------------------------------------------------*/
bool BasicMobileBehavior::area( )
{
    memoryFought.poll( 60 * 60 * 24 ); // one day to remember (one day to forget...)
    memoryAttacked.poll( 60 * 10 );

    if (isHomesick( ) && backHome( true ))
        return true;

    return checkLastFoughtHiding();
}

bool BasicMobileBehavior::checkLastFoughtHiding()
{
    PCharacter *pch;

    if (!hasLastFought())
        return false;

    DLString savedLastFought = lastFought;

    // Check if something else, other than last fought, is preventing them from going home.
    lastFought.clear();
    if (!isHomesick()) {
        lastFought = savedLastFought;
        return false;
    }

    lastFought = savedLastFought;
    if (!(pch = getLastFoughtWorld()))
        return false;
    
    if (!pch->in_room || pch->in_room->area != ch->in_room->area)
        return false;

    if (!IS_SET(pch->in_room->room_flags, ROOM_LAW) || !IS_SET(pch->in_room->room_flags, ROOM_SAFE))
        return false;

    // Complain and go home if victim is hiding in a safe law room.

    DLString moan = fmt(NULL, _("%1$^C1, подл%1$Gое|ый|ая трус%1$Gло||иха, я еще до тебя доберусь!"), pch);
    yell_panic(pch, ch, moan.c_str(), moan.c_str(), "lastFoughtHiding"); // always sees the victim

    backHome(true);
    clearLastFought();

    return true;
}

bool BasicMobileBehavior::spell( Character *caster, int sn, bool before ) 
{ 
    // successfull charm person
    if (sn == gsn_charm_person || sn == gsn_attract_other || sn == gsn_control_undead) {
        if (caster->is_npc( ))
            return false;

        if (before) {
            beforeSpell = !(IS_CHARMED(ch));
            return false;
        }
        
        if (!beforeSpell || !IS_CHARMED(ch))
            return false;

        setLastCharmTime();
        remember( ch->in_room );

        return false;
    }

    // successfull summon
    if (sn == gsn_summon) {
        if (before) {
            beforeSpell = ch->in_room->vnum;
            return false;
        }
        
        if (beforeSpell != ch->in_room->vnum) 
            remember( get_room_instance( beforeSpell, ch->in_room ) );

        return false;
    }

    return false;
}

bool BasicMobileBehavior::kill( Character *victim )
{
    if (memoryFought.memorized( victim )) 
        interpret_raw( ch, "say", "Возмездие совершено! Наконец!");

    return false;
}

bool BasicMobileBehavior::extractNotify( Character *wch, bool fTotal, bool fCount )
{
    if (ch == wch)
        return true;

    // quit
    if (fTotal && !fCount) { 
        if (isLastFought( wch )) {
            clearLastFought( );
                
            if (isHomesick( ))
                backHome( false );
        }

        return true;
    }
   
    // delete, remort or death
    if (fCount || !fTotal) { 
        bool changed = false;

        if (isLastFought( wch )) {
            clearLastFought( );
            changed = true;
        }

        if (memoryFought.forget( wch )) 
            changed = true;

        if (changed)
            if (memoryFought.empty( ) && isHomesick( ))
                backHome( false ); 

        return true;
    }
    
    return true;
}

bool BasicMobileBehavior::canCancel( Character *caster )
{
    return !caster->is_npc( )
            && IS_CHARMED(ch)
            && ch->master == caster;
}


/*-------------------------------------------------------------------------
 * BasicMobileBehavior - experience bonuses  
 *------------------------------------------------------------------------*/
/*
 * count all mobiles around us that took part in the bloody mess
 */
void BasicMobileBehavior::findEnemiesRoom( Room *room, int klevel, list<NPCharacter *> &enemies, list<PCharacter *> &group )
{
    for (Character *rch = room->people; rch; rch = rch->next_in_room) {
        BasicMobileBehavior::Pointer bhv;

        if (!rch->is_npc( ) || !rch->getNPC( )->behavior)
            continue;
        if (!( bhv = rch->getNPC( )->behavior.getDynamicPointer<BasicMobileBehavior>( ) ))
            continue;
        if (klevel - rch->getModifyLevel( ) > 10 * max( 1 , klevel / 30 ))
            continue;

        for (list<PCharacter *>::iterator g = group.begin( ); g != group.end( ); g++)
            if (bhv->memoryAttacked.memorized( *g )) {
                enemies.push_back( rch->getNPC( ) );
                break;
            }
    }
}

struct BasicMobileBehavior::FindAllEnemiesComplete {
    typedef NodesEntry<RoomTraverseTraits> MyNodesEntry;
    FindAllEnemiesComplete( Room *s, int d, int k, list<NPCharacter *> &e, list<PCharacter *> &g )
                             : startRoom( s ), depth( d ), klevel( k ), enemies( e ), group( g )
    { 
    }
    inline bool operator () ( const MyNodesEntry *const head, bool last ) 
    {
        if (head->node != startRoom)
            BasicMobileBehavior::findEnemiesRoom( head->node, klevel, enemies, group );

        if (head->generation < depth && !last)
            return false;

        return true;
    }
    
    Room *startRoom;
    int depth;
    int klevel;
    list<NPCharacter *> &enemies;
    list<PCharacter *> &group;
};

struct DoorFunc {
    DoorFunc( ) { }
    bool operator () ( Room *const room, EXIT_DATA *exit ) const { return true; }
};

struct ExtraExitFunc {
    ExtraExitFunc( ) { }
    bool operator () ( Room *const room, EXTRA_EXIT_DATA *eexit ) const { return false; }
};

struct PortalFunc {
    PortalFunc( ) { }
    bool operator () ( Room *const room, Object *portal ) const { return false; }
};

typedef RoomRoadsIterator<DoorFunc, ExtraExitFunc, PortalFunc> MyHookIterator;

int BasicMobileBehavior::getExpBonus( Character *killer )
{
    DoorFunc df; ExtraExitFunc eef; PortalFunc pf;
    MyHookIterator iter( df, eef, pf );
    list<NPCharacter *> enemies;
    list<PCharacter *> group;
    int bonus = 0;
    int klevel = 0;

    for (Character *rch = killer->in_room->people; rch; rch = rch->next_in_room)
        if (!rch->is_npc( ) && is_same_group( rch, killer )) {
            group.push_back( rch->getPC( ) );
            klevel += rch->getModifyLevel( );
        }

    klevel /= group.size( );
    FindAllEnemiesComplete complete( killer->in_room, 4, klevel, enemies, group );

    room_traverse<MyHookIterator, FindAllEnemiesComplete>( 
            killer->in_room, iter, complete, 10000 );
    
    findEnemiesRoom( killer->in_room, klevel, enemies, group );
    
    for (list<NPCharacter *>::iterator e = enemies.begin( ); e != enemies.end( ); e++) 
        bonus += number_range( 1, (*e)->getModifyLevel( ) - klevel + 30 );
   
    if (group.size( ) > 2)
        bonus -= bonus / 4 * group.size( );

    return max( 0, bonus );
}

BasicMobileBehavior::BasicMobileBehavior( ) 
                        : lostTrack( false )
{
}


BasicMobileBehavior::~BasicMobileBehavior( ) 
{
}

/*
 * BasicMobileDestiny
 */
bool BasicMobileDestiny::isSaved( ) const
{
    return true;
}

bool BasicMobileDestiny::hasDestiny( )
{
    return true;
}

/*
 * SavedCreature
 */
void SavedCreature::save( )
{
    save_creature( ch );
    saved = true;
    // Recharmed where it waited: drop the uncharmed copy from the room file,
    // or the boot loads both.
    save_mobs( ch->in_room );
}

bool SavedCreature::extract( bool fCount )
{
    if (saved) {
        unsave_creature( ch );
        saved = false;
    }

    return MobileBehavior::extract( fCount );
}

void SavedCreature::stopfol( Character *master )
{
    if (saved) {
        unsave_creature( ch );
        saved = false;
    }

    BasicMobileDestiny::stopfol( master );
}

