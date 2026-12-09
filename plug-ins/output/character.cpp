/* $Id$
 *
 * ruffina, 2004
 */
#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "npcharacter.h"
#include "pcharacter.h"
#include "room.h"

#include "act.h"
#include "colour.h"
#include "mudtags.h"
#include "descriptor.h"
#include "def.h"


/****************************************************************************
 * text output 
 ****************************************************************************/
void Character::send_to( const DLString& txt )
{
    send_to( txt.c_str( ) );
}

void Character::send_to( ostringstream &stream )
{
    send_to( stream.str( ).c_str( ) );
}

bool heard_by_rider( Character *to )
{
    NPCharacter *mob = rider_mob( to );
    return mob && mob->in_room == to->in_room;
}

bool heard_by_rider_in_area( Character *to )
{
    NPCharacter *mob = rider_mob( to );
    return mob && mob->in_room && to->in_room
        && mob->in_room->area == to->in_room->area;
}

/*
 * Write to one char with color. A body left behind for a spirit is read
 * through the spirit's connection, marked up for it (web or telnet).
 */
void Character::send_to( const char *txt )
{
    ostringstream out;
    Descriptor *d = reader_desc( this );

    if (!txt || !d)
        return;

    mudtags_convert( txt, out, TAGS_CONVERT_VIS|TAGS_CONVERT_COLOR, d == desc ? this : d->character );
    d->send( out.str( ).c_str( ) );
}

void Character::vpecho( const char *f, va_list av)
{
    DLString r;

    if (( r = vfmt(this, f, av) ).empty( ))
        return;

    r += "\r\n";
    send_to( r );
}

/* Trilinguality (Trello 2594): pecho is single-recipient, so resolve the
 * MultiMessage against `this' up front (RU fallback -> byte-identical). */
void Character::vpecho( const MultiMessage &f, va_list av )
{
    vpecho(f.getMessage(this).c_str(), av);
}

void Character::pecho( const DLString &line )
{
    if (!line.empty()) {
        ostringstream buf;
        buf << line << endl;
        send_to(buf);
    }
}

void Character::pecho(const XMLMultiString &line)
{
    // Resolve the trilingual line in the recipient's language, with the
    // getForLang RU->EN fallback for empty slots. Previously hardcoded
    // LANG_DEFAULT, so a viewer with EN/UA config still saw the RU text of
    // any smell/sound/etc. passed as an XMLMultiString.
    pecho(line.getForLang(viewerLang(this)));
}


void Character::pecho( const char *f, ... )
{
    va_list av;

    va_start(av, f);
    vpecho(f, av);
    va_end(av);
}

void Character::pecho( int pos, const char *f, ... )
{
    if (position >= pos) {
        va_list av;

        va_start(av, f);
        vpecho(f, av);
        va_end(av);
    }
}

void Character::recho( int pos, const char *f, ... )
{
    va_list av;
    
    va_start(av, f);
    vecho( pos, TO_ROOM, NULL, f, av ); 
    va_end(av);
}

void Character::recho( const char *f, ... )
{
    va_list av;
    
    va_start(av, f);
    vecho( POS_RESTING, TO_ROOM, NULL, f, av ); 
    va_end(av);
}

void Character::recho( Character *vch, const char *f, ... )
{
    va_list av;
    
    va_start(av, f);
    vecho( POS_RESTING, TO_NOTVICT, vch, f, av ); 
    va_end(av);
}

void Character::echo( int pos, int type, Character *vch, const char *f, ... )
{
    va_list av;
    
    va_start(av, f);
    vecho( pos, type, vch, f, av ); 
    va_end(av);
}

void Character::vecho( int pos, int type, Character *vch, const char *f, va_list av )
{
    vecho(pos, type, vch, f, av, [](Character *target){ return true; });
}

void Character::vecho( int pos, int type, Character *vch, const char *f, va_list av, bool (needsOutput)(Character *) )
{

    Character *to;
    typedef map<Character *, DLString> Targets;
    Targets targets;
    DLString r;

    if(in_room == NULL)
        return;
    
    if (type == TO_NOBODY)
        return;
    
    to = in_room->people;
    
    if (type == TO_VICT) {
        if (!vch || !vch->in_room)
            return;

        to = vch->in_room->people;
    }
    
    for ( ; to; to = to->next_in_room) {
        if (to->position < pos)
            continue;

        if (type == TO_CHAR && to != this)
            continue;

        if (type == TO_VICT && (to != vch || to == this))
            continue;

        if (type == TO_ROOM && to == this)
            continue;

        if (type == TO_NOTVICT && (to == vch || to == this))
            continue;

        if (type != TO_VICT && type != TO_CHAR)
            if (!to->can_sense( this ) || (vch && !to->can_sense( vch )))
                continue;

        if (type != TO_VICT && type != TO_CHAR && heard_by_rider( to ))
            continue;
        
        if (!needsOutput(to))
            continue;

        if (( r = vfmt(to, f, av) ).empty( ))
            continue;
        
        r << "\r\n";
        targets[to] = r;
        to->send_to( r );
    }
}

