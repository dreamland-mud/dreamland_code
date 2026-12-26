/* $Id$
 *
 * ruffina, 2004
 */
#include <algorithm>

#include "commandtemplate.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "commonattributes.h"
#include "skill.h"
#include "skillreference.h"
#include "skill_utils.h"
#include "affecthandler.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "npcharacter.h"
#include "room.h"
#include "core/object.h"
#include "liquid.h"
#include "wearloc_utils.h"
#include "affect.h"

#include "act.h"
#include "loadsave.h"
#include "merc.h"

#include "def.h"
#include "l10n.h"

GSN(track);

bool oprog_smell_liquid(Liquid *liq, Character *ch);

/*---------------------------------------------------------------------------
 * listen
 *--------------------------------------------------------------------------*/
static bool oprog_listen( Object *obj, Character *ch, char *argument )
{
    FENIA_CALL( obj, "Listen", "Cs", ch, argument );
    FENIA_NDX_CALL( obj, "Listen", "OCs", obj, ch, argument );
    return false;
}

CMDRUNP( listen )
{
    char arg[MAX_INPUT_LENGTH];
    Object *obj;

    argument = one_argument( argument, arg );

    if (!arg[0] || arg_is_strict(arg, "room")) {
        bool rc = false;

        oldact(_("Ты прислушиваешься."), ch, 0, 0, TO_CHAR);
        oldact(_("$c1 прислушивается."), ch, 0, 0, TO_ROOM);

        // Can add onListen triggers here for room and all affects on it.

        if (!ch->in_room->pIndexData->sound.empty()) {
            ch->pecho(ch->in_room->pIndexData->sound);
            rc = true;
        }

        if (!rc)
            ch->pecho(_("Ты не слышишь ничего особенного вокруг."));

        return;
    }


    if ( ( obj = get_obj_wear_carry( ch, arg, 0 ) ) 
         || ( obj = get_obj_room( ch, arg ) ))
    {
        if (obj->carried_by == ch && obj->wear_loc != wear_none) {
            oldact(_("Ты прислушиваешься к $o3 на себе."), ch, obj, 0, TO_CHAR);
            oldact(_("$c1 прислушивается к $o3 на себе."), ch, obj, 0, TO_ROOM);
        }
        else if (obj->carried_by == ch) {
            oldact(_("Ты подносишь к уху $o4 и прислушиваешься."), ch, obj, 0, TO_CHAR);
            oldact(_("$c1 подносит к уху $o4 и прислушивается."), ch, obj, 0, TO_ROOM);
        }
        else {
            oldact(_("Ты прикладываешь ухо к $o3 и прислушиваешься."), ch, obj, 0, TO_CHAR);
            oldact(_("$c1 прикладывает ухо к $o3 и прислушивается."), ch, obj, 0, TO_ROOM);
        }

        if (oprog_listen( obj, ch, argument ))
            return;
        
        if (!obj->pIndexData->sound.empty( )) {
            ch->pecho( obj->pIndexData->sound );
            return;
        }

        if (IS_OBJ_STAT(obj, ITEM_HUM))
            ch->pecho( _("Ты чувствуешь слабую вибрацию.") );
        else
            ch->pecho(_("  ... но оттуда не доносится ни звука."));

        return;
    }
    
    /* TODO: listen to a mob */

    oldact(_("Ты не видишь здесь этого."), ch, 0, 0, TO_CHAR);
}        

/*
 * Trackers (rangers, mawgs by race) sniff out who left the room recently.
 * Footprints of immortals hidden from the sniffer are skipped.
 * fManual: the player typed smell. The sniff on every step (config autotrack,
 * autotrack_hook) prints no refusal, never trains the skill, and is noticed
 * only when it finds something, by those who see the sniffer.
 */
