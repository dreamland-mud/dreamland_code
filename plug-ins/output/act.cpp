/* $Id: act.cpp,v 1.1.2.18 2010-08-24 20:26:47 rufina Exp $
 *
 * ruffina, 2004
 * 'act' format from DreamLand 2.0
 */
#include <stdarg.h>

#include "act.h"
#include "msgformatter.h"
#include "mudtags.h"


#include "logstream.h"
#include "profiler.h"
#include "noun.h"
#include "grammar_entities_impl.h"
#include "chatframe.h"
#include "inflectedstring.h"

#include "npcharacter.h"
#include "pcharacter.h"
#include "pcrace.h"
#include "object.h"
#include "room.h"
#include "area.h"
#include "skill.h"

#include "descriptor.h"
#include "colour.h"
#include "merc.h"
#include "lang.h"
#include "l10n.h"

#include "def.h"

/*--------------------------------------------------------------------------
 * 'act' interface functions 
 *--------------------------------------------------------------------------*/
static const char * actChar_to_fmtChar(char c)
{
    switch (c) {
    case 'C':        return "%3$C";
    case 'G':        return "%3$G";
    case 'O':        return "%3$O";

    case 'E':        return "%3$P1";
    case 'S':        return "%3$P2";
    case 'M':        return "%3$P3";
    case 'X':        return "%3$P4";
    case 'Y':        return "%3$P5";
    case 'Z':        return "%3$P6";
    case 'U':        return "%3$P7";

    case 'c':        return "%1$C";
    case 'g':        return "%1$G";
    case 'o':        return "%2$O";

    case 'e':        return "%1$P1";
    case 's':        return "%1$P2";
    case 'm':        return "%1$P3";
    case 'x':        return "%1$P4";
    case 'y':        return "%1$P5";
    case 'z':        return "%1$P6";
    case 'u':        return "%1$P7";

    case 'T':        return "%3$s";
    case 'N':        return "%3$N";
    case 'd':        return "%3$S";
    case 't':        return "%2$s";
    case 'n':        return "%2$N";

    case 'w':        return "%2$w"; // arg1 as a per-recipient LangText word
    case 'W':        return "%3$w"; // arg2 as a per-recipient LangText word

    default:        return "";
    }
}

DLString act_to_fmt(const char *s)
{
    ostringstream buf;

    while (*s != '\0') {
        if (*s != '$') {
            buf << *s++;
            continue;
        }

        ++s;
        buf << actChar_to_fmtChar(*s);
        ++s;
    }

    // Капитализируем %N$ подстановки в начале каждого предложения:
    // в начале строки, после '!', '?', или одиночной '.' (не ellipsis).
    // Раньше капитализировалась только самая первая подстановка, из-за чего
    // фразы вида "$c1 ... . $C1 ..." рендерились со второй частью с маленькой
    // буквы.
    DLString src = buf.str();
    DLString out;
    out.reserve(src.size() + 8);

    bool capitalize_next = true;
    for (size_t i = 0; i < src.size(); ) {
        char c = src[i];

        // Цветовые коды {X — пропускаем, флаг не сбрасываем.
        if (c == '{' && i + 1 < src.size()) {
            out += c;
            out += src[i+1];
            i += 2;
            continue;
        }

        // %N$ подстановка — точка вставки ^.
        if (capitalize_next && c == '%' && i + 2 < src.size()
            && isdigit((unsigned char)src[i+1]) && src[i+2] == '$') {
            out += '%';
            out += src[i+1];
            out += '$';
            if (i + 3 >= src.size() || src[i+3] != '^')
                out += '^';
            i += 3;
            capitalize_next = false;
            continue;
        }

        if (c == '!' || c == '?') {
            capitalize_next = true;
            out += c;
            ++i;
            continue;
        }
        if (c == '.') {
            // ellipsis (две и более '.') — НЕ начало предложения.
            capitalize_next = !(i > 0 && src[i-1] == '.');
            out += c;
            ++i;
            continue;
        }
        if (isspace((unsigned char)c)) {
            out += c;
            ++i;
            continue;
        }

        out += c;
        capitalize_next = false;
        ++i;
    }

    return out;
}

void oldact( const char *format, Character *ch, const void *arg1,
          const void *arg2, int type )
{
    oldact_p( format, ch, arg1, arg2, type, POS_RESTING );
}

