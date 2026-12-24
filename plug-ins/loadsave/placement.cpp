/* $Id$
 *
 * ruffina, 2004
 */
#include "loadsave.h"
#include "save.h"
#include "instances.h"

#include "affect.h"
#include "outofband.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "object.h"
#include "room.h"

#include "dreamland.h"
#include "roomutils.h"
#include "act.h"
#include "merc.h"

#include "vnum.h"
#include "xmlattributevisited.h"
#include "def.h"
#include "l10n.h"

WEARLOC(none);
WEARLOC(light);
void limit_timestamp( Object *obj, Character *ch );

/*
 * Move a char out of a room.
 */
void char_from_room( Character *ch )
{
        if ( ch->in_room == 0 )
        {
                bug( "Char_from_room: 0.", 0 );
                return;
        }

        if (!ch->is_npc() && !ch->is_immortal())
        {
                --ch->in_room->area->nplayer;
        }

        instance_note_from( ch );

        if ( ch->death_ground_delay > 0 )
        {
                ch->death_ground_delay = 0;
                ch->trap.clear( );
        }

        ch->in_room->updateLight();

        if ( ch == ch->in_room->people )
        {
                ch->in_room->people = ch->next_in_room;
        }
        else
        {
                Character *prev;

                for ( prev = ch->in_room->people; prev; prev = prev->next_in_room )
                {
                        if ( prev->next_in_room == ch )
                        {
                                prev->next_in_room = ch->next_in_room;
                                break;
                        }
                }

                if ( prev == 0 )
                        bug( "Char_from_room: ch not found.", 0 );
        }

        // Charmed mobs too: one that waited here uncharmed after its master
        // quit is still in this room's file, and a stale copy there would load
        // next to its saved/charmed one at boot.
        if ( ch->is_npc( ) )
        {
                save_mobs( ch->in_room );
        }

//      outOfBandManager->run("mobListUpdate", MobListUpdateArgs(ch->desc));

        ch->in_room      = 0;
        ch->next_in_room = 0;
        ch->on              = 0;  /* sanity check! */
}



/*
 * Move a char into a room.
 */
void char_to_room( Character *ch, Room *pRoomIndex )
{
        Character *pop;
        int cnt = 0;

        if ( pRoomIndex == 0 )
        {
                Room *room;

                bug( "Char_to_room: 0.", 0 );
        
                if ((room = get_room_instance(ROOM_VNUM_TEMPLE)) != 0)
                        char_to_room(ch,room);
        
                return;
        }

        for(pop = pRoomIndex->people;
                        pop;
                        pop = pop->next_in_room, cnt++ );
        
        if( cnt > 0 )
                cnt = number_range(0, cnt);

        ch->in_room                                        = pRoomIndex;

        if( cnt > 0 )
        {
                pop = pRoomIndex->people;

                while( --cnt )
                        pop = pop->next_in_room;

                ch->next_in_room = pop->next_in_room;
                pop->next_in_room = ch;
        }
        else
        {
                ch->next_in_room                = pRoomIndex->people;
                pRoomIndex->people        = ch;
        }

        if (!ch->is_npc() && !ch->is_immortal())
        {
                // Every room ever entered, for the "every room" achievement.
                // getAttr casts to null over a same-named attribute of another type.
                XMLAttributeVisited::Pointer visited =
                        ch->getPC()->getAttributes().getAttr<XMLAttributeVisited>("visited");
                if (visited)
                        visited->visit(pRoomIndex->vnum);

                if (ch->in_room->area->empty)
                {
                        ch->in_room->area->empty = false;
                        ch->in_room->area->age = 0;
                }
                ++ch->in_room->area->nplayer;
        }

        ch->in_room->updateLight();

        instance_note_to( ch );

        if ( ch->is_npc( )
                && !IS_CHARMED(ch)  )
        {
                save_mobs( pRoomIndex );
        }

        outOfBandManager->run("charToRoom", CharToRoomArgs(ch->desc));
//      outOfBandManager->run("mobListUpdate", MobListUpdateArgs(ch->desc));
}


/*
 * Give an obj to a char.
 */
void obj_to_char( Object *obj, Character *ch )
{
        obj->next_content         = ch->carrying;
        ch->carrying         = obj;
        obj->carried_by         = ch;
        obj->in_room         = 0;
        obj->in_obj                 = 0;
        // A pocket only means something inside a container. A carried item
        // with a stale one is hidden from 'inventory' and, once put into a
        // bag without naming a pocket, from a plain 'get' too.
        obj->pocket = "";
        ch->carry_number        += obj->getNumber( );
        ch->carry_weight        += obj->getWeight( );

        if ( ch->is_npc( )
                && !IS_CHARMED(ch)
                && ch->in_room != 0 )
        {
                save_mobs( ch->in_room );
        }

        limit_timestamp( obj, ch );
}