bool smell_tracks( Character *ch, bool fManual )
{
    if (!gsn_track->usable( ch, fManual ))
        return false;

    if (number_percent( ) >= gsn_track->getEffective( ch ) + skill_level_bonus( *gsn_track, ch ))
        return false;

    list<DLString> names;

    for (auto &h: ch->in_room->history) {
        if (!ch->is_npc( ) && h.name == ch->getPC( )->getName( ))
            continue;

        PCharacter *pc = PCharacterManager::findPlayer( h.name );
        if (pc && (pc->invis_level > ch->get_trust( ) || pc->incog_level > ch->get_trust( )))
            continue;

        if (std::find( names.begin( ), names.end( ), h.name ) == names.end( ))
            names.push_back( h.name );
    }

    if (names.empty( ))
        return false;

    DLString buf;
    for (auto &n: names) {
        if (!buf.empty( ))
            buf << ", ";
        buf << n;
    }

    ch->pecho( _("Ты чуешь здесь свежие следы: %s."), buf.c_str( ) );

    // Typed smell has already shown the room that the tracker sniffs.
    if (fManual)
        gsn_track->improve( ch, true );
    else
        // A hidden tracker stays hidden: only those who see the sniffer notice.
        for (Character *rch = ch->in_room->people; rch; rch = rch->next_in_room)
            if (rch != ch && rch->desc && rch->can_see( ch ))
                oldact(_("$c1 принюхивается."), ch, 0, rch, TO_VICT);

    return true;
}

/*---------------------------------------------------------------------------
 * smell 
 *--------------------------------------------------------------------------*/
static bool oprog_smell( Object *obj, Character *ch, char *argument )
{
    FENIA_CALL( obj, "Smell", "Cs", ch, argument );
    FENIA_NDX_CALL( obj, "Smell", "OCs", obj, ch, argument );
    return false;
}

static bool rprog_smell( Room *room, Character *ch, char *argument )
{
    FENIA_CALL( room, "Smell", "Cs", ch, argument );
    return false;
}

static bool mprog_smell( Character *victim, Character *ch, char *argument )
{
    FENIA_CALL( victim, "Smell", "Cs", ch, argument );
    FENIA_NDX_CALL( victim->getNPC( ), "Smell", "CCs", victim, ch, argument );
    return false;
}

static bool afprog_smell_affected(const AffectList &affList, SpellTarget::Pointer target, Character *sniffer, char *argument)
{
    bool rc = false;
    
    for (auto &paf: affList.findAllWithHandler()) 
        if (paf->type->getAffect() && paf->type->getAffect( )->onSmell(target, paf, sniffer))
            rc = true;

    return rc;
}

static bool afprog_smell( Character *victim, Character *sniffer, char *argument )
{
    return afprog_smell_affected(
            victim->affected, SpellTarget::Pointer(NEW, victim), sniffer, argument);
}

static bool afprog_smell( Object *obj, Character *sniffer, char *argument )
{
    return afprog_smell_affected(
            obj->affected, SpellTarget::Pointer(NEW, obj), sniffer, argument);
}

static bool afprog_smell( Room *room, Character *sniffer, char *argument )
{
    return afprog_smell_affected(
            room->affected, SpellTarget::Pointer(NEW, room), sniffer, argument);
}