/****************************************************************************
 * Trilinguality (Trello 2594, Phase 4) -- MultiMessage output overloads.
 * They mirror the const char* versions above; the only difference is that the
 * format is resolved per recipient via MultiMessage::getMessage(lang) before
 * vfmt. RU / not-yet-translated resolves to the source literal, so a wrapped
 * site is byte-identical to the unwrapped one. The vecho recipient-filter below
 * is copied verbatim from the const char* vecho -- keep the two in sync (a
 * later refactor can share the loop once this path is proven live).
 ****************************************************************************/
void Character::pecho( const MultiMessage &f, ... )
{
    va_list av;

    va_start(av, f);
    vpecho(f.getMessage(this).c_str(), av);
    va_end(av);
}

void Character::pecho( int pos, const MultiMessage &f, ... )
{
    if (position >= pos) {
        va_list av;

        va_start(av, f);
        vpecho(f.getMessage(this).c_str(), av);
        va_end(av);
    }
}

void Character::recho( int pos, const MultiMessage &f, ... )
{
    va_list av;

    va_start(av, f);
    vecho( pos, TO_ROOM, NULL, f, av );
    va_end(av);
}

void Character::recho( const MultiMessage &f, ... )
{
    va_list av;

    va_start(av, f);
    vecho( POS_RESTING, TO_ROOM, NULL, f, av );
    va_end(av);
}

void Character::recho( Character *vch, const MultiMessage &f, ... )
{
    va_list av;

    va_start(av, f);
    vecho( POS_RESTING, TO_NOTVICT, vch, f, av );
    va_end(av);
}

void Character::echo( int pos, int type, Character *vch, const MultiMessage &f, ... )
{
    va_list av;

    va_start(av, f);
    vecho( pos, type, vch, f, av );
    va_end(av);
}

void Character::vecho( int pos, int type, Character *vch, const MultiMessage &mm, va_list av )
{
    Character *to;
    DLString r;
    DLString slot[LANG_MAX];                       // per-language resolved format
    bool done[LANG_MAX] = { false, false, false }; // which slots are computed

    if(in_room == NULL)
        return;

    if (type == TO_NOBODY)
        return;

    to = in_room->people;

    if (type == TO_VICT) {
        if (!vch || !vch->in_room)
            return;

        to = vch->in_room->people;
    }

    for ( ; to; to = to->next_in_room) {
        if (to->position < pos)
            continue;

        if (type == TO_CHAR && to != this)
            continue;

        if (type == TO_VICT && (to != vch || to == this))
            continue;

        if (type == TO_ROOM && to == this)
            continue;

        if (type == TO_NOTVICT && (to == vch || to == this))
            continue;

        if (type != TO_VICT && type != TO_CHAR)
            if (!to->can_sense( this ) || (vch && !to->can_sense( vch )))
                continue;

        if (type != TO_VICT && type != TO_CHAR && heard_by_rider( to ))
            continue;

        lang_t lg = viewerLang(to);
        if (!done[lg]) {
            // oldact-origin messages carry $-codes -> act_to_fmt per language.
            if (mm.hasActCodes())
                slot[lg] = act_to_fmt(mm.getMessage(lg).c_str());
            else
                slot[lg] = mm.getMessage(lg);
            done[lg] = true;
        }

        if (( r = vfmt(to, slot[lg].c_str(), av) ).empty( ))
            continue;

        r << "\r\n";
        to->send_to( r );
    }
}

/* Trilinguality (Trello 2594): the MultiMessage vecho above plus the
 * needsOutput recipient filter, mirroring the const char* predicate vecho.
 * Kept a verbatim copy (per the note above) so the two MultiMessage vecho
 * paths stay in sync; unblocks echo_char/echo_room/echo_notvict. */
void Character::vecho( int pos, int type, Character *vch, const MultiMessage &mm, va_list av, bool (needsOutput)(Character *) )
{
    Character *to;
    DLString r;
    DLString slot[LANG_MAX];                       // per-language resolved format
    bool done[LANG_MAX] = { false, false, false }; // which slots are computed

    if(in_room == NULL)
        return;

    if (type == TO_NOBODY)
        return;

    to = in_room->people;

    if (type == TO_VICT) {
        if (!vch || !vch->in_room)
            return;

        to = vch->in_room->people;
    }

    for ( ; to; to = to->next_in_room) {
        if (to->position < pos)
            continue;

        if (type == TO_CHAR && to != this)
            continue;

        if (type == TO_VICT && (to != vch || to == this))
            continue;

        if (type == TO_ROOM && to == this)
            continue;

        if (type == TO_NOTVICT && (to == vch || to == this))
            continue;

        if (type != TO_VICT && type != TO_CHAR)
            if (!to->can_sense( this ) || (vch && !to->can_sense( vch )))
                continue;

        if (type != TO_VICT && type != TO_CHAR && heard_by_rider( to ))
            continue;

        if (!needsOutput(to))
            continue;

        lang_t lg = viewerLang(to);
        if (!done[lg]) {
            // oldact-origin messages carry $-codes -> act_to_fmt per language.
            if (mm.hasActCodes())
                slot[lg] = act_to_fmt(mm.getMessage(lg).c_str());
            else
                slot[lg] = mm.getMessage(lg);
            done[lg] = true;
        }

        if (( r = vfmt(to, slot[lg].c_str(), av) ).empty( ))
            continue;

        r << "\r\n";
        to->send_to( r );
    }
}


