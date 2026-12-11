/* $Id$
 *
 * ruffina, 2004
 */
#include <map>

#include "walkment.h"
#include "movetypes.h"
#include "move_utils.h"
#include "terrains.h"

#include "feniamanager.h"
#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "skillreference.h"
#include "npcharacter.h"
#include "pcharacter.h"
#include "room.h"
#include "roomutils.h"
#include "object.h"

#include "stats_apply.h"
#include "occupations.h"
#include "act.h"
#include "loadsave.h"
#include "interp.h"
#include "follow_utils.h"
#include "merc.h"
#include "dreamland.h"

#include "def.h"
#include "l10n.h"

GSN(cavalry);
GSN(web);
GSN(entangle);
GSN(camouflage_move);

Walkment::Walkment( Character *ch )
            : Movement( ch )
{
    silence = false;
    leftBehind = 0;
    fDrownConfirmed = false;
    waterVerdict = WATER_UNASKED;
    waterRoom = 0;
    waterToll = 0;
    waterFloor = 0;
    waterWait = 0;

    Character *whoHasBoat;

    // For a rider, their horse needs to swim.
    if (horse)
        whoHasBoat = horse;
    // For a pet we assume they travel together in master's boat.
    else if (ch->master && !ch->master->is_npc() && ch->master->getPC()->pet == ch)
        whoHasBoat = ch->master;
    else
        whoHasBoat = ch;

    partyFlies = water_flies(whoHasBoat);
    partySwims = water_swims(whoHasBoat);
    boat = boat_object_find(whoHasBoat);
}

bool Walkment::moveAtomic( )
{
    if (horse) {
        if (!canControlHorse( ))
            return false;

        visualize( horse );
        visualize( ch );

        if (!canMove( horse ) || !canMove( ch ))
            return false;
        
        if (!tryMove( horse ) || !tryMove( ch ))
            return false;

        place( horse );
        place( ch );
    }
    else if (rider) {
        visualize( rider );
        visualize( ch );

        if (!canMove( ch ) || !canMove( rider ))
            return false;

        if (!tryMove( ch ) || !tryMove( rider ))
            return false;

        place( ch );
        place( rider );
    }
    else {
        visualize( ch );

        if (!canMove( ch ))
            return false;

        if (!tryMove( ch ))
            return false;
        
        place( ch );
    }
    
    setWaitstate( );
    return true;
}

bool Walkment::canLeaveMaster( Character *wch )
{
    if (!IS_CHARMED(wch))
        return true;
    
    if (wch->master == 0)
        return true;
    
    if (from_room != wch->master->in_room)
        return true;
    
    if (wch->master == wch->mount)
        return true;
    
    msgSelfParty( wch, 
                  "What? And leave your master?",
                  "Что? И покинуть своего хозяина?",
                  "Що? І покинути свого господаря?",
                  "%^C1 won't leave the master.",
                  "%^C1 не может покинуть своего хозяина.",
                  "%^C1 не може покинути свого господаря." );
    return false;
}

void Walkment::setWaitstate( )
{
}

static bool rprog_cant_move( Character *ch, Room *to_room, const char *movetype )
{
    FENIA_CALL(ch->in_room, "CantMove", "CRs", ch, to_room, movetype );
    return false;
}

static bool mprog_cant_move( Character *ch, Room *to_room, const char *movetype )
{
    FENIA_CALL( ch, "CantMove", "Rs", to_room, movetype );
    FENIA_NDX_CALL( ch->getNPC( ), "CantMove", "CRs", ch, to_room, movetype );
    return false;
}

static bool mprog_cant_leave( Character *ch )
{
    for (Character *rch = ch->in_room->people; rch; rch = rch->next_in_room)
        if (rch != ch) {
            FENIA_CALL( rch, "CantLeave", "C", ch );
            FENIA_NDX_CALL( rch->getNPC( ), "CantLeave", "CC", rch, ch );
        }
    
    return false;
}

bool Walkment::autoDismount( Character *wch ) 
{
    bool rc;
    
    if (wch == ch)
        return false;
    if (!MOUNTED(wch))
        return false;
    if (wch->mount == wch->master)
        return false;

    silence = true;
    rc = canLeaveMaster( wch );
    silence = false;

    if (rc)
        return false;

    interpret_raw( wch, "dismount" );
    horse = MOUNTED(ch);
    rider = RIDDEN(ch);
    return true;
}

