/* $Id: run.cpp,v 1.8.2.11.6.6 2009/11/08 17:35:53 rufina Exp $
 * 
 * ruffina, 2004
 */

#include "run.h"
#include "exitsmovement.h"
#include "directions.h"
#include "movetypes.h"
#include "door_utils.h"


#include "jsoncpp/json/json.h"

#include "commandtemplate.h"
#include "descriptor.h"
#include "pcharacter.h"
#include "room.h"
#include "dlscheduler.h"
#include "interp.h"

#include "merc.h"
#include "def.h"
#include "l10n.h"
#include "act.h"


static bool isBigLetter( char c )
{
    return door_is_big(c) || door_is_big_ru(c);
}

static bool isSmallLetter( char c )
{
    return door_is_small(c) || door_is_small_ru(c);
}

/*-----------------------------------------------------------------------------
 * 'run' command 
 *----------------------------------------------------------------------------*/
CMDRUN( run )
{
    PCharacter *pch;
    DLString walk;
    ostringstream buf;
    unsigned int i;

    if (ch->is_npc()) {
        ch->pecho(_("Тебе доступно только передвижение пешком, увы."));
        return;
    }

    pch = ch->getPC();
    walk = constArguments;
    walk.stripWhiteSpace( );

    if (pch->fighting) {
        pch->pecho(_("Но ты же сражаешься! Используй команду {yсбежать{x для побега из боя."));
        return;
    }

    if (!pch || walk.empty( )) {
        ch->pecho(_("По какому маршруту ты хочешь бежать?"));
        return;
    }

    if (pch->position < POS_STANDING) {
        pch->pecho(_("Исходное положение для бега -- стоя!"));
        return;
    }
    
    for (i = 0; i < walk.length( ); i++) {
        int cnt = 0;
        
        while (isdigit( walk[i] )) {
            cnt = cnt * 10 + walk[i++] - '0';

            if (i >= walk.length( )) {
                pch->pecho(_("Маршрут не может оканчиваться на цифру."));
                return;
            }
        }
        
        if (isBigLetter( walk[i] )) {
            if (cnt > 0) {
                pch->pecho(_("До упора в одну сторону можно побежать только один раз."));
                return;
            }
        }
        else if (!isSmallLetter( walk[i] )) {
            pch->pecho( _("Непонятное направление для бега: '%c'."), walk[i] );
            return;
        }
        
        cnt = max( cnt, 1 );

        while (cnt-- > 0)
            buf << walk[i];
    }
    
    if (buf.str( ).length( ) > 100) {
        pch->pecho(_("Слишком далеко бежать."));
        return;
    }
    
    pch->getAttributes( ).getAttr<XMLAttributeSpeedWalk>( "speedwalk" )->setValue( buf.str( ) );
}

/*-----------------------------------------------------------------------------
 * RunMovement 
 *----------------------------------------------------------------------------*/
class RunMovement : public ExitsMovement {
public:
    RunMovement( PCharacter *ch, XMLAttributeSpeedWalk::Pointer walk )
                     : ExitsMovement( ch, MOVETYPE_RUNNING )
    {
        this->walk = walk;
    }

    virtual ~RunMovement( )
    {
    }

    // A run stops before deep water instead of diving without gills.
    virtual bool canRiskDrowning( Character * )
    {
        return false;
    }

    // No running on deep water, whatever keeps the runner up: a run stops
    // at the shoreline, and one typed afloat never starts. Checked on the
    // first walker of the step (the mount when riding), so it speaks once.
    virtual bool canMove( Character *wch )
    {
        if ((wch == ch || wch == horse)
            && !ch->is_immortal( ) && !IS_GHOST( ch )
            && (from_room->getSectorType( ) == SECT_WATER_NOSWIM
                || to_room->getSectorType( ) == SECT_WATER_NOSWIM))
        {
            msgSelf( ch,
                     "You can't run on deep water: go one step at a time.",
                     "По глубокой воде не побегаешь: двигайся шаг за шагом.",
                     "Глибокою водою не побігаєш: рухайся крок за кроком." );
            return false;
        }

        return ExitsMovement::canMove( wch );
    }