void oldact_p( const char *format, Character *ch, const void *arg1,
            const void *arg2, int type, int min_pos )
{
    if (!ch)
        return;

    if (format == 0 || !format[0]) 
        return;
    
    Character *vch = (Character *)arg2;
    DLString fmt = act_to_fmt(format);

    ch->echo( min_pos, type, vch, fmt.c_str(), ch, arg1, arg2 );
}

/* Trilinguality (Trello 2594, Phase 4) -- MultiMessage oldact. Unlike the
 * const char* version, act_to_fmt cannot run here (it is language-specific);
 * the act-code flag defers it into vecho, which converts each resolved
 * language before formatting. */
void oldact( const MultiMessage &format, Character *ch, const void *arg1,
          const void *arg2, int type )
{
    oldact_p( format, ch, arg1, arg2, type, POS_RESTING );
}

void oldact_p( const MultiMessage &format, Character *ch, const void *arg1,
            const void *arg2, int type, int min_pos )
{
    if (!ch)
        return;

    if (format.empty())
        return;

    Character *vch = (Character *)arg2;
    MultiMessage f = format;
    f.setActCodes(true);

    ch->echo( min_pos, type, vch, f, ch, arg1, arg2 );
}


/*--------------------------------------------------------------------------
 * fmt and vfmt (new format concept)
 *--------------------------------------------------------------------------*/
#define MAXARGS 256

struct VarArgFormatter : public MsgFormatter {
    VarArgFormatter(Character *to) : MsgFormatter(to) {
    }
    DLString vfmt(const char *format, va_list av) {
        this->format = format;
        va_copy(this->av, av);
        argcnt = 0;
        
        DLString result;

        try {
            result = run();
        } catch (const Exception &ex) {
            LogStream::sendNotice() << "MsgFormatter [" << format << "] exception: " << ex.what() << endl;
        }
        
        va_end(av);
        return result;
    }
protected:    
    virtual void nextArg() {
        d = args[argcnt++] = va_arg(av, arg_t);
    }
    virtual void shiftArg(int i) {
        while(argcnt < i)
            args[argcnt++] = va_arg(av, arg_t);

        d = args[i-1];
    }
    virtual char argChar() {
        return d.c;
    }
    virtual int argInt() {
        return d.number;
    }
    virtual unsigned int argUInt() {
        return d.unumber;
    }
    virtual float argFloat() {
        return d.fnumber;
    }
    virtual DLString argStr() {
        return DLString(d.string);
    }
    // Resolve a per-recipient LangText* in the current viewer's language.
    // Called from the %w formatter code; because vecho re-runs the formatter
    // for each recipient with `to` set to that recipient, one TO_ROOM message
    // shows every viewer the word in their own language.
    virtual DLString argLangText() {
        if (!d.lt)
            return DLString();
        const char *w = d.lt->get(viewerLang(to));
        return w ? DLString(w) : DLString();
    }
    virtual const Skill * argSkill() {
        return d.skill;
    }
    virtual Grammar::Noun::Pointer argNoun(int nounFlags) {
        if (!d.obj)
            throw Exception("Null obj or char");

        const Grammar::NounHolder *holder = dynamic_cast<const Grammar::NounHolder *>(d.obj);
        if (!holder)
            throw Exception("Cannot cast obj or char to noun holder");

        Grammar::Noun::Pointer noun = holder->toNoun(to, nounFlags);
        if (!noun)
            throw Exception("Null noun after conversion");

        return noun;
    }
    
private:
    typedef union {
        char c;
        int number;
        unsigned int unumber;
        float fnumber;
        char *string;
        Character *ch;
        Object *obj;
        InflectedString *rstr;
        const Skill *skill;
        LangText *lt;
    } arg_t;
    arg_t args[MAXARGS], d;
    int argcnt;
    va_list av;
};

DLString fmt(Character *to, const char *f, ...)
{
    va_list av;

    va_start(av, f);

    DLString rc = vfmt(to, f, av);

    va_end(av);

    return rc;
}

// Trilinguality (Trello 2594, Phase 4): resolve for the single viewer `to`.
// fmt formats are plain %-format (no $-codes), so no act_to_fmt needed.
DLString fmt(Character *to, const MultiMessage &f, ...)
{
    va_list av;

    va_start(av, f);

    DLString rc = vfmt(to, f.getMessage(to).c_str(), av);

    va_end(av);

    return rc;
}

