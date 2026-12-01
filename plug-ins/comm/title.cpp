#include "pcharacter.h"
#include "string_utils.h"
#include "commandtemplate.h"
#include "player_utils.h"
#include "mudtags.h"
#include "merc.h"
#include "def.h"
#include <arg_utils.h>
#include "l10n.h"
#include "accountmanager.h"
#include "commonattributes.h"
#include "dreamland.h"

// Other players read titles in who, look, score and whois, so a title must not
// carry a link ({h) or text only some clients show ({I). The tag parser
// (mudtags.cpp, VisibilityTags::run) pairs a brace with the very next
// character and no tag ever swallows a following brace, so walking brace
// pairs over the text the parser receives finds every tag exactly.
//
// Inputs that must be refused (each one passed an earlier version):
//   {{/hcquit{x    {{*hcquit{x    {{+hcquit{x    {{/Iw
//     (the {/ {* {+ deletes glue a new {h or {I together)
//   {%hcquit{x     {%Iw<r onmouseover=...>{%Ix
//     (Player::title drops the % and the brace meets the h or I)
//   {%chcquit{x
//     (%c prints nothing for a player with no clan)
//   x{% %          {Sn{ %c
//     (shown as "x{ " and, with no clan, "{Sn{ ": the compact who strips
//      the space and the brace pairs with its {x; a typed "x{ " loses the
//      space and the brace instead)
// Inputs that must still pass: colours, {{, {1 {2, {l {n {s {S {A {T {F, %c %C %a.

// Stands in for a %c, %C or %a expansion in the shown text.
static const char TITLE_EXPANSION = '\001';

// True when the last brace of the title has no partner: it would pair with
// whatever the caller prints next.
static bool title_ends_with_lone_brace( const DLString &title )
{
    DLString::size_type i = 0;

    while (i < title.size( )) {
        if (title[i] != '{') {
            i++;
            continue;
        }

        if (i + 1 == title.size( ))
            return true;

        i += 2;
    }

    return false;
}

// The text Player::title (player_utils.cpp) emits for a stored title: a %
// followed by any other character prints that character, a trailing % prints
// nothing. The %c/%C/%a expansions are game data and become one marker byte.
static DLString title_shown_form( const DLString &title )
{
    DLString shown;

    for (DLString::size_type i = 0; i < title.size( ); i++) {
        if (title[i] != '%') {
            shown += title[i];
            continue;
        }

        if (++i >= title.size( ))
            break;

        switch (title[i]) {
        case 'c':
        case 'C':
        case 'a':
            shown += TITLE_EXPANSION;
            break;
        default:
            shown += title[i];
            break;
        }
    }

    return shown;
}

// Walk brace pairs over the shown text. Refused: a link, hidden text, the
// line break, bell and blink codes (deleted from the stored text, so they can
// only come back through a dropped %), and a brace left open in front of an
// expansion or at the end, since what it pairs with is not known here. A
// brace before a space is no tag either: the compact who strips trailing
// spaces from the shown title, and an expansion after the space can print
// nothing, so the brace would pair with the {x printed after the title.
static bool title_tags_allowed( const DLString &shown )
{
    for (DLString::size_type i = 0; i < shown.size( ); i++) {
        if (shown[i] != '{')
            continue;

        if (i + 1 >= shown.size( ))
            return false;

        switch (shown[i + 1]) {
        case 'h':
        case 'I':
        case '/':
        case '*':
        case '+':
        case ' ':
        case TITLE_EXPANSION:
            return false;
        }

        i++;
    }

    return true;
}

static bool fix_title( PCharacter *ch, DLString &title )
{
    // Rewrite first and check last: each delete can glue a new tag together
    // ({{/h becomes {h). Every pass that changes the title makes it shorter,
    // so the loop ends.
    //
    // Trailing spaces go too, so a title typed with a trailing "{ " loses
    // the brace here instead of being refused below. A delete can expose a
    // new trailing space, so the strip runs on every pass.
    while (true) {
        DLString before = title;

        title.stripRightWhiteSpace( );

        if (title_ends_with_lone_brace( title ))
            title.erase( title.size( ) - 1 );

        title.replaces( "{/", "" );
        title.replaces( "{*", "" );
        title.replaces( "{+", "" );

        if (title == before)
            break;
    }

    if (!title_tags_allowed( title_shown_form( title ) )) {
        ch->pecho( _("В титуле нельзя использовать ссылки и скрытый текст.") );
        return false;
    }

    if (title.colourStrip().size() > 50) {
        ch->pecho( _("Слишком длинный титул.") );
        return false;
    }
    
    return true;
}

CMDRUNP( title )
{
    DLString arg = argument;
    PCharacter *pch = ch->getPC( );

    if (ch->is_npc( ))
        return;

    if (IS_SET(ch->act, PLR_NO_TITLE)) {
        ch->pecho( _("Ты не можешь сменить титул.") );
        return;
    }
    
    if (arg.empty( ) || arg_is_show( arg )) {
        ostringstream buf;
        const DLString &title = pch->getTitle( );
        DLString parsed = Player::title(pch, Player::displayLang(pch));
        parsed.stripWhiteSpace( );
        
        if (parsed.empty( )) {
            buf << "У тебя нет титула." << endl;
        }
        else {
            buf << "Ты носишь титул " << parsed << "{x";
            if (parsed != title)
                buf << " (" << title << "{x)";
            buf << "." << endl;
        }

        pch->send_to( buf );
        return;
    }

    if (arg == "clear" || arg == "очистить") {
        pch->setTitle( DLString::emptyString );
        pch->pecho( _("Титул удален.") );
        return;
    }

    if (!fix_title( pch, arg ))
        return;

    pch->setTitle( arg );

    pch->pecho(_("Теперь ты {W%C1{x%s{x"), pch, Player::title(pch, Player::displayLang(pch)).c_str());
}