    virtual int move( )
    {
        if (walk->getSteps( ) > 100) {
            msgSelfRoom( ch, 
                         "Ты начинаешь задыхаться и останавливаешься.",
                         "%1$^C1 начинает задыхаться и останавливается." );
            return RC_MOVE_FAIL;
        }

        init( );

        if (isSmallLetter( walk->getFirstCommand( ) )) {
            if (moveRecursive( )) {
                walk->clearFirstCommand( );
                return waitForParty( );
            }
            else
                return RC_MOVE_FAIL;
        }

        if (!checkContinuousWay( )) {
            ostringstream buf;
            
            walk->clearFirstCommand( );
            walk->clearSteps( );
            
            // Per-viewer: the frame localizes via the catalog and the direction
            // via direction_word (RU/UA carry the preposition, EN is caseless), so
            // an EN/UA reader no longer gets a Russian bump message.
            if (walk->isEmpty( )) {
                buf << fmt( ch, _("Ты натыкаешься на препятствие и останавливаешься.") );
            }
            else {
                int d0 = walk->getFirstDoor( );

                if (d0 >= 0 && d0 < DIR_SOMEWHERE)
                    buf << fmt( ch, _("Ты натыкаешься на препятствие и продолжаешь свой путь %1$s."),
                                direction_word( viewerLang( ch ), d0, DIR_CASE_TO ) );
                else
                    buf << fmt( ch, _("Ты натыкаешься на препятствие и продолжаешь свой путь неизвестно куда.") );
            }

            buf << endl;
            msgSelf( ch, buf.str( ).c_str( ) );
            return RC_MOVE_OK;
        }

        // A run to the end through looped rooms (a mirror maze) would circle
        // until the runner is out of breath: exits are fixed, so coming back
        // to any room of this leg means a circle. End the leg there.
        if (walk->getSteps( ) == 0)
            walk->startLeg( from_room->vnum );

        if (!walk->visit( to_room->vnum )) {
            ostringstream buf;

            walk->clearFirstCommand( );
            walk->clearSteps( );

            if (walk->isEmpty( )) {
                buf << fmt( ch, _("Ты понимаешь, что бегаешь по кругу, и останавливаешься.") );
            }
            else {
                int d0 = walk->getFirstDoor( );

                if (d0 >= 0 && d0 < DIR_SOMEWHERE)
                    buf << fmt( ch, _("Ты понимаешь, что бегаешь по кругу, и продолжаешь свой путь %1$s."),
                                direction_word( viewerLang( ch ), d0, DIR_CASE_TO ) );
                else
                    buf << fmt( ch, _("Ты понимаешь, что бегаешь по кругу, и продолжаешь свой путь неизвестно куда.") );
            }

            buf << endl;
            msgSelf( ch, buf.str( ).c_str( ) );
            return RC_MOVE_OK;
        }

        if (moveRecursive( )) {
            walk->incSteps( );
            return waitForParty( );
        }

        return RC_MOVE_FAIL;
    }

protected:
    // A groupmate or charmed follower who could not keep up ends the run. On the
    // last step the run is over anyway and the look is already shown, so only
    // the warning is printed.
    int waitForParty( )
    {
        if (!leftBehind || ch->in_room != to_room)
            return RC_MOVE_OK;

        ch->pecho( _("%1$^C1 отста%1$Gло|л|ла, и ты останавливаешься."), leftBehind );
        return walk->isEmpty( ) ? RC_MOVE_OK : RC_MOVE_FAIL;
    }

    void init( )
    {
        door = walk->getFirstDoor( );

        if (door < 0) 
            return;

        if (!( pexit = from_room->exit[door] ))
            return;

        if (!ch->can_see( pexit ))
            return;
        
        to_room = pexit->u1.to_room;
        exit_info = pexit->exit_info;
    }

    bool checkContinuousWay( )
    {
        if (!pexit || !to_room)
            return false;
            
        if (!checkVisibility( ch ))
            return false;
            
        rc = getDoorStatus( ch );
        if (rc == RC_MOVE_OK || rc == RC_MOVE_CLOSED || rc == RC_MOVE_PASS_ALWAYS || rc == RC_MOVE_PASS_POSSIBLE)
            return true;

        if (rc == RC_MOVE_PASS_NEEDED && runnerHasKey( ))
            return true;

        return false;
    }
    