CMDRUNP( smell )
{
    char arg[MAX_INPUT_LENGTH];
    Object *obj;
    Character *victim;
    XMLStringAttribute::Pointer attr;

    argument = one_argument( argument, arg );

    /*
     * Smell room:
     * - room onSmell trigger, if returns true, overrides index data property
     * - smells from all affects are shown next (onSmellRoom)
     */
    if (!arg[0] || arg_is_strict(arg, "room")) {
        bool rc = false;

        oldact(_("Ты нюхаешь воздух."), ch, 0, 0, TO_CHAR);
        oldact(_("$c1 принюхивается."), ch, 0, 0, TO_ROOM);

        if (rprog_smell( ch->in_room, ch, argument ))
            rc = true;

        if (!rc) {
            auto &smell = ch->in_room->pIndexData->smell;
            if (!smell.emptyValues()) {
                ch->pecho(smell);
                rc = true;
            }
        }

        rc = afprog_smell( ch->in_room, ch, argument ) || rc;
        rc = smell_tracks( ch, true ) || rc;

        if (!rc)
            ch->pecho(_("Вокруг пахнет вполне обычно."));

        return;
    }

    if (arg_is_strict(arg, "desc")) {
        if (ch->is_npc( ))
            return;
        
        attr = ch->getPC( )->getAttributes( ).getAttr<XMLStringAttribute>( "smell" );

        if (!argument[0]) {
            if (attr && !attr->getValue( ).empty( ))
                ch->pecho(_("Ты пахнешь:\n\r%s"), attr->getValue( ).c_str( ) ); 
            else
                ch->pecho(_("Ты ничем особенным не пахнешь."));
            return;
        }

        if (arg_is_strict(argument, "clear")) {
            attr->setValue( "" );
            ch->pecho( _("Теперь ты никак не пахнешь.") );
            return;
        }

        if (arg_is_help( argument )) {
            ch->pecho( _("Используй 'smell description <строка>' для установки запаха\n\r"
                         "или 'smell description clear' для его очистки.") );
            return;
        }
        
        attr->setValue( argument );
        ch->pecho(_("Теперь ты будешь пахнуть так:\n\r%s"), argument );
        return;
    }

    /*
     * Smell item:
     * - item onSmell trigger, if returns true, overrides index data property
     * - liquid smell is shown next
     * - smells from all affects are shown next (onSmellObj)
     */
    if ( ( obj = get_obj_wear_carry( ch, arg, 0 ) ) 
         || ( obj = get_obj_room( ch, arg ) ))
    {
        bool rc = false;

        oldact(_("Ты нюхаешь $o4."), ch, obj, 0, TO_CHAR);
        oldact(_("$c1 нюхает $o4."), ch, obj, 0, TO_ROOM);

        if (oprog_smell( obj, ch, argument ))
            rc = true;
        
        if (!rc && !obj->pIndexData->smell.emptyValues( )) {
            ch->pecho( obj->pIndexData->smell );
            rc = true;
        }

        if (obj->item_type == ITEM_DRINK_CON && obj->value1() > 0) {
            Liquid *liq = liquidManager->find(obj->value2());
            if (oprog_smell_liquid(liq, ch))
                rc = true;
        }

        rc = afprog_smell( obj, ch, argument ) || rc;
        
        if (!rc)
            ch->pecho(_("Пахнет вполне обычно."));

        return;
    }

    /*
     * Smell char:
     * - char onSmell trigger, if returns true, overrides index data property or player's config
     * - smells from all affects are shown next (onSmellChar)
     */
    if (( victim = get_char_room( ch, arg ) )) {
        bool rc = false;

        if (ch == victim) {
            oldact(_("Ты обнюхиваешь себя."), ch, 0, 0, TO_CHAR);
            oldact(_("$c1 обнюхивает себя."), ch, 0, 0, TO_ROOM);
        } else {
            oldact(_("Ты обнюхиваешь $C4."), ch, 0, victim, TO_CHAR);
            oldact(_("$c1 обнюхивает $C4."), ch, 0, victim, TO_NOTVICT);
            oldact(_("$c1 обнюхивает тебя."), ch, 0, victim, TO_VICT);
        }

        if (!( rc = mprog_smell( victim, ch, argument ) )) {
            if (victim->is_npc( )) {
                if (!victim->getNPC( )->pIndexData->smell.emptyValues( )) {
                    ch->pecho( victim->getNPC( )->pIndexData->smell );
                    rc = true;
                }
            } 
            else {
                attr = victim->getPC( )->getAttributes( ).findAttr<XMLStringAttribute>( "smell" );
                if (attr && !attr->getValue( ).empty( )) {
                    ch->pecho( attr->getValue( ) );
                    rc = true;
                }
            }
        }


        rc = afprog_smell( victim, ch, argument ) || rc;
        
        if (!rc)
            ch->pecho(_("Пахнет вполне обычно."));

        return;
    }

    oldact(_("Ты не видишь здесь этого."), ch, 0, 0, TO_CHAR);
}        


