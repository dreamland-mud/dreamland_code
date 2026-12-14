#include "npcharacter.h"
#include "pcharacter.h"
#include "room.h"
#include "core/object.h"
#include "affect.h"
#include "affecthandler.h"
#include "pcharactermanager.h"
#include "npcharactermanager.h"
#include "skillreference.h"
#include "spelltarget.h"
#include "desire.h"
#include "descriptor.h"
#include "follow_utils.h"
#include "fight_extract.h"
#include "sandbox_index.h"
#include "../loadsave/behavior_utils.h"
#include "damagelog.h"
#include "fight_position.h"
#include "interp.h"
#include "loadsave.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"
#include "fenia_utils.h"

GSN(doppelganger);

/*--------------------------------------------------------------
 * character extraction
 *--------------------------------------------------------------*/
static bool char_is_nodrop( Character *ch )
{
    NPCharacter *npc = ch->getNPC();

    if (!npc)
        return false;
    
    if (IS_SET(npc->pIndexData->area->area_flag, AREA_NOSAVEDROP))
        return true;
    
    if (IS_SET(ch->act, ACT_NOSAVEDROP))
        return true;

    return false;
}

/*
 * nuke pet on extraction
 */
void nuke_pets( PCharacter *ch, int flags )
{
    NPCharacter *pet = ch->pet;
    
    if (!pet)
        return;

    // A real pet always follows its owner: follower_clear drops the pointer
    // the moment it stops. Anything else is stale -- a pooled body (crashes
    // on extract) or, once the pool hands it out again, someone else's mob.
    if (!pet->pIndexData || pet->master != ch) {
        LogStream::sendError() << "nuke_pets: stale pet pointer on " << ch->getNameC() << endl;
        ch->pet = NULL;
        return;
    }

    // A Stopfol handler may have extracted the pet already: never twice.
    ExtractWatch watch( pet );
    follower_stop(pet);
    
    if (!watch.gone( )) {
        if (IS_SET(flags, FEXTRACT_TOTAL))
            extract_char( pet, IS_SET(flags, FEXTRACT_COUNT));
        else {
            // The owner died (extract_dead_player) and the pet goes with
            // them. What it still carries (its collar, when Fenia nukeFollower
            // did not run) stays on the floor instead of leaving with it.
            if (pet->in_room) {
                Object *obj, *obj_next;
                for (obj = pet->carrying; obj != 0; obj = obj_next) {
                    obj_next = obj->next_content;
                    if (IS_SET(obj->extra_flags, ITEM_NOSAVEDROP))
                        continue;
                    obj_from_char( obj );
                    obj_to_room( obj, pet->in_room );
                }
            }
            pet->setDead( );
        }
    }

    ch->pet = NULL;
}

/*
 * Оповестить о extract-е всех, кто на нас ссылался
 */
void notify_referers( Character *ch, int flags )
{
    Character *wch;
    AffectSource chSource(ch);

    for (wch = char_list; wch != 0; wch = wch->next) {
        if (IS_SET(flags, FEXTRACT_TOTAL) && wch->reply == ch)
            wch->reply = 0;

        if (wch->doppel == ch && wch->isAffected(gsn_doppelganger)) {
            wch->pecho(_("Ты принимаешь свое истинное обличье."));
            
            // TODO rework with verbose affect strip
            if (gsn_doppelganger->getAffect( ))
                gsn_doppelganger->getAffect( )->onRemove(SpellTarget::Pointer(NEW, wch), 0);

            affect_strip(wch,gsn_doppelganger);
        }

        // All affects on others that ch created are no longer associated with this char.
        for (auto &paf: wch->affected)
            paf->sources.remove(chSource);

        if (wch->is_npc( ) && wch->getNPC( )->behavior) 
            wch->getNPC( )->behavior->extractNotify( ch, IS_SET(flags, FEXTRACT_TOTAL), IS_SET(flags, FEXTRACT_COUNT) );
        
        if (IS_SET(flags, FEXTRACT_TOTAL|FEXTRACT_LASTFOUGHT) && wch->last_fought == ch)
            wch->last_fought = 0;

        // follower_clear drops the owner's pet pointer only while the pet still
        // follows them: a pet that leaves the world any other way must not stay
        // behind as a pointer into the mob pool.
        if (!wch->is_npc( ) && wch->getPC( )->pet == ch)
            wch->getPC( )->pet = 0;
    }
    
    // All room affects that ch created are no longer associated with this char,
    // meaning no damage will be done on behalf of ch after their death.
    for (auto &room: roomAffected)
        for (auto &paf: room->affected)
            paf->sources.remove(chSource);

    guarding_clear( ch );
}

/*
 * Extract a char from the world.
 */