bool Walkment::canLeave( Character *wch )
{
    if (autoDismount( wch ))
        return true;

    return canLeaveMaster( wch )
            && checkPosition( wch )
            && !mprog_cant_leave( wch )
            && checkTrap( wch );
}

bool Walkment::canMove( Character *wch )
{
    return checkVisibility( wch )
            && checkCyclicRooms( wch )
            && !mprog_cant_move( wch, to_room, movetypes[movetype].name )
            && !rprog_cant_move( wch, to_room, movetypes[movetype].name )
            && checkLawzone( wch )
            && checkClosedDoor( wch )
            && checkRoomCapacity( wch )
            && checkGuild( wch )
            && checkSafe( wch )
            && checkAir( wch )
            && checkWater( wch );
}

bool Walkment::checkPosition( Character *wch )
{
    if (horse) {
        if (wch == horse)
            return checkPositionHorse( );
    }
    else if (rider) {
        if (wch == rider)
            return checkPositionRider( );
    }
    else {
        return checkPositionWalkman( );
    }

    return true;
}


bool Walkment::checkPositionHorse( )
{
    if (horse->fighting) {
        msgSelf( ch, "You must dismount first.", "Ты долж%1$Gно|ен|на сперва спешиться.", "Ти мусиш спершу спішитися." ); 
        return false;
    }

    if (horse->position <= POS_RESTING) {
        msgSelfParty( horse,
                      "You have to be standing to move!",
                      "Исходное положение для передвижения -- стоя!",
                      "Щоб рушити, треба спершу стати на ноги!",
                      "%2$^C1 must stand up first.",
                      "%2$^C1 долж%2$Gно|ен|на сначала встать.",
                      "%2$^C1 має спершу встати." );
        return false;
    }

    return true;
}

bool Walkment::checkPositionRider( )
{
    if (rider->fighting) {
        msgSelfMaster( ch, 
                       "Your rider is fighting! Throw them off first.",
                       "Твой седок сражается! Сбрось его для начала.",
                       "Твій вершник б'ється! Скинь його спершу.",
                       "The rider of %1$C2 is fighting -- order it to throw them off!",
                       "Седок %1$C2 сражается, прикажи его сбросить!",
                       "Вершник %1$C2 б'ється, накажи його скинути!" );
        return false;
    }

    return true;
}

bool Walkment::checkPositionWalkman( )
{
    if (ch->fighting) {
        rc = RC_MOVE_FIGHTING;
        msgSelf( ch, "Where to? You're fighting!", "Куда? Ты же сражаешься!", "Куди? Ти ж б'єшся!" );
        return false;
    }
    
    if (ch->position < POS_STANDING) {
        rc = RC_MOVE_RESTING;
        msgSelf( ch, "You must be standing to walk!", "Исходное положение для ходьбы -- стоя!", "Щоб іти, треба стояти!" );
        return false;
    }

    return true;
}

void Walkment::visualize( Character *wch )
{
    if (!IS_AFFECTED(wch, AFF_SNEAK)) {
        strip_hide_and_fade(wch);
    }

    if (IS_AFFECTED( wch, AFF_CAMOUFLAGE )) {
        if (number_percent( ) < gsn_camouflage_move->getEffective( wch )) {
            gsn_camouflage_move->improve( wch, true );
        }
        else {
            strip_camouflage( wch );
            gsn_camouflage_move->improve( wch, false );
        }
    }
}

bool Walkment::canControlHorse( )
{
    if (!canOrderHorse( )) {
        oldact(_("Ты не можешь управлять $C5."), ch, 0, horse, TO_CHAR );
        return false;
    }
   
    // Knight horses are the only ones requiring special handling skill ('riding').
    // The occupation comes from the 'battlehorse' behavior.
    bool needsRidingSkill = horse->is_npc()
            && mob_has_occupation(horse->getNPC(), OCC_BATTLEHORSE);

    if (!needsRidingSkill)
        return true;

    if (number_percent( ) > gsn_cavalry->getEffective( ch )) {
        oldact(_("Тебе не хватает мастерства управлять $C5."), ch, 0, horse, TO_CHAR );
        gsn_cavalry->improve( ch, false );
        return false; 
    }

    gsn_cavalry->improve( ch, true );
    return true;
}