// Render `f` fully in `lang` (format + declined names) for a recipient-less
// sink. The ForcedViewerLang scope makes viewerLang() return `lang` throughout
// the synchronous vfmt, so toNoun/getNameFor localize to `lang` even with a
// NULL recipient. RU byte-identical to the old fmt(0, ...) when lang==LANG_RU.
DLString fmtLang(lang_t lang, const MultiMessage &f, ...)
{
    ForcedViewerLang scope(lang);
    va_list av;

    va_start(av, f);

    DLString rc = vfmt(0, f.getMessage(lang).c_str(), av);

    va_end(av);

    return rc;
}

DLString vfmt(Character *to, const char *format, va_list av)
{
    VarArgFormatter formatter(to);
    return formatter.vfmt(format, av);
}


/*--------------------------------------------------------------------------
 * tell-like output 
 *--------------------------------------------------------------------------*/
void tell_fmt( const char *msg, ... )
{
    va_list ap, ap0;
    ostringstream buf;
    typedef union { Character *ch; } arg_t;
    arg_t listener;
    
    buf << "%2$^C1 говорит тебе '{G" << msg << "{x'";
    va_start( ap, msg );
    va_copy( ap0, ap );
    listener = va_arg(ap, arg_t);
    listener.ch->vpecho( buf.str( ).c_str( ), ap0 );
    va_end( ap );
    va_end( ap0 );
}

/** One spoken line, to one listener with a chat panel open.
 *
 *  A C++ speaker has no codesource to look at, so there is nothing to tag it
 *  with: it is mob chatter, and a panel files it next to say and emote. The
 *  quest tagging the Fenia path does is not available here and is not worth
 *  faking.
 *
 *  A player can end up here too -- `report` says its line through say_fmt --
 *  and filing that under mob chatter would put a player's own words in the
 *  wrong thread, so it goes out as ordinary room speech instead. */
static void say_fmt_frame( Character *to, Character *teller, const DLString &line )
{
    if (line.empty( ))
        return;

    bool own = (to == teller);
    bool mob = teller->is_npc( );

    chat_emit( to, own ? 0 : teller, own,
               mob ? "mob" : "say", mob ? "mob" : "room", line );
}

/** The room, filtered the way vecho above filtered it. The filter is repeated
 *  rather than moved into vecho, which every echo in the game goes through and
 *  which has no business knowing what speech is. */
static void say_fmt_frames( Character *teller, const DLString &toRoom,
                            const DLString &toChar, va_list ap )
{
    if (!teller->in_room)
        return;

    for (Character *to = teller->in_room->people; to; to = to->next_in_room) {
        if (!chat_subscribed(to) || to->position < POS_RESTING)
            continue;

        if (to != teller && !to->can_sense(teller))
            continue;

        say_fmt_frame( to, teller, vfmt(to, (to == teller ? toChar : toRoom).c_str(), ap) );
    }
}

void say_fmt( const char *msg, ... )
{
    va_list ap, ap0;
    ostringstream toRoom, toChar;
    typedef union { Character *ch; } arg_t;
    arg_t teller;
    
    toRoom << "%1$^C1 произносит '{g" << msg << "{x'";
    toChar << "Ты произносишь '{g" << msg << "{x'";

    va_start( ap, msg );
    va_copy( ap0, ap );
    teller = va_arg(ap, arg_t);

    teller.ch->vecho(POS_RESTING, TO_ROOM, 0, toRoom.str().c_str(), ap0);
    teller.ch->vecho(POS_RESTING, TO_CHAR, 0, toChar.str().c_str(), ap0);

    say_fmt_frames(teller.ch, toRoom.str(), toChar.str(), ap0);

    va_end( ap );
    va_end( ap0 );
}

void tell_raw(Character *ch, NPCharacter *talker, const char *format, ...)
{
    va_list ap;

    va_start(ap, format);
    DLString messageMiddle = vfmt(0, format, ap);
    va_end(ap);

    DLString messageStart = fmt(ch, "%^C1 говорит тебе '{G", talker);
    DLString messageEnd = "{x'\n\r";

    ch->send_to(messageStart + messageMiddle + messageEnd);
}

void say_act( Character *listener, Character *teller, 
              const char *msg, const void *arg )
{
    ostringstream buf;

    buf << "$C1 произносит '{g" << msg << "{x'";
    oldact( buf.str( ).c_str( ), listener, arg, teller, TO_ALL );
}

void tell_act( Character *listener, Character *teller, 
               const char *msg, const void *arg )
{
    ostringstream buf;

    buf << "$C1 говорит тебе '{G" << msg << "{x'";
    oldact( buf.str( ).c_str( ), listener, arg, teller, TO_CHAR );
}

