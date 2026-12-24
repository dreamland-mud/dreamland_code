/* $Id$
 *
 * ruffina, 2004
 */
#include "exitsmovement.h"
#include "terrains.h"
#include "directions.h"
#include "movetypes.h"
#include "move_utils.h"
#include "doors.h"
#include "hidetrackshook.h"
#include "loadsave.h"

#include "feniamanager.h"
#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "skillreference.h"
#include "affect.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "room.h"
#include "core/object.h"
#include "wearlocation.h"

#include "char_body.h"
#include "affectflags.h"
#include "itemflags.h"
#include "act.h"
#include "merc.h"
#include "dreamland.h"
#include "damage_impl.h"
#include "immunity.h"
#include "damageflags.h"
#include "fight_exception.h"

#include "def.h"
#include "l10n.h"

GSN(confuse);
WEARLOC(none);

ExitsMovement::ExitsMovement( Character *ch, int movetype )
                   : Walkment( ch )
{
    init( );
    this->movetype = movetype;
}

void ExitsMovement::init( )
{
    pexit = NULL;
    peexit = NULL;
    exit_info = 0;
    door = -1;
    fArrival = false;
    fDrownSwim = false;
}

ExitsMovement::ExitsMovement( Character *ch, int door, int movetype )
                   : Walkment( ch )
{
    init( );
    this->door = door;
    this->movetype = movetype;
    
    if (door < DIR_SOMEWHERE) {
        pexit = ch->in_room->exit[door];

        if (pexit)
            exit_info = pexit->exit_info;
    }
}

ExitsMovement::ExitsMovement( Character *ch, EXTRA_EXIT_DATA *peexit, int movetype )
                   : Walkment( ch )
{
    init( );
    this->movetype = movetype;
    this->door = DIR_SOMEWHERE;
    this->peexit = peexit;
    exit_info = peexit->exit_info;
}

static DLString rprog_exit_location(Room *room, Character *wch, Room *to_room, int door)
{
    FENIA_STR_CALL(room, "ExitLocation", "CRi", wch, to_room, door);
    FENIA_STR_CALL(to_room, "EntryLocation", "CRi", wch, room, door);
    return "";
}

bool ExitsMovement::findTargetRoom( )
{
    if (door < 0 || door > DIR_SOMEWHERE)
        return false;

    if (!pexit && !peexit) {
        ch->pecho( _("Извини, но ты не можешь туда идти.") );
        return false;
    }
    
    randomizeExits( ); 

    if (pexit)
        to_room = pexit->u1.to_room;
    else
        to_room = peexit->u1.to_room;
    
    if(to_room) {
        DLString rc = rprog_exit_location(from_room, ch, to_room, door);
        int targetVnum = (rc.empty( ) || !rc.isNumber( ) ? 0 : rc.toInt( ));

        if (targetVnum != 0) {
            to_room = get_room_instance(targetVnum, from_room);
        }
    }

    if (!to_room) { /* sanity check, will be re-checked in checkVisibility */
        ch->pecho( _("Жаль, но ты не можешь туда идти.") );
        return false;
    }

    return true;
}
    

void ExitsMovement::randomizeExits( )
{
    int count = 0;

    if (!IS_ROOM_AFFECTED(from_room, AFF_ROOM_RANDOMIZER)
        && !ch->isAffected( gsn_confuse ))
        return;
    
    for (int d = 0; d < DIR_SOMEWHERE; d++) {
        EXIT_DATA *pe;

        if (!( pe = from_room->exit[d] ))
            continue;

        if (!ch->can_see( pe ))
            continue;
        
        if (number_range( 0, count++ ) == 0) {
            pexit = pe;
            door = d;
        }
    }
    
    for (auto &pee: from_room->extra_exits) {
        if (!ch->can_see( pee ))
            continue;

        if (number_range( 0, count++ ) == 0) {
            peexit = pee;
            door = DIR_SOMEWHERE;
        }
    }

    if (door == DIR_SOMEWHERE)
        pexit = NULL;
    else
        peexit = NULL;

    // The checks that follow judge the exit actually taken.
    if (pexit)
        exit_info = pexit->exit_info;
    else if (peexit)
        exit_info = peexit->exit_info;
}


bool ExitsMovement::canMove( Character *wch )
{
    return Walkment::canMove( wch )
           && checkExitFlags( wch );
}