/*
 * Take an obj from its character.
 */
void obj_from_char( Object *obj )
{
        Character *ch;

        if ( ( ch = obj->carried_by ) == 0 )
        {
                bug( "Obj_from_char: null ch.", 0 );
                return;
        }
        
        obj->wear_loc->unequip( obj );

        if ( ch->carrying == obj )
        {
                ch->carrying = obj->next_content;
        }
        else
        {
                Object *prev;

                for ( prev = ch->carrying; prev != 0; prev = prev->next_content )
                {
                        if ( prev->next_content == obj )
                        {
                                prev->next_content = obj->next_content;
                                break;
                        }
                }

                if ( prev == 0 )
                        bug( "Obj_from_char: obj not in list.", 0 );
        }

        obj->carried_by                = 0;
        obj->wear_loc                        = wear_none;
        obj->next_content        = 0;
        ch->carry_number        -= obj->getNumber( );
        ch->carry_weight        -= obj->getWeight( );

        if ( ch->is_npc( )
                && !IS_CHARMED(ch)
                && ch->in_room != 0 )
        {
                save_mobs( ch->in_room );
        }


        return;
}


/*
 * Move an obj out of a room.
 */
void obj_from_room( Object *obj )
{
        Room *in_room;
        Character *ch;

        if ( ( in_room = obj->in_room ) == 0 )
        {
                bug( "obj_from_room: 0.", 0 );
                return;
        }

        for (ch = in_room->people; ch != 0; ch = ch->next_in_room)
                if (ch->on == obj)
                        ch->on = 0;

        if ( obj == in_room->contents )
        {
                in_room->contents = obj->next_content;
        }
        else
        {
                Object *prev;

                for ( prev = in_room->contents; prev; prev = prev->next_content )
                {
                        if ( prev->next_content == obj )
                        {
                                prev->next_content = obj->next_content;
                                break;
                        }
                }

                if ( prev == 0 )
                {
                        bug( "Obj_from_room: obj not found.", 0 );
                        return;
                }
        }

        Room * pRoomIndex = obj->in_room;

        obj->in_room      = 0;
        obj->next_content = 0;

        // Off the floor: the lost and found grace starts over (updates/update.cpp).
        if (!obj->getProperty( "lostFoundSince" ).empty( ))
            obj->removeProperty( "lostFoundSince" );

        // Brought up from the bottom or out of the ground.
        if (!obj->getHiding( ).empty( ))
            obj->unhide( );

        if (obj->item_type == ITEM_LIGHT)
            pRoomIndex->updateLight();

        if (!IS_SET(obj->extra_flags, ITEM_NOSAVEDROP))
            save_items( pRoomIndex );

        return;
}

/*
 * Move an obj into a room.
 */
void obj_to_room( Object *obj, Room *pRoomIndex )
{
        obj->next_content = pRoomIndex->contents;
        pRoomIndex->contents = obj;
        obj->in_room = pRoomIndex;
        obj->carried_by = 0;
        obj->in_obj = 0;
        obj->wear_loc = wear_none;
        obj->water_float = -2;

        if (obj->item_type == ITEM_LIGHT)
            pRoomIndex->updateLight();

        if (!IS_SET(obj->extra_flags, ITEM_NOSAVEDROP))
            save_items( pRoomIndex );
}



// The outermost container holding obj (obj itself when it is not inside one).
// Only that one can be carried, so it is the only carry weight to keep right.
static Object * outermost_container( Object *obj )
{
    while (obj->in_obj != 0)
        obj = obj->in_obj;
    return obj;
}

// Carry weight changes by exactly what the outermost container's getWeight()
// changes by, so nested weight multipliers and their rounding match it.
static int carried_weight( Object *top )
{
    return top->carried_by != 0 ? top->getWeight( ) : 0;
}

static void carry_weight_update( Object *top, int before )
{
    if (top->carried_by != 0)
        top->carried_by->carry_weight += top->getWeight( ) - before;
}

/*
 * Move an object into an object.
 */