void extract_char( Character *ch, bool count )
{
    Object *obj;
    Object *obj_next;
    int flags;

    // A pointer or wrapper into the mob pool: that body already left the
    // world, and char_is_nodrop below would dereference its null prototype.
    if (ch->is_npc( ) && !ch->getNPC( )->pIndexData) {
        LogStream::sendError( ) << "Warning! Extraction of a pooled mob, ignored" << endl;
        return;
    }

    if (ch->extracted)  {
        LogStream::sendError( ) << "Warning! Extraction of " << ch->getNameC() << endl;
        return; 
    }
    else
        ch->extracted = true;  

    NPCharacter *npc = ch->getNPC( );
    PCharacter *pc = ch->getPC( );

    damagelog_forget( ch );
    
    if (char_is_nodrop( ch ))
        count = true;

    flags = FEXTRACT_TOTAL | (count ? FEXTRACT_COUNT : 0);

    // Every way a player leaves the world ends here (quit, account switch,
    // remort, deny, exec teardown). Fenia undresses charmed followers before
    // follower_die frees them and save_mobs writes them out. No save follows,
    // so reason "extract" tells the handler not to move items to the player.
    if (!npc)
        gprog("onLeaveWorld", "Cs", ch, "extract");

    if (!npc)
        nuke_pets( pc, flags );

    // The rider goes home before the follower cleanup: a Return handler may
    // bind this mob to them again (druid spirits: spiritReturn -> add_pet),
    // and only a bond made before follower_die is undone by it.
    if (npc && npc->switchedFrom) {
        interpret_raw( ch, "return" );
        if (npc->switchedFrom)
            char_unswitch( npc->switchedFrom );
    }
        
    follower_die(ch);

    stop_fighting( ch, true );

    // Summoned/temporary creatures (timer-limited) drop their real gear on the
    // ground when they vanish, instead of it disappearing with them (trello 553/733).
    bool dropGear = npc && ch->in_room && ch->timer > 0 && !char_is_nodrop( ch );

    for (obj = ch->carrying; obj != 0; obj = obj_next) {
        obj_next = obj->next_content;
        if (dropGear && !IS_SET(obj->extra_flags, ITEM_NOSAVEDROP)) {
            obj_from_char( obj );
            obj_to_room( obj, ch->in_room );
        }
        else
            extract_obj_1( obj, count );
    }
    
    undig( ch );
    ch->dismount( );
    
    notify_referers( ch, flags );

    char_from_room( ch );

    if (npc) {
        if (count)
            --npc->pIndexData->count;
    }

    /*paranoid*/
    if (!npc && pc->switchedTo && pc->switchedTo->desc) {
        // close() unswitches both sides itself when an InterpretHandler is on the
        // descriptor, so hold the mob: pc->switchedTo may be null right after.
        NPCharacter *mob = pc->switchedTo;
        LogStream::sendError() 
            << "attempt to extract original PC while in switch: " 
            << pc->getNameC() << endl;
        mob->desc->close( );
        mob->switchedFrom = 0;
        pc->switchedTo = 0;
    }

    char_from_list( ch, &char_list );
    
    if (ch->desc)
        ch->desc->character = 0;
        
    mprog_extract( ch, count );
    
    if (!npc) {
        if (sandbox_actor( pc ))
            sandbox_unindex( pc );
        PCharacterManager::extract( pc );
    }
    else
        NPCharacterManager::extract( npc );
}

/*
 * Extract мертвого игрока
 */
void extract_dead_player( PCharacter *ch, int flags )
{
    Room *altar;
    
    nuke_pets( ch, flags );
    follower_die(ch);

    undig( ch );
    ch->dismount( );
    
    // An altar inside the copy ch died in keeps ch inside.
    if (( altar = get_room_instance( ch->getHometown( )->getAltar( ), ch->in_room ) )) {
        char_from_room( ch );
        char_to_room( ch, altar );
    }

    notify_referers( ch, flags );

    for (auto &paf: ch->affected.clone())
        affect_remove( ch, paf );

    ch->affected_by    = 0;
    ch->detection    = 0;
    ch->armor.clear( );
    ch->armor.fill( 100 );
    ch->position    = POS_STANDING;
    ch->hit        = ch->max_hit / 10;
    ch->mana    = ch->max_mana / 10;
    ch->move    = ch->max_move;
    ch->shadow = -1;
    ch->parts = ch->getRace()->getParts();

    for (int i = 0; i < desireManager->size( ); i++)
        desireManager->find( i )->reset( ch );
}


bool sandbox_actor( Character *ch )
{
    return ch && !ch->is_npc( ) && ch->getPC( )->getAttributes( ).isAvailable( "sandbox" );
}