int ExitsMovement::getDoorStatus(Character *wch)
{
    if (!IS_SET(exit_info, EX_CLOSED))
        return RC_MOVE_OK;
        
    if (wch->get_trust( ) >= ANGEL)
        return RC_MOVE_PASS_ALWAYS;

    if (wch->is_mirror( ))
        return RC_MOVE_PASS_ALWAYS;
            
    if (IS_GHOST( wch )) 
        if (!IS_SET(to_room->room_flags, ROOM_MANSION) 
            || IS_SET(from_room->room_flags, ROOM_MANSION))
        return RC_MOVE_PASS_ALWAYS;

    if (IS_AFFECTED(wch, AFF_PASS_DOOR)) {
        if (IS_SET(exit_info, EX_NOPASS))
            return RC_MOVE_PASS_NEVER;
        else
            return RC_MOVE_PASS_POSSIBLE;
    }

    if (IS_SET(exit_info, EX_LOCKED))
        return RC_MOVE_PASS_NEEDED;
    else
        return RC_MOVE_CLOSED;
}

bool ExitsMovement::runnerHasKey( ) const
{
    return movetype == MOVETYPE_RUNNING && pexit
           && IS_SET(pexit->exit_info, EX_LOCKED)
           && pexit->key > 0 && get_key_carry( ch, pexit->key );
}

bool ExitsMovement::checkClosedDoor( Character *wch )
{
    rc = getDoorStatus(wch);

    if (rc == RC_MOVE_OK || rc == RC_MOVE_PASS_ALWAYS)
        return true;

    if (rc == RC_MOVE_PASS_NEVER) {
        msgSelfRoom( wch,
                     "There is no seeping through %4$N4.",
                     "Через %4$N4 невозможно пройти насквозь.",
                     "Крізь %4$N4 неможливо пройти наскрізь.",
                     "%2$^C1 bumps headfirst into %4$N4.",
                     "%2$^C1 стукается лбом о %4$N4.",
                     "%2$^C1 стукається лобом об %4$N4." );
        return false;
    }

    // Attempt to open closed door when running, unlocking it first if
    // the runner carries the key.
    if (runnerHasKey( ))
    {
        unlock_door(ch, door);
        rc = RC_MOVE_OK;
        exit_info = pexit->exit_info;
        return true;
    }

    if (movetype == MOVETYPE_RUNNING && pexit && !IS_SET(pexit->exit_info, EX_LOCKED)) 
    {
        open_door(ch, door);
        rc = RC_MOVE_OK;
        exit_info = pexit->exit_info;
        return true;
    } 

    if (rc == RC_MOVE_PASS_POSSIBLE)
        return true;

    msgSelfParty( wch,
                    "It's closed here, try typing {y{hcopen %4$N1{x.",
                    "Тут закрыто, попробуй написать {y{hcоткрыть %4$N1{x.",
                    "Тут зачинено, спробуй написати {y{hcвідкрити %4$N1{x.",
                    "It's closed here, try typing {y{hcopen %4$N1{x.",
                    "Тут закрыто, попробуй написать {y{hcоткрыть %4$N1{x.",
                    "Тут зачинено, спробуй написати {y{hcвідкрити %4$N1{x." );
    return false;
}

bool ExitsMovement::checkVisibility( Character *wch )
{
    if ((pexit && !wch->can_see( pexit ))
        || (peexit && !wch->can_see( peexit )))
    {
        msgSelfParty( wch,
                      "Sorry, but you can't go there.",
                      "Жаль, но ты не можешь туда идти.",
                      "Шкода, але ти не можеш туди йти.",
                      "Sorry, but %2$C1 can't go there.",
                      "Жаль, но %2$C1 не может туда идти.",
                      "Шкода, але %2$C1 не може туди йти.");
        return false;
    }

    return Walkment::checkVisibility( wch );
}

// Return 'true' if wch can't enter an extra exit with this EN keyword
static bool rprog_cant_walk( Room *room, Character *wch, const char *eename )
{
    FENIA_CALL(room, "CantWalk", "Cs", wch, eename);
    return false;
}