void obj_to_obj( Object *obj, Object *obj_to )
{
        Object *top = outermost_container( obj_to );
        int before = carried_weight( top );

        obj->next_content                = obj_to->contains;
        obj_to->contains                = obj;
        obj->in_obj                        = obj_to;
        obj->in_room                = 0;
        obj->carried_by                = 0;

        // Only a container with pockets has a use for one. A stale pocket
        // left in a plain bag hides the item from both a plain 'get' and
        // 'get item bag:pocket' (which a pocketless bag refuses).
        if (obj_to->item_type != ITEM_CONTAINER
            || !IS_SET( obj_to->value1( ), CONT_WITH_POCKETS ))
                obj->pocket = "";

        if (IS_PIT(obj_to))
                obj->cost = 0;

        carry_weight_update( top, before );

        save_items_at_holder( obj );

        return;
}

void obj_set_weight( Object *obj, int weight )
{
    int delta = weight - obj->weight;

    if (delta == 0)
        return;

    Object *top = outermost_container( obj );
    int before = carried_weight( top );

    obj->weight = weight;

    carry_weight_update( top, before );
}

void obj_to_obj_random( Object *item, Object *obj_to )
{
    Object *obj, *obj_prev = 0;
    int n = number_range( 2, 13 );
    
    for (obj = obj_to->contains; obj && --n; obj = obj->next_content)
        obj_prev = obj;
    
    if (obj) {
        obj_prev->next_content = item;
        item->next_content = obj;
        item->in_obj = obj_to;
    }
    else
        obj_to_obj( item, obj_to );
}            
        
/*
 * Move an object out of an object.
 */
void obj_from_obj( Object *obj )
{
        Object *obj_from;

        if ( ( obj_from = obj->in_obj ) == 0 )
        {
                bug( "Obj_from_obj: null obj_from.", 0 );
                return;
        }

        Object *u_obj = obj_from;
        Object *top = outermost_container( obj_from );
        int before = carried_weight( top );

        if ( obj == obj_from->contains )
        {
                obj_from->contains = obj->next_content;
        }
        else
        {
                Object *prev;

                for ( prev = obj_from->contains; prev; prev = prev->next_content )
                {
                        if ( prev->next_content == obj )
                        {
                                prev->next_content = obj->next_content;
                                break;
                        }
                }

                if ( prev == 0 )
                {
                        bug( "Obj_from_obj: obj not found.", 0 );
                        return;
                }
        }

        obj->next_content = 0;
        obj->in_obj       = 0;
        obj->pocket = "";

        carry_weight_update( top, before );

        save_items_at_holder( u_obj );

        return;
}


/*
 * Vampiric graves
 */
void extract_grave( Character *ch ) 
{
    Object *grave = get_obj_world_unique( OBJ_VNUM_GRAVE, ch );

    if (grave)
        extract_obj( grave );
}

void undig( Character *ch ) 
{
    if (!DIGGED(ch)) 
        return;
    
    REMOVE_BIT(ch->act, PLR_DIGGED);
    char_from_room( ch ); 
    char_to_room( ch, ch->was_in_room ); 
    ch->was_in_room = 0; 
    ch->ambushing.clear();

    // Digging out is usually forced by a hit (damage.cpp), so come up on your feet.
    if (ch->position < POS_STANDING)
        ch->position = POS_STANDING;

    oldact_p(_("Ты выкапываешься из земли."), ch, 0, 0, TO_CHAR, POS_DEAD);
    oldact(_("Земля шевелится, и $c1 выкапывается из своей могилы."), ch, 0, 0, TO_ROOM); 
    extract_grave( ch );
}

void undig_earthquake( Character *ch ) 
{
    if (!DIGGED(ch)) 
        return;
    
    REMOVE_BIT(ch->act, PLR_DIGGED);
    char_from_room( ch ); 
    char_to_room( ch, ch->was_in_room ); 
    ch->was_in_room = 0; 
    ch->ambushing.clear();

    oldact_p(_("Землятрясение заставляет тебя выбраться из могилы."), ch, 0, 0, TO_CHAR, POS_DEAD); 
    oldact(_("Земля раскалывается, обнаруживая лежавш$gое|его|ую в ней $c2!"), ch, 0, 0, TO_ROOM); 
    extract_grave( ch );
}

/*
 * global list of objects
 */
void obj_from_list( Object *obj )
{
    if (obj->prev) {
        obj->prev->next = obj->next;
    } else {
        object_list = obj->next;
    }
    
    if (obj->next) {
        obj->next->prev = obj->prev;
    }

    obj->next = 0;
    obj->prev = 0;
}

void obj_to_list( Object *obj )
{
    if (object_list) {
        object_list->prev = obj;
    }

    obj->next                = object_list;
    object_list                = obj;
    obj->prev                = 0;
}