bool Walkment::checkCyclicRooms( Character *wch )
{
    if (from_room == to_room) {
        msgSelfParty( wch,
                      "You shuffle in place with unclear intentions... now what?",
                      "С непонятными намерениями ты топчешься на месте... и что дальше?",
                      "З незрозумілими намірами ти тупцюєш на місці... і що далі?",
                      "%2$^C1 shuffles in place with unclear intentions.",
                      "%2$^C1 с непонятными намерениями топчется на одном месте.",
                      "%2$^C1 з незрозумілими намірами тупцює на одному місці." );
        return false;
    }

    return true;
}
    
bool Walkment::checkTrap( Character *wch )
{
    if (wch->death_ground_delay > 0 && wch->trap.isSet( TF_NO_MOVE )) {
        msgSelfParty( wch, 
                     "You can't leave this place without help!",
                     "Ты не можешь покинуть это место без посторонней помощи!",
                     "Ти не можеш покинути це місце без сторонньої допомоги!",
                     "%2$^C1 can't leave this place without help!",
                     "%2$^C1 не может покинуть это место без посторонней помощи!",
                     "%2$^C1 не може покинути це місце без сторонньої допомоги!" );
        return false;
    }

    return true;
}


bool Walkment::checkVisibility( Character *wch )
{
    if (!wch->can_see( to_room )) {
        msgSelfParty( wch,
                      "Sorry, but you can't go there.",
                      "Жаль, но ты не можешь туда идти.",
                      "Шкода, але ти не можеш туди йти.",
                      "Sorry, but %2$C1 can't go there.",
                      "Жаль, но %2$C1 не может туда идти.",
                      "Шкода, але %2$C1 не може туди йти." );
        return false;
    }

    return true;
}

bool Walkment::checkSafe( Character *wch )
{
    if (!IS_SET( to_room->room_flags, ROOM_SAFE ))
        return true;
        
    if (IS_BLOODY(wch)) {
        msgSelfRoom( wch, 
                     "Divine powers won't let you go in there in this state.",
                     "Божественные силы не позволяют тебе войти туда в таком состоянии.",
                     "Божественні сили не дозволяють тобі увійти туди в такому стані.",
                     "%2$^C1 makes a heroic... and useless attempt to enter the room.",
                     "%2$^C1 предпринимает героическую... и бесполезную попытку войти в комнату.",
                     "%2$^C1 робить героїчну... і марну спробу увійти до кімнати." );
        return false;
    }

    return true;
}

bool Walkment::checkGuild( Character *wch )
{
    if (wch->is_immortal( )) 
        return true;

    // Should be able to move around foreign guild and leave it. 
    // Same for violent checks, otherwise people may get stuck there.
    // Only forbid entering a guild from a non-guild room.

    bool guildSourceRoom = !wch->in_room->pIndexData->guilds.empty();
    bool guildTargetRoom = !to_room->pIndexData->guilds.empty();

    if (!guildTargetRoom)
        return true;

    if (guildSourceRoom)
        return true;

    if (wch->is_npc( )) {
        if (IS_CHARMED(wch))
            return checkGuild(wch->master);
        else {
            msgSelf(wch, "You can't enter someone else's guild.", "Ты не можешь войти в чужую гильдию.", "Ти не можеш увійти до чужої гільдії.");
            return false;
        }
    }
    
    if (!to_room->pIndexData->guilds.isSet( wch->getProfession( ) )) {        
        msgSelfParty( wch, 
                      "You can't enter another class's guild.",
                      "Ты не можешь войти в чужую гильдию.",
                      "Ти не можеш увійти до чужої гільдії.",
                      "%2$^C1 can't enter another class's guild.",
                      "%2$^C1 не может войти в чужую гильдию.",
                      "%2$^C1 не може увійти до чужої гільдії." );
        return false;
    }

    if (IS_BLOODY(wch)) {
        msgSelfParty( wch, 
                      "Your guild can't shelter you right now.",
                      "Твоя гильдия не может сейчас служить тебе укрытием.",
                      "Твоя гільдія не може зараз бути тобі прихистком.",
                      "The guild can't shelter %2$C4 right now.",
                      "Гильдия не может сейчас служить укрытием для %2$C2.",
                      "Гільдія не може зараз бути прихистком для %2$C2." );
        return false;
    }
    
    return true;
}