bool ExitsMovement::checkExitFlags( Character *wch )
{
    if (peexit && rprog_cant_walk( from_room, wch, peexit->keyword.get(LANG_EN).c_str() ))
        return false;

    if (MOUNTED(wch))
        return true;

    // For extra exits, check size of the walker and their horse.
    if (peexit) {
        int total_size = wch->getSize( );
        
        if (rider) 
            total_size += rider->getSize( ) / 2;
        
        if (total_size > peexit->max_size_pass) {
            msgSelfParty( wch,
                        "To do that, you'd need to be a touch smaller.",
                        "Чтобы это сделать, надо быть чуточку поменьше размером.",
                        "Щоб це зробити, треба бути трохи меншим.",
                        "You and %2$C5 should be a touch smaller.",
                        "Вам с %2$C5 стоит быть чуточку поменьше размером.",
                        "Вам із %2$C5 варто бути трохи меншими." );
            return false;
        }
    }

    // All other flags are applicable to both extra and normal exits.

    bool flying = is_flying( wch );

    if (IS_SET(exit_info, EX_NOFLY) && flying) {
        msgSelfParty( wch,
                      "You can't fly through there.",
                      "Ты не сможешь туда пролететь.",
                      "Ти не зможеш туди пролетіти.",
                      "%2$^C1 can't fly through there.",
                      "%2$^C1 не может туда пролететь.",
                      "%2$^C1 не може туди пролетіти." );
        return false;
    }

    if (IS_SET(exit_info, EX_NOWALK) && !flying) {
        msgSelfParty( wch,
                      "You can't get through there.",
                      "Ты не сможешь туда пройти.",
                      "Ти не зможеш туди пройти.",
                      "%2$^C1 can't get through there.",
                      "%2$^C1 не сможет туда пройти.",
                      "%2$^C1 не зможе туди пройти." );
        return false;
    }

    if (IS_SET(exit_info, EX_SWIM_ONLY) && !partySwims && canRiskDrowning( wch )) {
        if (!confirmDrowning( wch )) {
            rc = RC_MOVE_EXPLAINED;
            return false;
        }

        fDrownSwim = true;
        return true;
    }

    if (IS_SET(exit_info, EX_SWIM_ONLY) && !partySwims) {
        msgSelfParty( wch,
                      "To get {hh2128underwater{x you need gills or a scuba set.",
                      "Чтобы попасть {hh2128под воду{x, нужны жабры или акваланг.",
                      "Щоб потрапити {hh2128під воду{x, потрібні зябра або акваланг.",
                      "%2$^C3 needs gills or a scuba set to get {hh2128underwater{x.",
                      "%2$^C3 нужны жабры или акваланг, чтобы попасть {hh2128под воду{x.",
                      "%2$^C3 потрібні зябра або акваланг, щоб потрапити {hh2128під воду{x." );
        return false;
    }

    return true;
}

bool ExitsMovement::tryMove( Character *wch )
{
    return Walkment::tryMove( wch )
           && applyPassDoor( wch );
}

bool ExitsMovement::applyPassDoor( Character *wch )
{
    int doorLevel, chance;
    int delta, minRange, maxRange;
    
    if (!IS_AFFECTED(wch, AFF_PASS_DOOR))
        return true;

    if (!IS_SET(exit_info, EX_CLOSED))
        return true;

    doorLevel = (peexit ? peexit->level : pexit->level);

    delta = 10;
    minRange = doorLevel - delta;
    maxRange = doorLevel + delta;
    chance = (getPassDoorLevel( wch ) - minRange) * 100 / (maxRange - minRange);
    chance = URANGE( 25 / max( 1, ch->getModifyLevel( ) / 20), 
                     chance, 
                     95 );

    if (number_percent( ) < chance) {
        msgSelf( wch, "You seep through %4$N4.",
                      "Ты просачиваешься сквозь %4$N4.",
                      "Ти просочуєшся крізь %4$N4." );
        wch->setWait( 2 );
        return true;        
    }
    
    rc = RC_MOVE_PASS_FAILED;
    wch->setWait( 4 );
    msgSelfRoom( wch,
                 "Your attempt to seep through %4$N4 fails -- try again.",
                 "Твоя попытка просочиться сквозь %4$N4 не удалась, попробуй еще раз.",
                 "Твоя спроба просочитися крізь %4$N4 не вдалася, спробуй ще раз.",
                 "%2$^C1 bumps headfirst into %4$N4.",
                 "%2$^C1 стукается лбом о %4$N4.",
                 "%2$^C1 стукається лобом об %4$N4." );
    return false;
}