/*
 * global list of characters
 */
void char_to_list( Character *ch, Character **list )
{
    if (*list) {
        (*list)->prev = ch;
    }

    ch->next = *list;
    *list    = ch;
    ch->prev = 0;
}

void char_from_list( Character *ch, Character **list )
{
    if (ch->prev) {
        ch->prev->next = ch->next;
    } else {
        *list = ch->next;
    }
    
    if (ch->next) {
        ch->next->prev = ch->prev;
    }

    ch->next = 0;
    ch->prev = 0;
}

void strip_camouflage( Character *ch )
{
    if ( IS_AFFECTED( ch, AFF_CAMOUFLAGE ) )
    {
            bool showMessages = ch->affected.findAllWithBits(&affect_flags, AFF_CAMOUFLAGE).empty();
            affect_bit_strip(ch, &affect_flags, AFF_CAMOUFLAGE, true);
            REMOVE_BIT(ch->affected_by, AFF_CAMOUFLAGE);
            ch->ambushing.clear();

            // TODO remove messages once camouflage is added via an affect.
            if (showMessages) {
                ch->pecho(_("Ты выходишь из своего укрытия."));
                oldact(_("$c1 выходит из $s укрытия."), ch, 0, 0,TO_ROOM);
            }
    }
}

void strip_sneak(Character *ch)
{
    if (IS_AFFECTED(ch, AFF_SNEAK))
    {
        bool showMessage = ch->affected.findAllWithBits(&affect_flags, AFF_SNEAK).empty();
        affect_bit_strip(ch, &affect_flags, AFF_SNEAK, true);
        REMOVE_BIT(ch->affected_by, AFF_SNEAK);

        // affect_bit_strip only walks ch->affected, so a sneak granted by worn
        // equipment (or a mob's innate bit) has nothing to strip and prints
        // nothing, while REMOVE_BIT drops it anyway -- it just vanished silently.
        // The sneak wearoff is self-only: nobody else can tell you started
        // walking noisily. TODO remove once sneak-from-item becomes an affect.
        if (showMessage)
            ch->pecho(_("Ты чувствуешь, что снова производишь слишком много шума при ходьбе."));
    }
}

void strip_hide_and_fade(Character *ch)
{
    if (IS_AFFECTED(ch, AFF_HIDE | AFF_FADE))
    {
        bool showMessage = ch->affected.findAllWithBits(&affect_flags, AFF_HIDE|AFF_FADE).empty();
        affect_bit_strip(ch, &affect_flags, AFF_HIDE, true);
        affect_bit_strip(ch, &affect_flags, AFF_FADE, true);
        REMOVE_BIT(ch->affected_by, AFF_HIDE | AFF_FADE);

        // TODO remove messages and split this "if" block into two, once hide/fade become affects.
        if (showMessage) {
            ch->pecho(_("Ты выходишь из тени."));
            oldact(_("$c1 выходит из тени."), ch, 0, 0, TO_ROOM);
        }
    }
}

void strip_invisibility(Character *ch)
{
    if (IS_AFFECTED(ch, AFF_IMP_INVIS | AFF_INVISIBLE))
    {
        bool showMessage = ch->affected.findAllWithBits(&affect_flags, AFF_IMP_INVIS|AFF_INVISIBLE).empty();
        affect_bit_strip(ch, &affect_flags, AFF_IMP_INVIS, true);
        affect_bit_strip(ch, &affect_flags, AFF_INVISIBLE, true);
        REMOVE_BIT(ch->affected_by, AFF_INVISIBLE | AFF_IMP_INVIS);

        // For mobs, if invisibility is gained via a bit.
        if (showMessage) {
            oldact(_("Ты становишься видим$gо|ым|ой для окружающих."), ch, 0, 0, TO_CHAR);
            oldact(_("$c1 становится видим$gо|ым|ой для окружающих."), ch, 0, 0, TO_ROOM);
        }
    }
}