bool Walkment::checkAir( Character *wch )
{
    if (from_room->getSectorType() != SECT_AIR && to_room->getSectorType() != SECT_AIR)
        return true;

    if (MOUNTED(wch))
        return true;

    if (wch->is_immortal( ) || wch->is_mirror( ))
        return true;

    if (IS_GHOST(wch))
        return true;

    bool would_fly = false;

    if (can_fly( wch )) {
        would_fly = true;

        if (!ch->posFlags.isSet(POS_FLY_DOWN))
            return true;
    }

    rc = RC_MOVE_AIR;

    if (would_fly)
        msgSelfParty(wch, 
                    "You need to {y{hcfly{x first.",
                    "Сначала тебе надо {y{hcвзлететь{x.",
                    "Спершу тобі треба {y{hcзлетіти{x.",
                    "%2$^C1 must fly first.",
                    "%2$^C1 долж%2$Gно|ен|на сначала взлететь.",
                    "%2$^C1 має спершу злетіти." );
    else
        msgSelfParty( wch, 
                    "You can't fly.",
                    "Ты не умеешь летать.",
                    "Ти не вмієш літати.",
                    "%2$^C1 can't fly.",
                    "%2$^C1 не умеет летать.",
                    "%2$^C1 не вміє літати." );
    return false;
}

bool Walkment::checkWater( Character *wch )
{
    // water_swim: can be ridden through even if the horse doesn't swim, can get through on foot
    // water_noswim: can be ridden through only if the horse swims, can get through with any boat
    // underwater: can't get through with any boat, swimming only     
    
    // The party's means (a pet travels in its master's boat) are right for
    // surface water. Underwater nobody shares gills, so a pet needs its own swimming.

    if (RoomUtils::isWater(from_room) && !RoomUtils::isWater(to_room) && IS_SET(wch->form, FORM_FISH)) {
            msgSelfParty( wch,
                      "Fish aren't amphibians -- you can't go ashore!",
                      "Рыбы не амфибии, на сушу нельзя!",
                      "Риби не амфібії -- на суходіл не можна!",
                      "%2$^C1 swims up to the water's edge but doesn't come ashore.",
                      "%2$^C1 подплывает к краю воды, но не выходит на берег.",
                      "%2$^C1 підпливає до краю води, але не виходить на берег." );
            rc = RC_MOVE_OUTWATER;
            return false;
    }

    if (from_room->getSectorType() == SECT_UNDERWATER || 
         to_room->getSectorType() == SECT_UNDERWATER) {
            bool swims = horse ? partySwims : water_swims(wch);

            if (!swims && canRiskDrowning( wch )) {
                // Already underwater: swim on, the room drowns you either way.
                if (from_room->getSectorType() == SECT_UNDERWATER || confirmDrowning( wch ))
                    return true;

                rc = RC_MOVE_EXPLAINED;
                return false;
            }

            if (!swims) {
               msgSelfParty( wch,
                      "To get {hh2128underwater{x you need gills or a scuba set.",
                      "Чтобы попасть {hh2128под воду{x, нужны жабры или акваланг.",
                      "Щоб потрапити {hh2128під воду{x, потрібні зябра або акваланг.",
                      "%2$^C3 needs gills or a scuba set to get {hh2128underwater{x.",
                      "%2$^C3 нужны жабры или акваланг, чтобы попасть {hh2128под воду{x.",
                      "%2$^C3 потрібні зябра або акваланг, щоб потрапити {hh2128під воду{x." );
                rc = RC_MOVE_UNDERWATER;
                return false;
            }
    }
                
    if (from_room->getSectorType() == SECT_WATER_NOSWIM
        || to_room->getSectorType() == SECT_WATER_NOSWIM)
        return checkDeepWater( wch );
 
    // for water_swim horses could splash water around, fun!  
    return true;
}

/*
 * Deep water (water_noswim). A player walking, and the mount under them,
 * get that player's Fenia verdict (askWaterVerdict). So does an NPC that
 * follows a player (a pet or a charmie): it may ride its master's harbour
 * hull, which has no boat object. Fenia answers nothing for such an NPC
 * otherwise. Everyone else, and anyone whose verdict failed or came back
 * empty, gets the C++ default below.
 */