int ExitsMovement::getPassDoorLevel( Character *wch )
{
    int eqLevel = -1, castLevel = -1;

    if (wch->getRace( )->getAff( ).isSet( AFF_PASS_DOOR ))
        return wch->getModifyLevel( ) * 11 / 10; 

    for (auto &paf: wch->affected.findAllWithBits(&affect_flags, AFF_PASS_DOOR))
        castLevel = max( castLevel, (int)paf->level );

    for (Object *obj = wch->carrying; obj; obj = obj->next_content)
        if (obj->wear_loc->givesAffects()) {
            if (obj->affected.findAllWithBits(&affect_flags, AFF_PASS_DOOR).size() > 0)
                eqLevel = max( eqLevel, obj->level );

            if (obj->pIndexData->affected.findAllWithBits(&affect_flags, AFF_PASS_DOOR).size() > 0)
                eqLevel = max( eqLevel, obj->level );
        }

    return max( 0, max( eqLevel, castLevel ) );
}

int ExitsMovement::getMoveCost( Character *wch )
{
    int move;
    
    move = terrains[from_room->getSectorType()].move
            + terrains[to_room->getSectorType()].move;

    move /= 2;  /* i.e. the average */

    /* conditional effects */
    if (is_flying( wch ) || IS_AFFECTED(wch, AFF_HASTE))
        move /= 2;

    if (IS_AFFECTED(wch, AFF_SLOW))
        move *= 2;
    
    return move;
}

void ExitsMovement::setWaitstate( )
{
    int waittime = 0;
    
    waittime += movetypes[movetype].wait;
    waittime += terrains[from_room->getSectorType()].wait;

    // The deep-water verdict's wait for a step that paid its toll (a swim
    // stroke over salt water). Flee pays no toll and waits none.
    if (waterWait > 0 && waterRoom == to_room && movetype != MOVETYPE_FLEE)
        waittime += waterWait * dreamland->getPulseViolence( );

    if (fDrownSwim)
        swimUnderwater( waittime );
    // Diving without gills is slow: about three drowning ticks per room.
    else if (fDrownConfirmed || (to_room->getSectorType( ) == SECT_UNDERWATER
                                 && !ch->is_npc( ) && !partySwims)) {
        waittime += 12 * dreamland->getPulsePerSecond( );

        // The lag is silent otherwise, and players keep hammering the next move.
        if (!ch->is_immortal( ))
            ch->pecho( lmsg( viewerLang( ch ),
                "Without gills you swim slowly underwater: you can move on in about twelve seconds.",
                "Без жабр под водой ты плывешь медленно: двинуться дальше сможешь секунд через двенадцать.",
                "Без зябер під водою ти пливеш повільно: рушити далі зможеш секунд за дванадцять." ) );
    }

    ch->setWait( waittime );
}

/*
 * A long swim through a flooded passage: 5 to 10 drowning ticks depending on
 * dexterity, dealt at once on arrival, plus the time it took.
 */
void ExitsMovement::swimUnderwater( int &waittime )
{
    int ticks = URANGE( 5, 10 - (ch->getCurrStat( STAT_DEX ) - 15) / 2, 10 );

    waittime += ticks * 4 * dreamland->getPulsePerSecond( );

    if (ch->is_immortal( ))
        return;

    int dam = max( 1, (int)ch->max_hit / 30 ) * ticks;

    switch (immune_check( ch, DAM_DROWNING )) {
    case RESIST_IMMUNE:
        return;
    case RESIST_VULNERABLE:
        dam *= 2;
        break;
    }

    ch->pecho( lmsg( viewerLang( ch ),
        "You swim a long way underwater, {Rchoking{x for air! Catching your breath will take %d seconds.",
        "Ты долго плывешь под водой, {Rзадыхаясь{x от недостатка воздуха! Отдышаться получится секунд через %d.",
        "Ти довго пливеш під водою, {Rзадихаючись{x від нестачі повітря! Віддихатися вийде секунд за %d." ),
        ticks * 4 );

    try {
        RawDamage( ch, ch, DAM_DROWNING, dam, "drowning" ).hit( true );
    } catch (const VictimDeathException &) {
    }
}

