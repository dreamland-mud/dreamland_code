/* $Id: act.h,v 1.1.2.4 2008/07/26 19:07:04 rufina Exp $
 *
 * ruffina, 2004
 */
#ifndef __ACT_H__
#define __ACT_H__

#include <stdarg.h>
#include <sstream>
#include <list>
#include <map>

#include "dlstring.h"
#include "multimessage.h"

using namespace std;

class Character;
class NPCharacter;
class PCharacter;
class Descriptor;
class Object;
class PCMemoryInterface;

/*
 * A druid's spirit after 'we are one': a mortal rides a mob, and their body
 * stays behind with no connection. An immortal's switch is left as it was.
 */

// The mortal riding this mob, or null.
PCharacter * mob_rider( Character *ch );

// The mob a mortal's left-behind body is ridden through, or null.
NPCharacter * rider_mob( Character *ch );

// The connection that reads ch's output: their own, or for a body left
// behind, the ridden mob's (Kit 2026-12-08). Null when nobody reads it.
Descriptor * reader_desc( Character *ch );

// mudtags flags for ch's text read through d: none for ch's own connection,
// else web or telnet markup as d's client needs.
int reader_markup( Character *ch, Descriptor *d );

// A room broadcast skips `to' when its rider gets the line anyway: `to' is
// the body left behind and its spirit stands in the room, or `to' is the
// spirit and its body is the actor ch or the target vch (their own line is
// routed to the rider). ch and vch must be real characters or null: never
// pass an oldact argument through unchecked (it may be a string or object).
bool rider_has_line( Character *to, Character *ch = 0, Character *vch = 0 );

// An area broadcast skips a body whose spirit is in the same area.
bool heard_by_rider_in_area( Character *to );

/*
 * TO types for act.
 */
enum {
    TO_NOBODY = -1,
    TO_ROOM,
    TO_NOTVICT,
    TO_VICT,
    TO_CHAR,
    TO_ALL,
    TO_MAX
};

/*--------------------------------------------------------------------------
 * 'act' interface functions 
 *--------------------------------------------------------------------------*/
void oldact( const char *format, Character *ch, 
          const void *arg1, const void *arg2, int type );

void oldact_p( const char *format, Character *ch,
            const void *arg1, const void *arg2, int type, int min_pos );

/** Convert legacy `$`-act codes ($n/$e/$s/...) into the `%`-format the
 *  MsgFormatter consumes. Defined in act.cpp; declared here so the MultiMessage
 *  output path (character.cpp) can run it per resolved language. */
DLString act_to_fmt(const char *s);

/* Trilinguality (Trello 2594, Phase 4): MultiMessage overloads. The format is
 * resolved per recipient in the viewer's language (RU/untranslated -> source
 * literal, byte-identical to the const char* path). oldact sets the act-code
 * flag so act_to_fmt runs per language. */
void oldact( const MultiMessage &format, Character *ch,
          const void *arg1, const void *arg2, int type );
void oldact_p( const MultiMessage &format, Character *ch,
            const void *arg1, const void *arg2, int type, int min_pos );

/*--------------------------------------------------------------------------
 * new fmt functions
 *--------------------------------------------------------------------------*/
DLString fmt(Character *to, const char *fmt, ...);
DLString fmt(Character *to, const MultiMessage &fmt, ...);
DLString vfmt(Character *to, const char *format, va_list av);

/* Trilinguality (Trello 2594): render a MultiMessage in a FIXED language, for a
 * sink that has no recipient Character -- Discord=EN, Telegram=RU. Picks the
 * format in `lang` and, via a ForcedViewerLang scope, resolves declined names
 * (%C/%O/%K) in `lang` too. Distinct name (not an `fmt` overload) so `fmt(0,
 * MM, ...)` stays an unambiguous NULL-Character* call. */
DLString fmtLang(lang_t lang, const MultiMessage &fmt, ...);

/*--------------------------------------------------------------------------
 * tell-like output 
 *--------------------------------------------------------------------------*/
void tell_raw( Character *ch, NPCharacter *talker, const char *format, ... );
void say_act( Character *, Character *, const char *, const void *arg = 0 );
void tell_act( Character *, Character *, const char *, const void *arg = 0 );
void tell_dim( Character *, Character *, const char *, const void *arg = 0 );
void tell_fmt( const char *, ... );
void say_fmt( const char *, ... );

/* Trilinguality (Trello 2594): MultiMessage overloads localize the speech frame
 * per recipient. The const char* twins keep the RU frame, so unwrapped callers
 * stay byte-identical -- only a _()-wrapped msg gets a localized frame. */
void say_act( Character *, Character *, const MultiMessage &, const void *arg = 0 );
void tell_act( Character *, Character *, const MultiMessage &, const void *arg = 0 );
void tell_dim( Character *, Character *, const MultiMessage &, const void *arg = 0 );
void tell_fmt( const MultiMessage &, ... );
void tell_raw( Character *ch, NPCharacter *talker, const MultiMessage &format, ... );
/* say_fmt broadcasts to the whole room (many recipients, differing langs) with
 * no single listener anchor, so it composes the frame+content in all three
 * languages into an explicit MultiMessage and lets vecho(MM) resolve per
 * recipient. */
void say_fmt( const MultiMessage &, ... );
/* yell_fmt: a mob or player yell heard across the area, in the yell channel's
 * frame, resolved per listener. First vararg is the yeller (%1 in content). */
void yell_fmt( const MultiMessage &, ... );

/** Display newbie hint message. */
void hint_fmt(Character *ch, const char *format, ...);

/** Output message to mob's master. */
void echo_master(Character *ch, const char *format, ...);

/** Output messages only if target character satisfies a condition. */
void echo_char(Character *ch, bool (Character *), const char *format, ...);
void echo_room(Character *ch, bool (Character *), const char *format, ...);
void echo_notvict(Character *ch, Character *victim, bool (Character *), const char *format, ...);

/* Trilinguality (Trello 2594): MultiMessage overloads of the above, so `_()`
 * wrapped calls resolve per recipient. Additive -- MultiMessage never converts
 * to/from const char*, so const char* callers keep their overload. */
void hint_fmt(Character *ch, const MultiMessage &format, ...);
void echo_master(Character *ch, const MultiMessage &format, ...);
void echo_char(Character *ch, bool (Character *), const MultiMessage &format, ...);
void echo_room(Character *ch, bool (Character *), const MultiMessage &format, ...);
void echo_notvict(Character *ch, Character *victim, bool (Character *), const MultiMessage &format, ...);


/** Output given list of values in N columns of particular width. */
DLString print_columns(const list<DLString> &names, int width, int columns);

#endif