bool Walkment::checkDeepWater( Character *wch )
{
    bool asks = !ch->is_npc( )
                || (ch->master && !ch->master->is_npc( ));

    if (asks && (wch == ch || wch == horse)) {
        if (waterVerdict == WATER_UNASKED || waterRoom != to_room)
            askWaterVerdict( );

        if (waterVerdict == WATER_PASS) {
            // The toll may not take move below the floor. Flee pays no toll
            // and is never refused by it.
            if (wch == ch && movetype != MOVETYPE_FLEE && waterToll > 0
                    && ch->move - waterToll < waterFloor)
            {
                rc = RC_MOVE_WATER;

                if (silence)
                    return false;

                if (waterTired.empty( ))
                    msgSelf( ch, "You are too tired.",
                                 "Ты слишком уста%1$Gло|л|ла.",
                                 "Ти надто втоми%1$Gлося|вся|лася." );
                else
                    ch->pecho( waterTired );

                return false;
            }

            return true;
        }

        if (waterVerdict == WATER_REFUSED) {
            rc = RC_MOVE_WATER;

            if (waterReason == "water")
                msgDeepWater( wch );
            else if (!silence)
                ch->pecho( waterReason );

            return false;
        }
    }

    // For a rider, we'll only check horse's ability to swim.
    if (MOUNTED(wch))
        return true;

    // any boats will do
    if (partyFlies || partySwims || boat)
        return true;

    rc = RC_MOVE_WATER;
    msgDeepWater( wch );
    return false;
}

/*
 * The player's deep-water verdict: .tmp.sea.verdict(ch, from_room, to_room)
 * in dreamland_fenia utils/sea answers a map. pass: true or false. reason,
 * on a refusal: "water" for the C++ message (msgDeepWater), else text shown
 * to the player. toll: move points the step costs on top of walking, taken
 * from the player even on a mount (applyMovepoints). floor: the toll may not
 * take move below it, tired: the text of that refusal (checkDeepWater).
 * wait: violence pulses of wait after the step (setWaitstate). Flee neither
 * pays the toll nor is refused by it. No helper, a throw or any other
 * answer leaves the C++ default.
 */
void Walkment::askWaterVerdict( )
{
    using namespace Scripting;

    static IdRef ID_TMP("tmp"), ID_SEA("sea"), ID_VERDICT("verdict"),
                 ID_PASS("pass"), ID_REASON("reason"), ID_TOLL("toll"),
                 ID_FLOOR("floor"), ID_TIRED("tired"), ID_WAIT("wait"),
                 ID_MEANS("means");

    waterVerdict = WATER_DEFAULT;
    waterRoom = to_room;
    waterToll = 0;
    waterFloor = 0;
    waterWait = 0;
    waterTired.clear( );
    waterReason.clear( );
    waterMeans.clear( );

    if (!FeniaManager::wrapperManager)
        return;

    try {
        // Check each level: a member of a missing (NONE) namespace throws.
        Register tmp = *Context::root[ID_TMP];
        if (tmp.type != Register::OBJECT)
            return;

        Register sea = *tmp[ID_SEA];
        if (sea.type != Register::OBJECT)
            return;

        Register function = *sea[ID_VERDICT];
        if (function.type != Register::FUNCTION)
            return;

        RegisterList args;
        args.push_back( FeniaManager::wrapperManager->getWrapper( ch ) );
        args.push_back( FeniaManager::wrapperManager->getWrapper( from_room ) );
        args.push_back( FeniaManager::wrapperManager->getWrapper( to_room ) );

        Register result = function.toFunction( )->invoke( sea, args );
        if (result.type != Register::OBJECT)
            return;

        Register pass = *result[ID_PASS];
        if (pass.type != Register::NUMBER)
            return;

        if (pass.toBoolean( )) {
            Register toll = *result[ID_TOLL];

            if (toll.type == Register::NUMBER && toll.toNumber( ) > 0)
                waterToll = toll.toNumber( );

            Register floor = *result[ID_FLOOR];

            if (floor.type == Register::NUMBER && floor.toNumber( ) > 0)
                waterFloor = floor.toNumber( );

            Register tired = *result[ID_TIRED];

            if (tired.type == Register::STRING)
                waterTired = tired.toString( );

            Register wait = *result[ID_WAIT];

            if (wait.type == Register::NUMBER && wait.toNumber( ) > 0)
                waterWait = wait.toNumber( );

            Register means = *result[ID_MEANS];

            if (means.type == Register::STRING)
                waterMeans = means.toString( );

            waterVerdict = WATER_PASS;
            return;
        }

        Register reason = *result[ID_REASON];

        if (reason.type == Register::STRING && !reason.toString( ).empty( ))
            waterReason = reason.toString( );
        else
            waterReason = "water";

        waterVerdict = WATER_REFUSED;
    }
    catch (const ::Exception &e) {
        waterVerdict = WATER_DEFAULT;
        waterToll = 0;
        waterFloor = 0;
        waterWait = 0;
        waterMeans.clear( );
        FeniaManager::getThis( )->croak( 0, Register( DLString( "sea.verdict" ) ), e );
    }
}