// TODO all movement messages should be multi-lingual based on the looker lang config
// EN arrival direction phrase. RU/UA bake the preposition into dirs[] (leave =
// accusative "на север", enter = genitive "с севера"); the EN direction_word is
// the bare caseless name, so the arrival "from ..." phrase is spelled out here.
static const char * en_arrive_from(int door)
{
    switch (door) {
    case DIR_NORTH: return "from the north";
    case DIR_EAST:  return "from the east";
    case DIR_SOUTH: return "from the south";
    case DIR_WEST:  return "from the west";
    case DIR_UP:    return "from above";
    case DIR_DOWN:  return "from below";
    }
    return "";
}

// An area string may already end in a full stop; the frame below appends its
// own one (and a ", riding on ..." clause before it), so drop the builder's.
static void strip_final_dot( DLString &s )
{
    if (!s.empty( ) && s.at( s.size( ) - 1 ) == '.')
        s.erase( s.size( ) - 1 );
}

void ExitsMovement::msgOnMove( Character *wch, bool fLeaving )
{
    ostringstream bufRu, bufEn, bufUa;

    // Tell msgEcho which half of the move it is echoing: the departure lines
    // go to the source room, the arrival lines to the target room.
    fArrival = !fLeaving;

    if (MOUNTED(wch))
        return;

    if (wch->is_mirror( ))
        return;

    if (ch->invis_level >= LEVEL_HERO || wch->invis_level >= LEVEL_HERO)
        return;
    
    if (peexit) {
        // Builder-authored line for the traveller alone. Sent raw: it is a
        // finished sentence, not the subject+verb frame assembled below, so it
        // gets neither the riding clause nor the trailing full stop.
        const auto &s = fLeaving ? peexit->msgLeaveSelf : peexit->msgEntrySelf;
        if (!s.emptyValues( ))
            msgSelf( wch, s.getForLang(LANG_EN).c_str( ),
                          s.getForLang(LANG_RU).c_str( ),
                          s.getForLang(LANG_UA).c_str( ) );

        const auto &m = fLeaving ? peexit->msgLeaveRoom : peexit->msgEntryRoom;
        DLString ru = m.get(LANG_RU);
        DLString en = m.get(LANG_EN);
        DLString ua = m.get(LANG_UA);
        if (en.empty()) en = ru;
        if (ua.empty()) ua = ru;
        strip_final_dot( ru );
        strip_final_dot( en );
        strip_final_dot( ua );
        bufRu << ru;
        bufEn << en;
        bufUa << ua;
    }
    else {
        int mt = adjustMoveVerb( wch, adjustMovetype( wch ) );

        // A harbour hull has no boat object: this step's Fenia verdict names
        // it (Walkment::askWaterVerdict). Chosen before the sneak check, a
        // hull is seen like a swimmer. Flee keeps its own words.
        int hull = 0;
        if (wch == ch && waterVerdict == WATER_PASS && waterRoom == to_room
                && movetype != MOVETYPE_FLEE && !IS_GHOST( wch ))
        {
            if (waterMeans == "boat" || waterMeans == "passenger-boat")
                hull = 1;
            else if (waterMeans == "ship" || waterMeans == "passenger-ship")
                hull = 2;
        }

        if (hull)
            mt = MOVETYPE_SAILING;

        if (IS_AFFECTED(wch, AFF_SNEAK | AFF_CAMOUFLAGE) && movetypes[mt].sneak)
            return;

        // Under water everyone swims: no trotting bears down there. Text
        // only, after the sneak check above, so sneakers stay silent; a ghost,
        // a fleeing and a crawling mover keep their own words.
        bool underwater = from_room->getSectorType( ) == SECT_UNDERWATER
                          || to_room->getSectorType( ) == SECT_UNDERWATER;
        if (underwater && !IS_GHOST( wch )
            && mt != MOVETYPE_FLEE && movetype != MOVETYPE_CRAWL)
            mt = MOVETYPE_SWIMMING;

        const movetype_t &mv = movetypes[mt];
        int revdoor = dirs[door].rev;

        // The verb keeps its %1$G gender code so it (and the %1$^C1 name)
        // resolves per viewer -- correct even when the actor is invisible to
        // some onlookers.
        bufRu << "%1$^C1 "
              << (fLeaving ? mv.leave : mv.enter)
              << " "
              << (fLeaving ? dirs[door].leave : dirs[revdoor].enter);

        bufEn << "%1$^C1 "
              << (fLeaving ? mv.leave_en : mv.enter_en)
              << " "
              << (fLeaving ? direction_word(LANG_EN, door, DIR_CASE_TO)
                           : en_arrive_from(revdoor));

        bufUa << "%1$^C1 "
              << (fLeaving ? mv.leave_ua : mv.enter_ua)
              << " "
              << (fLeaving ? direction_word(LANG_UA, door, DIR_CASE_TO)
                           : direction_word(LANG_UA, revdoor, DIR_CASE_FROM));

        if ((mt == MOVETYPE_SWIMMING || mt == MOVETYPE_WATER_WALK) && boat && !underwater) {
            int ncase = 0;
            DLString partRu, partEn, partUa;
            DLString prepRu, prepEn, prepUa;

            switch (boat->value1()) {
            case POS_RESTING:  partRu = "лежа"; partEn = "lying";    partUa = "лежачи"; break;
            case POS_SITTING:  partRu = "сидя"; partEn = "sitting";  partUa = "сидячи"; break;
            case POS_STANDING: partRu = "стоя"; partEn = "standing"; partUa = "стоячи"; break;
            }

            switch (boat->value2()) {
            case PUT_IN:     prepRu = "в";      prepEn = "in";     prepUa = "в";          ncase = 6; break;
            case PUT_ON:     prepRu = "на";     prepEn = "on";     prepUa = "на";         ncase = 6; break;
            case PUT_AT:     prepRu = "у";      prepEn = "by";     prepUa = "біля";       ncase = 2; break;
            case PUT_INSIDE: prepRu = "внутри"; prepEn = "inside"; prepUa = "всередині";  ncase = 2; break;
            }

            // %5$O is the boat: msgEcho passes it as the 5th vararg. The case
            // digit only bites in RU/UA; %O renders the name in the viewer's
            // own language either way, so all three read naturally.
            if (!prepRu.empty( )) {
                if (!partRu.empty( )) {
                    bufRu << ", " << partRu;
                    bufEn << ", " << partEn;
                    bufUa << ", " << partUa;
                }

                bufRu << " " << prepRu << " %5$O" << ncase;
                bufEn << " " << prepEn << " %5$O" << ncase;
                bufUa << " " << prepUa << " %5$O" << ncase;
            }
        }

        if (hull == 1) {
            bufRu << " на лодке";
            bufEn << " in a boat";
            bufUa << " на човні";
        }
        else if (hull == 2) {
            bufRu << " на корабле";
            bufEn << " aboard a ship";
            bufUa << " на кораблі";
        }
    }
    
    if (RIDDEN(wch)) {
        bufRu << ", верхом на %2$C6";
        bufEn << ", riding on %2$C6";
        bufUa << ", верхи на %2$C6";
    }

    bufRu << ".";
    bufEn << ".";
    bufUa << ".";

    msgRoomNoParty( wch, bufEn.str( ).c_str( ), bufRu.str( ).c_str( ), bufUa.str( ).c_str( ) );
}            