static bool fix_pretitle( PCharacter *ch, DLString &title )
{
    // Only colour codes may pass. Any other tag ({l, {S, {I, {h, push/pop...) leaves
    // a letter behind after colour stripping and would stay open into the name.
    static const char *colours = "bcgmrwyBCGMRWYDxX";
    for (DLString::size_type i = 0; i < title.size( ); i++)
        if (title[i] == '{') {
            if (i + 1 >= title.size( ) || title[i + 1] == 0 || !strchr( colours, title[i + 1] )) {
                ch->pecho( _("В претитуле разрешены только цветовые коды.") );
                return false;
            }
            i++;
        }

    ostringstream buf;
    mudtags_convert( 
        title.c_str( ), buf, 
        TAGS_CONVERT_COLOR|TAGS_ENFORCE_NOWEB|TAGS_ENFORCE_NOCOLOR|TAGS_ENFORCE_RAW );

    DLString stripped = buf.str( );
    DLString nospace = stripped;
    nospace.stripWhiteSpace( );
   
    if (stripped.size( ) > 25) {
        ch->pecho( _("Слишком длинный претитул!") );
        return false;
    }
    
    if (nospace.size( ) != stripped.size( )) {
        ch->pecho( _("В начале или в конце претитула не должно быть пробелов.") );
        return false;
    }
    
    for (unsigned int i = 0; i < stripped.size( ); i++)
        if (!dl_isalpha( stripped[i] ) 
                && stripped[i] != ' ' 
                && stripped[i] != '\'') 
        {
            ch->pecho( _("В претитуле разрешено использовать только буквы, пробелы и одинарные кавычки.") );
            return false;
        }

    if (stripped.size( ) != title.size( )) {
        DLString buf;
        buf << "{1" << title << "{x{2";
        title = buf;
    }

    return true;
}

// Colour in a pretitle is a Ko-fi supporter perk. Saving a pretitle while the
// account supports marks it coloured; saving one without support unmarks it,
// so after a lapse the colour lasts until the next edit. The old remort
// purchase (remorts.pretitle) keeps colour forever and skips all this.
// Call before setPretitle: the cached name is rebuilt there.
static void pretitle_colour_rights( PCharacter *pch, const DLString &arg )
{
    if (pch->getRemorts( ).pretitle)
        return;

    DLString id = AccountManager::accountOf( pch->getName( ) );
    bool supporter = !id.empty( )
        && AccountManager::supporterUntil( id ) > dreamland->getCurrentTime( );

    if (supporter) {
        pch->getAttributes( ).getAttr<XMLStringAttribute>( "pretitle_color" )->setValue( "1" );
        return;
    }

    pch->getAttributes( ).eraseAttribute( "pretitle_color" );

    if (arg.find( '{' ) != DLString::npos)
        pch->pecho( _("Цвета в предтитуле видны только у тех, кто поддерживает игру. Подробнее: {hh5273поддержка{x.") );
}

CMDRUNP( pretitle )
{
    PCharacter *pch = ch->getPC( );
    DLString arg = argument;
    DLString rus;

    if (!pch)
        return;

    if (IS_SET(pch->act, PLR_NO_TITLE)) {
         pch->pecho( _("Ты не можешь изменить претитул."));
         return;
    }
    
    if (arg.empty( ) || arg_is_show( arg )) {
        DLString eng = pch->getPretitle( );
        DLString rus = pch->getRussianPretitle( );

        DLString none = _("(нет)").getMessage( pch );
        pch->pecho( _("Твой претитул: %s\r\nРусский претитул: %s"),
                     (eng.empty( ) ? none.c_str( ) : eng.c_str( )),
                     (rus.empty( ) ? none.c_str( ) : rus.c_str( )) );
        return;
    }
    
    if (arg == "clear" || arg == "очистить") {
        pretitle_colour_rights( pch, DLString::emptyString );
        pch->setPretitle( DLString::emptyString );
        pch->setRussianPretitle( DLString::emptyString );
        pch->pecho(_("Русский и английский претитулы очищены."));
        return;
    }
    
    rus = arg.getOneArgument( );

    if (rus == "rus" || rus == "рус") {
        if (!fix_pretitle( pch, arg ))
            return;

        pretitle_colour_rights( pch, arg );
        pch->setRussianPretitle( arg );
        pch->pecho( _("Русский претитул: %s"), arg.c_str( ) );
    }
    else { 
        arg = argument;

        if (!fix_pretitle( pch, arg ))
            return;

        pretitle_colour_rights( pch, arg );
        pch->setPretitle( arg );
        pch->pecho( _("Твой претитул: %s"), arg.c_str( ) );
    }
}