void strip_improved_invisibility(Character *ch)
{
   if (IS_AFFECTED(ch, AFF_IMP_INVIS)) {
        list<Affect *> owners = ch->affected.findAllWithBits(&affect_flags, AFF_IMP_INVIS);
        bool showMessage = owners.empty();

        // fade+ puts imp_invis on the fade affect itself: that one goes with
        // fade (strip_hide_and_fade), with its own "out of the shadows" line.
        list<int> typesToRemove;
        bool keptByFade = false;
        for (auto &paf: owners) {
            if (paf->bitvector & AFF_FADE)
                keptByFade = true;
            else
                typesToRemove.push_back(paf->type);
        }

        for (auto &type: typesToRemove)
            affect_strip(ch, type, true);

        if (keptByFade)
            return;

        REMOVE_BIT(ch->affected_by,  AFF_IMP_INVIS);

        // For mobs, if invisibility is gained via a bit.
        if (showMessage) {
            oldact(_("Ты становишься видим$gо|ым|ой для окружающих."), ch, 0, 0, TO_CHAR);
            oldact(_("$c1 становится видим$gо|ым|ой для окружающих."), ch, 0, 0, TO_ROOM);
        }        
    }
}

void check_camouflage( Character *ch, Room *to_room )
{
    if ( IS_AFFECTED(ch, AFF_CAMOUFLAGE)
            && !RoomUtils::isNature(to_room))
    {
            strip_camouflage( ch );
    }        
}

// Items deep water never takes: nopurge, limited, permanently owned (an owner
// and no decay timer), PC corpses, hover (they keep their own long descr on
// water) and prototypes with props.swim.never_sinks. Mirrors
// .tmp.object.canSink on the Fenia side, which handles the drop.
bool obj_never_sinks( Object *obj )
{
    if (IS_SET( obj->extra_flags, ITEM_NOPURGE ) || IS_SET( obj->extra_flags, ITEM_HOVER ))
        return true;

    if (obj->pIndexData->limit > 0 || obj->item_type == ITEM_CORPSE_PC)
        return true;

    if (obj->timer <= 0 && !obj->getOwner( ).empty( ))
        return true;

    const Json::Value &props = obj->pIndexData->props;
    if (!props.isObject( ) || !props.isMember( "swim" ))
        return false;

    const Json::Value &swim = props["swim"];
    return swim.isObject( ) && swim.isMember( "never_sinks" )
        && swim["never_sinks"].isConvertibleTo( Json::booleanValue )
        && swim["never_sinks"].asBool( );
}

// Contents that never sink float free of a container going down, at any depth.
static void obj_float_content( Object *obj, Room *room )
{
    Object *t_obj, *next_obj;

    for (t_obj = obj->contains; t_obj != 0; t_obj = next_obj) {
        next_obj = t_obj->next_content;

        if (obj_never_sinks( t_obj )) {
            obj_from_obj( t_obj );
            obj_to_room( t_obj, room );
        }
        else
            obj_float_content( t_obj, room );
    }
}

// Take a floating obj under water; the caller has shown it go. Through an open
// down exit into an underwater room it lands there in plain sight. Otherwise
// it lies hidden on the bottom of this room until somebody dives for it.
void obj_sink( Object *obj )
{
    Room *room = obj->in_room;

    if (!room || obj->extracted)
        return;

    obj_float_content( obj, room );

    EXIT_DATA *pexit = room->exit[DIR_DOWN];
    Room *below = pexit ? pexit->u1.to_room : 0;

    if (below && below != room
        && !IS_SET( pexit->exit_info, EX_CLOSED )
        && below->getSectorType( ) == SECT_UNDERWATER)
    {
        obj_from_room( obj );
        obj_to_room( obj, below );
        obj->water_float = -1;
        below->echo( POS_RESTING, MultiMessage(
            "%1$^O1 sink%1$ns| down from above and settle%1$ns| on the bottom.",
            "%1$^O1 опуска%1$nется|ются сверху на дно.",
            "%1$^O1 опуска%1$nється|ються згори на дно."), obj );
        return;
    }

    obj->hide( "sunk" );

    if (!IS_SET( obj->extra_flags, ITEM_NOSAVEDROP ))
        save_items( room );
}

// Move object content to the same level as obj used to be (e.g. inventory or floor or another container).
// Usually called before obj destruction.
void obj_dump_content(Object *obj)
{
    Object *next_obj, *t_obj;

    if (!obj->contains)
        return;

    dreamland->removeOption(DL_SAVE_OBJS);

    for (t_obj = obj->contains; t_obj != 0; t_obj = next_obj) {
        next_obj = t_obj->next_content;

        obj_from_obj(t_obj);

        if (obj->in_room != 0)
            obj_to_room(t_obj, obj->in_room);
        else if (obj->carried_by != 0)
            obj_to_char(t_obj, obj->carried_by);
        else if (obj->in_obj)
            obj_to_obj(t_obj, obj->in_obj);
        else
            extract_obj(t_obj);
    }

    dreamland->resetOption(DL_SAVE_OBJS);

    save_items(obj->getRoom());
}