/** A mob born with legs that has none now (cut off): it crawls, a snake slinks. */
static bool lost_legs( Character *wch )
{
    return wch->is_npc( )
        && IS_SET(wch->getNPC( )->pIndexData->parts, PART_LEGS)
        && !Char::hasLegs(wch);
}

int ExitsMovement::adjustMovetype( Character *wch )
{
    if (IS_GHOST( wch ))
        return MOVETYPE_FLYING;

    if (from_room->getSectorType() == SECT_WATER_NOSWIM || to_room->getSectorType() == SECT_WATER_NOSWIM) {
        // partyFlies and boat describe how the PARTY gets across: for a pet
        // they are the master's (see Walkment::Walkment). That is right for
        // deciding whether the crossing is possible, but wrong for describing
        // this character -- a swimming pet was announced as flying because its
        // owner flew. Prefer wch's own means of travel, and only fall back to
        // the party's boat when it has none of its own.
        if (is_flying( wch ))
            return MOVETYPE_FLYING;

        if (!boat && (IS_AFFECTED( wch, AFF_SWIM )
                      || wch->getRace( )->getAff( ).isSet( AFF_SWIM )))
            return MOVETYPE_SWIMMING;

        if (partyFlies)
            return MOVETYPE_FLYING;

        if (boat)
            return boat->value0();
    }
    
    switch (movetype) {
    case MOVETYPE_WALK:
    case MOVETYPE_RUNNING:
    case MOVETYPE_FLEE:
        if (is_flying( wch ))
            return MOVETYPE_FLYING;
        else if (Char::hasHooves(wch))
            return MOVETYPE_RIDING;
        else if (!Char::hasLegs(wch))
            return lost_legs(wch) ? MOVETYPE_CRAWLING : MOVETYPE_SLINK;
        break;
    }

    return movetype;
}