void Walkment::msgDeepWater( Character *wch )
{
    // A ridden horse is checked on its own, but on foot it travels in its
    // master's boat. Tell the rider why the same beast swims once dismounted.
    if (RIDDEN(wch) && RIDDEN(wch) == ch && water_afloat(ch))
        msgSelfParty( wch,
            "You can't swim.",
            "Ты не умеешь плавать.",
            "Ти не вмієш плавати.",
            "%2$^C1 can't swim with a rider. Dismount ({y{hcdismount{x) and you will cross the water together.",
            "%2$^C1 не может плыть с всадником. Спешься ({y{hcспешиться{x), и вы переправитесь вместе.",
            "%2$^C1 не може пливти з вершником. Злізь ({y{hcзлізти{x), і ви переправитеся разом." );
    else if (can_fly(wch))
        msgSelfParty(wch,
            "To go further you must {y{hcfly{x or take a boat at a {hh5310harbour{x.",
            "Чтобы идти дальше, тебе необходимо {y{hcвзлететь{x или взять лодку в {hh5310гавани{x.",
            "Щоб іти далі, тобі треба {y{hcзлетіти{x або взяти човен у {hh5310гавані{x.",
            "%2$^C3 must {y{hcfly{x or find a boat to go further.",
            "%2$^C3 необходимо {y{hcвзлететь{x или найти лодку, чтобы идти дальше.",
            "%2$^C3 треба {y{hcзлетіти{x або знайти човен, щоб іти далі.");
    else
        msgSelfParty( wch,
            "To go further you need a boat from a {hh5310harbour{x, the ability to swim, or flight ({hh2128water{x).",
            "Чтобы идти дальше, тебе нужна лодка из {hh5310гавани{x, умение плавать или полет ({hh2128вода{x).",
            "Щоб іти далі, тобі потрібен човен із {hh5310гавані{x, вміння плавати або політ ({hh2128вода{x).",
            "%2$^C1 cannot move across water.",
            "%2$^C1 не умеет перемещаться по воде.",
            "%2$^C1 не вміє пересуватися по воді." );
}

bool Walkment::canRiskDrowning( Character *wch )
{
    return wch == ch && !wch->is_npc( ) && !horse;
}

// Last warning per player: when and into which room. Repeating the same move
// within a minute confirms the dive.
static map<long long, pair<time_t, int> > drownWarned;

bool Walkment::confirmDrowning( Character *wch )
{
    if (fDrownConfirmed)
        return true;

    time_t now = dreamland->getCurrentTime( );
    auto w = drownWarned.find( wch->getID( ) );

    if (w != drownWarned.end( ) && w->second.second == to_room->vnum && now - w->second.first <= 60) {
        drownWarned.erase( w );
        fDrownConfirmed = true;
        return true;
    }

    drownWarned[wch->getID( )] = make_pair( now, to_room->vnum );
    msgEcho( wch, wch, lmsg( viewerLang( wch ),
        "You can't breathe {hh2128underwater{x and may drown if you go on. Every move underwater will take about twelve seconds. If you are sure, repeat the command.",
        "Ты не умеешь дышать {hh2128под водой{x и можешь погибнуть, если поплывешь дальше. Каждый шаг под водой займет секунд двенадцать. Если уверен{Sfа{Sx, набери команду еще раз.",
        "Ти не вмієш дихати {hh2128під водою{x і можеш загинути, якщо попливеш далі. Кожен рух під водою забиратиме секунд дванадцять. Якщо впевнен{Sfа{Smий{Sx, набери команду ще раз." ) );
    return false;
}