void tell_dim( Character *listener, Character *teller,
               const char *msg, const void *arg )
{
    ostringstream buf;

    buf << "$C1 говорит тебе '{g" << msg << "{x'";
    oldact( buf.str( ).c_str( ), listener, arg, teller, TO_CHAR );
}

/****************************************************************************
 * Trilinguality (Trello 2594): MultiMessage overloads of the speech frames.
 * Only these localize the FRAME (via lmsg, resolved for the primary recipient)
 * AND the spoken text (msg.getMessage). The const char* twins above keep the RU
 * frame verbatim, so an unwrapped caller stays byte-identical RU -- no mixed
 * EN-frame/RU-content line ever ships.
 ****************************************************************************/
void tell_fmt( const MultiMessage &msg, ... )
{
    va_list ap, ap0;
    ostringstream buf;
    typedef union { Character *ch; } arg_t;
    arg_t listener;

    va_start( ap, msg );
    va_copy( ap0, ap );
    listener = va_arg(ap, arg_t);

    lang_t lg = viewerLang(listener.ch);
    buf << lmsg(lg, "%2$^C1 tells you '{G", "%2$^C1 говорит тебе '{G", "%2$^C1 каже тобі '{G")
        << msg.getMessage(lg) << "{x'";
    listener.ch->vpecho( buf.str( ).c_str( ), ap0 );
    va_end( ap );
    va_end( ap0 );
}

void say_act( Character *listener, Character *teller, const MultiMessage &msg, const void *arg )
{
    lang_t lg = viewerLang(listener);
    ostringstream buf;

    buf << lmsg(lg, "$C1 says '{g", "$C1 произносит '{g", "$C1 промовляє '{g")
        << msg.getMessage(lg) << "{x'";
    oldact( buf.str( ).c_str( ), listener, arg, teller, TO_ALL );
}

void tell_act( Character *listener, Character *teller, const MultiMessage &msg, const void *arg )
{
    lang_t lg = viewerLang(listener);
    ostringstream buf;

    buf << lmsg(lg, "$C1 tells you '{G", "$C1 говорит тебе '{G", "$C1 каже тобі '{G")
        << msg.getMessage(lg) << "{x'";
    oldact( buf.str( ).c_str( ), listener, arg, teller, TO_CHAR );
}

void tell_dim( Character *listener, Character *teller, const MultiMessage &msg, const void *arg )
{
    lang_t lg = viewerLang(listener);
    ostringstream buf;

    buf << lmsg(lg, "$C1 tells you '{g", "$C1 говорит тебе '{g", "$C1 каже тобі '{g")
        << msg.getMessage(lg) << "{x'";
    oldact( buf.str( ).c_str( ), listener, arg, teller, TO_CHAR );
}

void tell_raw(Character *ch, NPCharacter *talker, const MultiMessage &format, ...)
{
    lang_t lg = viewerLang(ch);
    va_list ap;

    va_start(ap, format);
    DLString messageMiddle = vfmt(0, format.getMessage(lg).c_str(), ap);
    va_end(ap);

    DLString messageStart = fmt(ch, lmsg(lg, "%^C1 tells you '{G", "%^C1 говорит тебе '{G", "%^C1 каже тобі '{G"), talker);
    DLString messageEnd = "{x'\n\r";

    ch->send_to(messageStart + messageMiddle + messageEnd);
}