    XMLAttributeSpeedWalk::Pointer walk;
};

/*-----------------------------------------------------------------------------
 * Speedwalk Update Task
 *----------------------------------------------------------------------------*/
void SpeedWalkUpdateTask::run( PCharacter *ch )
{
    XMLAttributeSpeedWalk::Pointer walk;
    XMLAttributes &attributes = ch->getAttributes( );
    
    walk = attributes.findAttr<XMLAttributeSpeedWalk>( "speedwalk" );
    
    if (!walk)
        return;

    if (walk->isEmpty( )) {
        attributes.eraseAttribute( "speedwalk" );
        return;
    }

    if (ch->fighting || ch->position < POS_STANDING) {
        walk->show(ch);
        attributes.eraseAttribute( "speedwalk" );        
        return;
    }
    
    if (ch->wait > 0)
        return;

    Room *before = ch->in_room;

    int rc = RunMovement( ch, walk ).move( );

    if (rc != RC_MOVE_OK || walk->isEmpty( )) {
        attributes.eraseAttribute( "speedwalk" );

        // A run that ends without a successful step (obstacle, locked door,
        // out of breath, relocated by a prog mid-step) left the player looking
        // at a bare room name. A run that ends on a step already got the full
        // look via isLastStep(). With the attribute gone, 'look move' gives
        // the same look as that last step.
        if (!ch->fighting && (rc != RC_MOVE_OK || ch->in_room == before))
            interpret_raw( ch, "look", "move" );

        walk->show(ch);
    }
}

void SpeedWalkUpdateTask::after( )
{
    DLScheduler::getThis( )->putTaskInitiate( Pointer( this ) );
}

/*-----------------------------------------------------------------------------
 * XMLAttributeSpeedWalk 
 *----------------------------------------------------------------------------*/

/** Tell a web client what is left of the run, so it can offer to resume it
 *  without reading the text line. An empty path means the run is over. */
static void run_web_send(PCharacter *ch, const DLString &collated)
{
    if (!ch->desc)
        return;

    Json::Value frame;
    frame["command"] = "run_left";
    frame["args"][0]["path"] = collated;
    ch->desc->writeWSCommand(frame);
}

/** Display remaining path to the player, if any. */
void XMLAttributeSpeedWalk::show(PCharacter *ch) const
{
    if (path.empty()) {
        run_web_send(ch, DLString::emptyString);
        return;
    }

    // Speedwalk is kept in enhanced mode: replace nnn with 3n. A capital letter
    // (run to the end) never takes a count, since 'run' refuses '2N', so each
    // one is written out as is. That is also why collate_speedwalk() from the
    // 'traverse' plugin can't be used here.
    DLString collated;

    for (size_t i = 0; i < path.size(); ) {
        char letter = path.at(i);
        size_t next = i;

        for (; next < path.size() && path.at(next) == letter; next++)
            ;

        if (isSmallLetter(letter)) {
            if (next - i > 1) // Don't show '1n', just 'n'.
                collated << (int)(next - i);
            collated << letter;
        } else {
            for (size_t k = i; k < next; k++)
                collated << letter;
        }

        i = next;
    }
        
    if (ch->isCoder())
        ch->pecho(_("Развернутый маршрут: %s"), path.c_str());

    if (!collated.empty())
        ch->pecho(_("Тебе оставалось бежать: {hs{c%s{x"), collated.c_str());

    run_web_send(ch, collated);
}

char XMLAttributeSpeedWalk::getFirstCommand( ) const
{
    if (path.getValue( ).empty( ))
        return '\0';
    else
        return path.getValue( ).at( 0 );
}

void XMLAttributeSpeedWalk::clearFirstCommand( )
{
    if (!isEmpty( )) {
        DLString str = path.getValue( );

        str.erase( 0, 1 );
        path.setValue( str );
    }

    if (isEmpty( ))
        steps = 0;
}

int XMLAttributeSpeedWalk::getFirstDoor( ) const
{
    char c = getFirstCommand( );
    return direction_lookup( dl_tolower(c) );
}

/** True while making the final single step of the route. */
bool XMLAttributeSpeedWalk::isLastStep( ) const
{
    return path.getValue( ).length( ) == 1 && isSmallLetter( getFirstCommand( ) );
}