/*
 * Mob reform movement verbs (plan §3.6a, decisions 30, 37, 47, 50): swap the
 * message row for a text-only row that shares the base row's mechanics.
 * Hooves on a mob that walks on its own: galloping on four, clattering on
 * two, fixing "a horse rides in". Plain walking and slinking take the body's
 * verb (form, or the race <moveverb>). Running, fleeing, flying, swimming
 * and an actual rider keep their own words. NPCs only, players keep theirs.
 */
int ExitsMovement::adjustMoveVerb( Character *wch, int mt )
{
    if (!wch->is_npc( ))
        return mt;

    MOB_INDEX_DATA *pIndex = wch->getNPC( )->pIndexData;
    DLString verb;

    if (mt == MOVETYPE_RIDING && movetype != MOVETYPE_RIDING) {
        if (IS_SET(wch->parts, PART_FOUR_HOOVES))
            verb = "galloping";
        else if (IS_SET(wch->parts, PART_TWO_HOOVES))
            verb = "clattering";
    }
    else if (mt == MOVETYPE_WALK || mt == MOVETYPE_SLINK)
        verb = pIndex->moveverb;

    int row = movetype_text_lookup( verb.c_str( ) );
    if (row < 0)
        return mt;

    // A verb only replaces the row it was written for: a trotting cat that
    // lost its legs slinks, it does not trot.
    if (movetypes[row].danger != movetypes[mt].danger || movetypes[row].wait != movetypes[mt].wait)
        return mt;

    return row;
}

int ExitsMovement::moveOneFollower( Character *wch, Character *fch )
{
    oldact(_("Ты следуешь за $C5."), fch, 0, wch, TO_CHAR );

    int frc;
    if (peexit)
        frc = ExitsMovement( fch, peexit, movetype ).Movement::move( );
    else
        frc = ExitsMovement( fch, door, movetype ).Movement::move( );

    // Door refusals are ExitsMovement-private codes; Walkment only knows "closed".
    if (frc == RC_MOVE_PASS_NEEDED || frc == RC_MOVE_PASS_NEVER)
        frc = RC_MOVE_CLOSED;
    return frc;
}

void ExitsMovement::place( Character *wch )
{
    Walkment::place( wch );

    if (hides_tracks_step( wch ))
        return;

    if (peexit)
        from_room->history.record( wch, peexit );
    else
        from_room->history.record( wch, door );
}

void ExitsMovement::msgEcho( Character *victim, Character *wch, const char *msg )
{
    if (!canHear( victim, wch ))
        return;

    // The line is echoed to 'victim', so the exit name follows that reader,
    // not the mover and not LANG_DEFAULT.
    lang_t lang = viewerLang( victim );
    const char *doorName;

    if (peexit) {
        // The two sides of an extra exit are named separately, and builders
        // spell each one for the case its own sentence needs: short_desc_from
        // for the departure line, short_desc_to for the arrival line. Feeding
        // 'from' to the target room named the wrong object in the wrong case,
        // e.g. a bookcase announced as arriving through a secret door.
        const DLString &wanted = fArrival ? peexit->short_desc_to.getForLang(lang)
                                          : peexit->short_desc_from.getForLang(lang);
        const DLString &other  = fArrival ? peexit->short_desc_from.getForLang(lang)
                                          : peexit->short_desc_to.getForLang(lang);
        doorName = wanted.empty( ) ? other.c_str( ) : wanted.c_str( );
    }
    else {
        doorName = direction_doorname(pexit, lang);
    }

    victim->pecho( msg,
                   (RIDDEN(wch) ? wch->mount : wch),
                   (MOUNTED(wch) ? wch->mount : wch),
                   wch,
                   doorName,
                   boat );
}