void say_fmt( const MultiMessage &content, ... )
{
    va_list ap, ap0;
    typedef union { Character *ch; } arg_t;
    arg_t teller;

    // Compose the full spoken line (frame + content + close) in every language,
    // then hand the explicit MultiMessage to vecho(MM), which resolves it per
    // room recipient (reusing vecho's awake/blind/position filter -- no need to
    // replicate it here). The teller name (%1$^C1) still substitutes per viewer
    // via vfmt/toNoun. RU branch is byte-identical to the const char* twin.
    MultiMessage toRoom(
        DLString("%1$^C1 says '{g")      + content.getMessage(LANG_EN) + "{x'",
        DLString("%1$^C1 произносит '{g") + content.getMessage(LANG_RU) + "{x'",
        DLString("%1$^C1 промовляє '{g")  + content.getMessage(LANG_UA) + "{x'");
    MultiMessage toChar(
        DLString("You say '{g")           + content.getMessage(LANG_EN) + "{x'",
        DLString("Ты произносишь '{g")    + content.getMessage(LANG_RU) + "{x'",
        DLString("Ти промовляєш '{g")     + content.getMessage(LANG_UA) + "{x'");

    va_start( ap, content );
    va_copy( ap0, ap );
    teller = va_arg(ap, arg_t);

    teller.ch->vecho(POS_RESTING, TO_ROOM, 0, toRoom, ap0);
    teller.ch->vecho(POS_RESTING, TO_CHAR, 0, toChar, ap0);

    // Per listener, in their own language: the frame text has to be the line
    // that listener's console received, and these two differ by more than the
    // teller's name.
    for (Character *to = teller.ch->in_room ? teller.ch->in_room->people : 0;
         to; to = to->next_in_room)
    {
        if (!chat_subscribed(to) || to->position < POS_RESTING)
            continue;
        if (to != teller.ch && !to->can_sense(teller.ch))
            continue;

        const MultiMessage &mm = (to == teller.ch) ? toChar : toRoom;
        say_fmt_frame(to, teller.ch, vfmt(to, mm.getMessage(to).c_str(), ap0));
    }

    va_end( ap );
    va_end( ap0 );
}

void yell_fmt( const MultiMessage &content, ... )
{
    va_list ap, ap0;
    typedef union { Character *ch; } arg_t;
    arg_t yeller;

    // Same frames as the yell channel (channels.json), composed per language
    // like say_fmt. The channel takes one finished string, so it can't carry
    // content that resolves for each listener.
    MultiMessage toArea(
        DLString("%1$^C1 yell%1$ns| piercingly '{Y")           + content.getMessage(LANG_EN) + "{x'",
        DLString("%1$^C1 пронзительно крич%1$nит|ат '{Y")      + content.getMessage(LANG_RU) + "{x'",
        DLString("%1$^C1 пронизливо крич%1$nить|ать '{Y")      + content.getMessage(LANG_UA) + "{x'");
    MultiMessage toChar(
        DLString("You yell piercingly '{Y")                    + content.getMessage(LANG_EN) + "{x'",
        DLString("Ты пронзительно кричишь '{Y")                + content.getMessage(LANG_RU) + "{x'",
        DLString("Ти пронизливо кричиш '{Y")                   + content.getMessage(LANG_UA) + "{x'");

    va_start( ap, content );
    va_copy( ap0, ap );
    yeller = va_arg(ap, arg_t);

    Room *room = yeller.ch->in_room;

    if (room) {
        // Who hears it: the area, awake, as Fenia room.zecho does.
        for (Character *to = char_list; to; to = to->next) {
            if (!to->in_room || to->in_room->area != room->area)
                continue;
            if (to->position < POS_RESTING || heard_by_rider_in_area( to ))
                continue;

            bool own = (to == yeller.ch);
            const MultiMessage &mm = own ? toChar : toArea;
            DLString line = vfmt(to, mm.getMessage(to).c_str(), ap0);

            to->pecho(line);

            if (chat_subscribed(to))
                chat_emit(to, own ? 0 : yeller.ch, own, "yell", "area", line,
                          room->areaIndex( )->getName(viewerLang(to), '1'));
        }
    }

    va_end( ap );
    va_end( ap0 );
}

void hint_fmt(Character *ch, const char *format, ...)
{
    if (ch->is_npc())
        return;
    
    // Everyone below level 50 and living first life is a newbie.
    if (!ch->is_immortal()) {
        if (ch->getPC()->getRemorts().size() > 0)
            return;

        if (ch->getLevel() >= 50)
            return;
    }

    va_list av;
    va_start(av, format);
    DLString output = vfmt(ch, format, av);
    va_end(av);

    // The label follows the reader, like the hint itself. Was a hardcoded
    // Russian prefix, so English and Ukrainian newbies got Cyrillic here.
    ch->pecho(DLString(lmsg(viewerLang(ch), "{c[{GHint{c]{x ",
                             "{c[{GПодсказка{c]{x ",
                             "{c[{GПідказка{c]{x ")) + output);
}

void echo_master(Character *ch, const char *format, ...)
{
    va_list av;
    va_start(av, format);

    bool isCharmed = (IS_AFFECTED(ch, AFF_CHARM) && ch->master != NULL);
    bool needsOutput = isCharmed && ch->master->getPC() && ch->master->getPC()->getAttributes().isAvailable("ordering");

    if (needsOutput)
        ch->master->pecho(_("{W%#^C1 {Wне может выполнить твой приказ, потому что видит следующее:{x"), ch);

    // Defensive: keep the master's pass independent of how the formatter
    // handles the va_list.
    va_list avMaster;
    va_copy(avMaster, av);

    ch->vpecho(format, av);

    if (needsOutput)
        ch->master->vpecho(format, avMaster);

    va_end(avMaster);
    va_end(av);
}