bool Walkment::checkRoomCapacity( Character *wch )
{
    int capacity;
    
    if (wch->is_immortal( ))
        return true;
    
    if (MOUNTED(wch))
        return true;
    
    capacity = to_room->getCapacity( );
    
    if (capacity < 0)
        return true;

    if (capacity < (RIDDEN(wch) ? 2 : 1)) {
        msgSelfParty( wch, 
                      "There's no room for you there now.",
                      "Для тебя нет там сейчас места.",
                      "Для тебе там зараз немає місця.",
                      "There's no room there for you and %2$C5 now.",
                      "Для вас с %2$^C5 нет там сейчас места.",
                      "Для вас з %2$C5 там зараз немає місця." );
        return false;
    }

    return true;
}

bool Walkment::checkLawzone( Character *wch )    
{
    if (!IS_SET(to_room->room_flags, ROOM_LAW))
        return true;
    
    if (!wch->is_npc( ) || !IS_SET(wch->act, ACT_AGGRESSIVE))
        return true;
    
    if (!IS_CHARMED(wch))
        return true;
    
    // The pet is refused at the border and stays where it is; the owner
    // hears why, so it does not look like the pet just vanished or lagged.
    rc = RC_MOVE_LAWZONE;
    msgSelfMaster( wch,
                   "The city guards won't let you into the city.",
                   "Городская стража не пустит тебя в город.",
                   "Міська варта не пустить тебе до міста.",
                   "The city guards won't let an aggressive creature into the city: %3$C1 stay%3$ns| behind at the city limits.",
                   "Городская стража не пустит в город агрессивную тварь: %3$C1 оста%3$nется|ются ждать тебя у городской черты.",
                   "Міська варта не пустить до міста агресивну тварюку: %3$C1 лиша%3$nється|ються чекати на тебе біля міської межі." );
    return false; 
}

bool Walkment::tryMove( Character *wch )
{
    return applyMovepoints( wch )
           && applyWeb( wch )
           && applyCamouflage( wch );
}

bool Walkment::applyMovepoints( Character *wch )
{
    int move;
    
    if (IS_GHOST( wch ))
        return true;

    if (wch->is_npc( ))
        return true;

    // The deep-water toll of this step (askWaterVerdict) is the walking
    // player's: a rider pays it too, though not the walking cost. Flee
    // pays none.
    move = (wch == ch && movetype != MOVETYPE_FLEE && waterRoom == to_room
            ? waterToll : 0);

    if (!MOUNTED( wch ))
        move += getMoveCost( wch );

    if (move == 0)
        return true;

    if (wch->move < move) {
        msgSelfParty( wch,
                      "You are too tired.",
                      "Ты слишком уста%1$Gло|л|ла.",
                      "Ти надто втоми%1$Gлося|вся|лася.",
                      "%2$^C1 is too tired.",
                      "%2$^C1 слишком уста%2$Gло|л|ла.",
                      "%2$^C1 надто втоми%2$Gлося|вся|лася." );
        return false;
    }

    ch->move -= move;
    return true;
}

bool Walkment::checkMovepoints( Character *wch )
{
    if (wch->move < getMoveCost( wch )) {
        msgSelfParty( wch,
                      "You don't have the strength to move your legs.",
                      "У тебя не хватает сил шевелить ногами.",
                      "У тебе не вистачає сил ворушити ногами.",
                      "%2$^C1 lacks the strength to move on.",
                      "У %2$C2 не хватает сил шевелить ногами.",
                      "У %2$C2 не вистачає сил ворушити ногами." );
        return false;
    }
    return true;
}


bool Walkment::applyCamouflage( Character *wch )
{
    check_camouflage( wch, to_room );
    return true;
}