void echo_char(Character *ch, bool (needsOutput)(Character *), const char *format, ...)
{
    va_list av;
    
    va_start(av, format);
    ch->vecho( POS_RESTING, TO_CHAR, 0, format, av, needsOutput ); 
    va_end(av);
}

void echo_room(Character *ch, bool (needsOutput)(Character *), const char *format, ...)
{
    va_list av;
    
    va_start(av, format);
    ch->vecho( POS_RESTING, TO_ROOM, 0, format, av, needsOutput ); 
    va_end(av);
}

void echo_notvict(Character *ch, Character *victim, bool (needsOutput)(Character *), const char *format, ...)
{
    va_list av;

    va_start(av, format);
    ch->vecho( POS_RESTING, TO_NOTVICT, victim, format, av, needsOutput );
    va_end(av);
}

/****************************************************************************
 * Trilinguality (Trello 2594): MultiMessage overloads of the hint/echo
 * helpers. Each mirrors its const char* twin but forwards the MultiMessage
 * so the format resolves in every recipient's display language (RU fallback
 * -> byte-identical to the unwrapped call). See act.h for the pairing.
 ****************************************************************************/
void hint_fmt(Character *ch, const MultiMessage &format, ...)
{
    if (ch->is_npc())
        return;

    // Everyone below level 50 and living first life is a newbie.
    if (!ch->is_immortal()) {
        if (ch->getPC()->getRemorts().size() > 0)
            return;

        if (ch->getLevel() >= 50)
            return;
    }

    va_list av;
    va_start(av, format);
    DLString output = vfmt(ch, format.getMessage(ch).c_str(), av);
    va_end(av);

    // The label follows the reader, like the hint itself. Was a hardcoded
    // Russian prefix, so English and Ukrainian newbies got Cyrillic here.
    ch->pecho(DLString(lmsg(viewerLang(ch), "{c[{GHint{c]{x ",
                             "{c[{GПодсказка{c]{x ",
                             "{c[{GПідказка{c]{x ")) + output);
}

void echo_master(Character *ch, const MultiMessage &format, ...)
{
    va_list av;
    va_start(av, format);

    bool isCharmed = (IS_AFFECTED(ch, AFF_CHARM) && ch->master != NULL);
    bool needsOutput = isCharmed && ch->master->getPC() && ch->master->getPC()->getAttributes().isAvailable("ordering");

    if (needsOutput)
        ch->master->pecho(_("{W%#^C1 {Wне может выполнить твой приказ, потому что видит следующее:{x"), ch);

    // Defensive: keep the master's pass independent of how the formatter
    // handles the va_list.
    va_list avMaster;
    va_copy(avMaster, av);

    ch->vpecho(format, av);

    if (needsOutput)
        ch->master->vpecho(format, avMaster);

    va_end(avMaster);
    va_end(av);
}

void echo_char(Character *ch, bool (needsOutput)(Character *), const MultiMessage &format, ...)
{
    va_list av;

    va_start(av, format);
    ch->vecho( POS_RESTING, TO_CHAR, 0, format, av, needsOutput );
    va_end(av);
}

void echo_room(Character *ch, bool (needsOutput)(Character *), const MultiMessage &format, ...)
{
    va_list av;

    va_start(av, format);
    ch->vecho( POS_RESTING, TO_ROOM, 0, format, av, needsOutput );
    va_end(av);
}

void echo_notvict(Character *ch, Character *victim, bool (needsOutput)(Character *), const MultiMessage &format, ...)
{
    va_list av;

    va_start(av, format);
    ch->vecho( POS_RESTING, TO_NOTVICT, victim, format, av, needsOutput );
    va_end(av);
}

DLString print_columns(const list<DLString> &names, int width, int columns)
{
    int col = 0;
    DLString pattern;
    ostringstream out;

    pattern << "%-" << width << "s";

    for (auto &name: names) {
        out << fmt(0, pattern.c_str(), name.c_str());

        if (++col % columns == 0)
            out << endl;
    }

    if (col % columns != 0)
        out << endl;

    return out.str();
}