bool Walkment::applyWeb( Character *wch )
{
    if (MOUNTED(wch))
        return true;

    if ( !CAN_DETECT(wch, ADET_WEB) && !wch->isAffected(gsn_entangle) )
        return true;

    wch->setWaitViolence( 1 );

    int chance = get_str_app(wch).web;
    if (IS_SET(wch->form, FORM_MIST))
        chance *= 2;

    if (number_percent( ) < chance) {
        if ( CAN_DETECT(wch, ADET_WEB) ) {      
            affect_bit_strip(wch, &detect_flags, ADET_WEB);
            affect_strip(wch, gsn_web);
            msgSelfRoom( wch,
                     "You tear apart the web that kept you from leaving this place!",
                     "Ты разрываешь сети, которые мешали тебе покинуть это место!",
                     "Ти розриваєш павутиння, що заважало тобі покинути це місце!",
                     "%2$^C1 tears apart the web that kept them from leaving this place!",
                     "%2$^C1 разрывает сети, которые мешали %2$P3 покинуть это место!",
                     "%2$^C1 розриває павутиння, що заважало вибратися з цього місця!" );
            return true;
        }
        if ( wch->isAffected(gsn_entangle) ) {      
            affect_strip(wch, gsn_entangle);
            msgSelfRoom( wch,
                     "You tear through the thornbush shoots that kept you from leaving this place!",
                     "Ты разрываешь побеги терновника, которые мешали тебе покинуть это место!",
                     "Ти розриваєш пагони тернику, що заважали тобі покинути це місце!",
                     "%2$^C1 tears through the thornbush shoots that kept them from leaving this place!",
                     "%2$^C1 разрывает побеги терновника, которые мешали %2$P3 покинуть это место!",
                     "%2$^C1 розриває пагони тернику, що заважали вибратися з цього місця!" );
            return true;
        }        
    }
    else {
        rc = RC_MOVE_WEB;
        msgSelfRoom( wch,
                     "You struggle to break the bonds barring your way, but fail!",
                     "Ты пытаешься разорвать путы, мешающие тебе пройти, но терпишь неудачу!",
                     "Ти намагаєшся розірвати пута, що заважають тобі пройти, але зазнаєш невдачі!",
                     "%2$^C1 struggles to break the bonds barring them from passing, but fails!",
                     "%2$^C1 пытается разорвать путы, преграждающие %2$P3 дорогу, но терпит неудачу!",
                     "%2$^C1 намагається розірвати пута, що перегороджують шлях, але зазнає невдачі!" );
        return false;
    }

    return true;
}

void Walkment::moveFollowers( Character *wch )
{
    list<Character *> followers;
    list<Character *>::iterator f;
    Character *fch;

    if (!wch)
        return;

    for (fch = from_room->people; fch != 0; fch = fch->next_in_room) 
        if (fch->master == wch && fch->position == POS_STANDING)
            followers.push_back( fch );

    for (f = followers.begin( ); f != followers.end( ); f++)
        if ((*f)->in_room == from_room) {
            fch = *f;
            int frc = moveOneFollower( wch, fch );

            if (fch->in_room == from_room && from_room != to_room && !leftBehind
                && (IS_CHARMED(fch) || is_same_group( wch, fch )))
                leftBehind = fch;

            // A charmed pet left behind used to be silent -- warn its owner why
            // (trello 501). The reason is the follower's own refusal code, not a
            // guess from the destination sector: a leader who passed a closed door
            // into a water room must not hear that the pet can't swim.
            if (fch->in_room == from_room && IS_CHARMED(fch) && wch->getPC( )) {
                if (frc == RC_MOVE_AIR)
                    wch->pecho(_("%1$^C1 не может взлететь и последовать за тобой."), fch);
                else if (frc == RC_MOVE_UNDERWATER)
                    wch->pecho(_("%1$^C1 не может нырнуть и последовать за тобой."), fch);
                else if (frc == RC_MOVE_WATER)
                    wch->pecho(_("%1$^C1 не умеет плавать и не может последовать за тобой."), fch);
                else if (frc == RC_MOVE_CLOSED)
                    wch->pecho(_("%1$^C1 не может пройти через закрытую дверь и последовать за тобой."), fch);
                else if (frc == RC_MOVE_LAWZONE || frc == RC_MOVE_EXPLAINED)
                    ; // the refusing check already told the owner why
                else
                    wch->pecho(_("%1$^C1 не может последовать за тобой."), fch);
            }
        }
}

bool Walkment::canHear( Character *victim, Character *wch )
{
    return !silence && Movement::canHear( victim, wch );
}

