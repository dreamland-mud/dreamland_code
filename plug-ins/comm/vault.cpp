/* 'vault' -- personal off-world object storage. The player-facing half of the
 * object bank: at any bank room the vault stores whole items (a bag with its
 * contents = one entry) out of object_list and materializes them back on
 * demand, so an offline player's hoard never rides the obj_update sweep.
 *
 * Logic + gate + policy live here in C++; the store primitives are in
 * loadsave/save_bank. Player text is trilingual via lmsg(). (A hot-reloadable
 * Fenia wording layer is a planned follow-up -- it needs the command to live in
 * a fenia-linked plugin, and comm is not one.)
 *
 * Immortal owner-override: 'vault *<owner> <sub...>' operates on another
 * character's cell (get/put still use the immortal's own inventory), so a god
 * can seed, inspect and drain a pilot player's vault without logging in as them.
 *
 * Listing is always sorted by item type then name A-Z (vault_browse_sorted), so
 * the row numbers a viewer sees match what 'vault get <n>' withdraws. Row
 * numbers and the per-type counts are clickable via {hc (they degrade to plain
 * text on a telnet/screen-reader client, so nothing is lost for blind players).
 */
#include <vector>
#include <utility>
#include <algorithm>
#include <sstream>
#include <string.h>

#include "commandtemplate.h"
#include "character.h"
#include "pcharacter.h"
#include "core/object.h"
#include "inflectedstring.h"
#include "dl_strings.h"

#include "save_bank.h"
#include "loadsave.h"
#include "arg_utils.h"
#include "wearloc_utils.h"
#include "lang.h"
#include "dl_ctype.h"
#include "behavior.h"
#include "room.h"
#include "clanreference.h"
#include "accountmanager.h"

#include "merc.h"
#include "def.h"
#include "l10n.h"
#include "websocketrpc.h"
#include "act.h"

/*-------------------------------------------------------------------------
 * small helpers
 *------------------------------------------------------------------------*/
static DLString vault_lower( const DLString &s )
{
    DLString r = s;
    for ( size_t i = 0; i < r.size( ); i++ )
        r[i] = dl_tolower( r[i] );
    return r;
}

static DLString vault_upper( const DLString &s )
{
    DLString r = s;
    for ( size_t i = 0; i < r.size( ); i++ )
        r[i] = dl_toupper( r[i] );
    return r;
}

static DLString vault_capitalize( const DLString &s )
{
    if ( s.empty( ) )
        return s;
    DLString r = s;
    r[0] = dl_toupper( r[0] );
    for ( size_t i = 1; i < r.size( ); i++ )
        r[i] = dl_tolower( r[i] );
    return r;
}

// Is 'tok' one of a small set of subcommand synonyms? (English + RU + UA.)
static bool vault_word_in( const DLString &tok, const char *const *set )
{
    if ( tok.empty( ) )
        return false;
    // Prefix-match like every other command word, so "покл" reaches "покласти" and
    // "dep" reaches "deposit". str_prefix returns false when tok IS a prefix of the
    // set word. Standard MUD command-beats-keyword semantics: a bare "vault <kw>"
    // withdrawal whose keyword is a 1-3 char prefix of a subcommand word now routes
    // to that subcommand instead -- accepted, same as every other prefix-matched
    // command. Numbers ("vault 3") never collide.
    for ( int i = 0; set[i] != 0; i++ )
        if ( !str_prefix( tok.c_str( ), set[i] ) )
            return true;
    return false;
}

// The command stem a clickable link should send: "vault" for self, or
// "vault *<Owner>" for an immortal viewing someone else's cell, so a clicked
// row/type link stays on the same target.
static DLString vault_cmd_prefix( const DLString &ownerLabel )
{
    if ( ownerLabel.empty( ) )
        return DLString( "vault" );
    return DLString( "vault *" ) + ownerLabel;
}

// The same stem as the viewer should TYPE it, for {y'...'{x hints: the command
// name in the viewer's language. Link commands keep the English stem because the
// web client's clickable-command allowlist only accepts 'vault ...'.
static DLString vault_say_prefix( const DLString &cmdPrefix, lang_t lang )
{
    DLString word = lmsg( lang, "vault", "хранилище", "сховище" );
    return word + DLString( cmdPrefix.substr( strlen( "vault" ) ) );
}

// Item type as the viewer reads it (nominative, viewer language).
static DLString vault_type_label( int itype, lang_t lang )
{
    DLString m = item_table.message( itype, '1', lang );
    return m.empty( ) ? item_table.name( itype ) : m;
}

// Resolve a typed type name: canonical English first, then the viewer-language
// label, exact or as a prefix ("кольцо" -> "кольцо для ключей").
static int vault_type_lookup( const DLString &arg, lang_t lang )
{
    int t = item_table.value( arg, true );     // exact: 'key' is key, not keyring
    if ( t != NO_FLAG )
        return t;

    DLString a = vault_lower( arg );
    int prefixHit = NO_FLAG;
    for ( int i = 0; i <= item_table.max; i++ ) {
        DLString m = item_table.message( i, '1', lang );
        if ( m.empty( ) )
            continue;
        m = vault_lower( m );
        if ( m == a )
            return i;
        if ( prefixHit == NO_FLAG && m.size( ) > a.size( ) && m.compare( 0, a.size( ), a ) == 0 )
            prefixHit = i;
    }
    return prefixHit;
}

// Sanitize an immortal-override target ('*<name>') to a safe directory name:
// letters and digits only, so '*../../x' can't escape the bank tree. PC names and
// clan tags are letters anyway.
static bool vault_safe_name( const DLString &s )
{
    if ( s.empty( ) )
        return false;
    for ( size_t i = 0; i < s.size( ); i++ ) {
        char c = s[i];
        if ( !( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) ) )
            return false;
    }
    return true;
}

// A personal item (Ownr set) is shown to everyone who can open the cell, but
// only its owner takes it out: withdrawal skips the get-path owner checks, and a
// shared (account/clan) cell would otherwise hand one character's personal quest
// reward to another -- where the save-time owner check (obj_owner_allows)
// destroys it. The entry's owner is read from any record, so a bag holding a
// personal item counts as owned too.
static bool vault_entry_foreign( Character *ch, const BankEntry &be )
{
    if ( be.owner.empty( ) || ch->is_immortal( ) )
        return false;
    return vault_lower( be.owner ) != vault_lower( ch->getNameC( ) );
}

// The 'none' sentinel clan, for testing whether a room carries a clan tag.
CLAN( none );

/* Effective prototype-or-override view of one stored entry, for display and
 * matching without materializing the object. */
static const XMLMultiString & vault_entry_shortdescr( const BankEntry &be, OBJ_INDEX_DATA *proto )
{
    if ( !be.shortDescr.emptyValues( ) )
        return be.shortDescr;
    static XMLMultiString empty;
    return proto != 0 ? proto->short_descr : empty;
}

static int vault_entry_type( const BankEntry &be, OBJ_INDEX_DATA *proto )
{
    if ( be.itemType != -1 )
        return be.itemType;
    return proto != 0 ? proto->item_type : 0;
}

static int vault_entry_level( const BankEntry &be, OBJ_INDEX_DATA *proto )
{
    if ( be.level != -1 )
        return be.level;
    return proto != 0 ? proto->level : 0;
}

/* Resolved NOMINATIVE display name for an entry in the viewer's language. The
 * stored short_descr is a raw Flexer pad ("кузнечн|ый|ого|... моло|т|та|..."),
 * so both display and keyword-matching must decline it to case 1 -- printing the
 * pad verbatim leaks the pipes, and a substring match against the pad never
 * finds the nominative word ("молот" is not a substring of "моло|т|та"). Uses
 * the prototype's gender, same as Object::updateCachedNoun. Empty pad -> "". */
static DLString vault_entry_name( const BankEntry &be, OBJ_INDEX_DATA *proto, lang_t lang )
{
    DLString pad = vault_entry_shortdescr( be, proto ).getForLang( lang );
    if ( pad.empty( ) )
        return DLString( "" );

    Grammar::MultiGender g = ( proto != 0 ) ? proto->gram_gender : Grammar::MultiGender( );
    InflectedString noun( pad, g );
    return noun.decline( '1' );          // '1' = nominative, the codebase idiom
}

/* Case-insensitive substring match of kwLower against an entry's name, in EVERY
 * language and across all declined case forms -- a player types a keyword in
 * whatever tongue they know the item by, not in whatever the vault happens to
 * render in. The match corpus is the union of:
 *   - every short-descr language pad (each run through russian_case_all_forms so
 *     "молот молота молоту ..." matches AND a declined query still hits; a
 *     pipe-less EN / ShortDesc-override name expands to itself, so 'find nis' ->
 *     "nishtyak" still works), and
 *   - the object's own keyword field in every language -- the same keywords a
 *     plain `get` matches, so 'vault get <kw>' behaves like inventory `get`.
 * Display stays in the viewer's language via vault_entry_name; only the MATCH
 * widens. The lang argument is now unused (kept in the signature for callers). */
static bool vault_entry_matches( const BankEntry &be, OBJ_INDEX_DATA *proto, lang_t, const DLString &kwLower )
{
    DLString forms;

    const XMLMultiString &sd = vault_entry_shortdescr( be, proto );
    for (XMLMultiString::const_iterator i = sd.begin( ); i != sd.end( ); ++i)
        if ( !i->second.empty( ) )
            forms += " " + russian_case_all_forms( i->second );

    if ( proto != 0 )
        for (XMLMultiString::const_iterator i = proto->keyword.begin( ); i != proto->keyword.end( ); ++i)
            if ( !i->second.empty( ) )
                forms += " " + i->second;

    if ( forms.empty( ) )
        return false;
    forms = forms.toLower( );
    return forms.find( kwLower ) != DLString::npos;
}

/*-------------------------------------------------------------------------
 * sorting: type then name A-Z, so the numbering a viewer sees is stable across
 * list / get / find / filter (all go through vault_browse_sorted). The type key
 * is the language-independent canonical item_table name (grouping is the same
 * for everyone); the name key is colour-stripped + lowered so A-Z isn't thrown
 * off by a leading colour code. id breaks ties for a deterministic order.
 *------------------------------------------------------------------------*/
static void vault_sort_entries( std::vector<BankEntry> &entries, lang_t lang )
{
    std::stable_sort( entries.begin( ), entries.end( ),
        [lang]( const BankEntry &a, const BankEntry &b ) -> bool {
            OBJ_INDEX_DATA *pa = get_obj_index( a.vnum );
            OBJ_INDEX_DATA *pb = get_obj_index( b.vnum );

            DLString ta = item_table.name( vault_entry_type( a, pa ) );
            DLString tb = item_table.name( vault_entry_type( b, pb ) );
            if ( ta != tb )
                return ta < tb;

            DLString na = vault_entry_name( a, pa, lang ).colourStrip( ).toLower( );
            DLString nb = vault_entry_name( b, pb, lang ).colourStrip( ).toLower( );
            if ( na != nb )
                return na < nb;

            return a.id < b.id;
        } );
}

static void vault_browse_sorted( const DLString &kind, const DLString &key,
                                 std::vector<BankEntry> &entries, lang_t lang )
{
    bank_browse( kind, key, entries );
    vault_sort_entries( entries, lang );
}

/*-------------------------------------------------------------------------
 * v1 deposit policy: refuse the whole subtree if any node is limited or carries
 * a live timer. Banked objects don't tick, so a timer would freeze mid-count and
 * a limited item's count/limit accounting is the dupe risk -- both deferred
 * until limit-accounting is proven. (NOSAVEDROP is refused deeper, in
 * bank_deposit, because that one would be silently destroyed on serialize.)
 * Personal hero rewards are refused too: the quest master's `trouble` and
 * per-item limit only count copies in the world, so a banked one came back as
 * a free duplicate.
 * Returns 0 ok, 1 limited, 2 timer, 3 hero reward.
 *------------------------------------------------------------------------*/
static int vault_policy_reason( Object *obj )
{
    if ( obj->pIndexData->limit != -1 )
        return 1;
    if ( obj->timer > 0 )
        return 2;
    if ( obj->isPersonalQuestReward( ) )
        return 3;

    for ( Object *c = obj->contains; c != 0; c = c->next_content ) {
        int r = vault_policy_reason( c );
        if ( r != 0 )
            return r;
    }
    return 0;
}

/*-------------------------------------------------------------------------
 * listing
 *------------------------------------------------------------------------*/
// One row. The [nn] index is a clickable {hc that sends '<prefix> get <n>'; the
// label keeps the plain "[ n]" so telnet/screen-reader clients still read it.
static void vault_show_entry( Character *ch, int num, const BankEntry &be, lang_t lang,
                              const DLString &cmdPrefix, WebList *web = 0 )
{
    OBJ_INDEX_DATA *proto = get_obj_index( be.vnum );

    DLString name = vault_entry_name( be, proto, lang );
    if ( name.empty( ) )
        name = lmsg( lang, "(unknown item)", "(неизвестный предмет)", "(невідомий предмет)" );

    int itype = vault_entry_type( be, proto );
    int lvl   = vault_entry_level( be, proto );
    DLString typeName = vault_type_label( itype, lang );

    if ( vault_entry_foreign( ch, be ) )
        name = name + " {D[" + lmsg( lang, "owner", "владелец", "власник" )
               + ": " + vault_capitalize( be.owner ) + "]{x";

    if ( web && web->active( ) ) {
        DLString label = be.contents > 0
            ? fmt( 0, lmsg( lang, "%d. %s, %s, %d items, level %d",
                                  "%d. %s, %s, предметов: %d, ур. %d",
                                  "%d. %s, %s, предметів: %d, рів. %d" ),
                   num, name.c_str( ), typeName.c_str( ), be.contents, lvl )
            : fmt( 0, lmsg( lang, "%d. %s, %s, level %d",
                                  "%d. %s, %s, ур. %d",
                                  "%d. %s, %s, рів. %d" ),
                   num, name.c_str( ), typeName.c_str( ), lvl );
        int row = web->row( label, DLString( num ) );
        web->data( row, "level", lvl );
        web->action( row, "get", cmdPrefix + " get " + DLString( num ) );
    }

    if ( be.contents > 0 )
        ch->pecho( lmsg( lang,
            "{hc'%s get %d'[%2d]{x %s {D(%s, %d items, lvl %d){x",
            "{hc'%s get %d'[%2d]{x %s {D(%s, предметов: %d, ур. %d){x",
            "{hc'%s get %d'[%2d]{x %s {D(%s, предметів: %d, рів. %d){x" ),
            cmdPrefix.c_str( ), num, num, name.c_str( ), typeName.c_str( ), be.contents, lvl );
    else
        ch->pecho( lmsg( lang,
            "{hc'%s get %d'[%2d]{x %s {D(%s, lvl %d){x",
            "{hc'%s get %d'[%2d]{x %s {D(%s, ур. %d){x",
            "{hc'%s get %d'[%2d]{x %s {D(%s, рів. %d){x" ),
            cmdPrefix.c_str( ), num, num, name.c_str( ), typeName.c_str( ), lvl );
}

// The per-type overview line: only the types actually present, each a clickable
// {hc that sends '<prefix> filter <type>'. Built in the sorted (grouped) order.
// Returns the composed, tag-carrying string; the caller pecho's it.
static DLString vault_type_summary_line( const std::vector<BankEntry> &entries, lang_t lang,
                                         const DLString &cmdPrefix, WebList *web = 0 )
{
    std::vector< std::pair<DLString,int> > tally;   // (canonical type name, count), first-seen order
    for ( size_t i = 0; i < entries.size( ); i++ ) {
        OBJ_INDEX_DATA *proto = get_obj_index( entries[i].vnum );
        DLString t = item_table.name( vault_entry_type( entries[i], proto ) );
        bool found = false;
        for ( size_t k = 0; k < tally.size( ); k++ )
            if ( tally[k].first == t ) { tally[k].second++; found = true; break; }
        if ( !found )
            tally.push_back( std::pair<DLString,int>( t, 1 ) );
    }

    std::ostringstream buf;
    for ( size_t k = 0; k < tally.size( ); k++ ) {
        if ( k > 0 )
            buf << "  ";
        buf << "{hc'" << cmdPrefix << " filter " << tally[k].first << "'"
            << vault_upper( vault_type_label( item_table.value( tally[k].first, true ), lang ) )
            << " (" << tally[k].second << "){x";

        if ( web && web->active( ) ) {
            DLString label = vault_type_label( item_table.value( tally[k].first, true ), lang )
                             + " (" + DLString( tally[k].second ) + ")";
            int row = web->row( label, tally[k].first,
                                lmsg( lang, "filter by type", "фильтр по типу", "фільтр за типом" ) );
            web->action( row, "filter", cmdPrefix + " filter " + tally[k].first );
        }
    }
    return DLString( buf.str( ) );
}

/*-------------------------------------------------------------------------
 * paging: every listing (list, find, filter, an ambiguous get) prints at most
 * VAULT_PAGE_SIZE rows per call, so a huge clan vault never floods the client.
 * Row numbers stay full-list indices.
 *------------------------------------------------------------------------*/
static const int VAULT_PAGE_SIZE = 100;

// One paged view and the command that asks for another page of it.
struct VaultPager {
    DLString cmd;       // English stem a link sends: 'vault [*Owner] find sword'
    DLString say;       // the same stem as the viewer types it
    bool linkable;      // false when a player word holds a quote: plain hint only
    int page;           // requested page, 1-based
    DLString typed;     // the page word as typed, echoed when that page doesn't exist
};

// A word with a space must be quoted to survive as one argument again, and so
// must one with '|', which the interpreter would split into two commands.
static DLString vault_quote_arg( const DLString &arg )
{
    if ( arg.find_first_of( " |" ) == DLString::npos )
        return arg;
    return DLString( "\"" ) + arg + "\"";
}

// cmdWord/sayWord: the subcommand in English and in the viewer's language.
// cmdArg/sayArg: the view's own argument (search word, type), empty for list.
static VaultPager vault_pager( const DLString &cmdPrefix, lang_t lang,
                               const DLString &cmdWord, const DLString &sayWord,
                               const DLString &cmdArg, const DLString &sayArg )
{
    VaultPager pg;
    pg.cmd = cmdPrefix + " " + cmdWord;
    pg.say = vault_say_prefix( cmdPrefix, lang ) + " " + sayWord;
    if ( !cmdArg.empty( ) )
        pg.cmd = pg.cmd + " " + vault_quote_arg( cmdArg );
    if ( !sayArg.empty( ) )
        pg.say = pg.say + " " + vault_quote_arg( sayArg );
    pg.linkable = cmdArg.find_first_of( "'\"" ) == DLString::npos
                  && sayArg.find_first_of( "'\"" ) == DLString::npos;
    pg.page = 1;
    return pg;
}

static VaultPager vault_pager_list( const DLString &cmdPrefix, lang_t lang )
{
    return vault_pager( cmdPrefix, lang, "list", lmsg( lang, "list", "список", "список" ),
                        DLString::emptyString, DLString::emptyString );
}

static VaultPager vault_pager_find( const DLString &cmdPrefix, lang_t lang, const DLString &kw )
{
    return vault_pager( cmdPrefix, lang, "find", lmsg( lang, "find", "найти", "знайти" ), kw, kw );
}

// The link sends the canonical type name. The hint shows the viewer's label
// when typing it resolves back to the same type, else the canonical name too
// (EN "tattoo" labels craft_tattoo but types as the religion-mark type).
static VaultPager vault_pager_filter( const DLString &cmdPrefix, lang_t lang, int ft )
{
    DLString canonical = item_table.name( ft );
    DLString label = vault_type_label( ft, lang );
    DLString sayArg = ( vault_type_lookup( label, lang ) == ft ) ? label : canonical;
    return vault_pager( cmdPrefix, lang, "filter", lmsg( lang, "filter", "фильтр", "фільтр" ),
                        canonical, sayArg );
}

// Optional page argument: a number is the page, anything else means page 1.
static void vault_pager_arg( VaultPager &pg, DLString &args )
{
    DLString arg = args.getOneArgument( );
    pg.typed = arg;
    pg.page = 1;
    if ( !arg.isNumber( ) || arg == "-" )
        return;
    if ( arg.size( ) > 6 )          // keep atoi in range; far past any real last page
        pg.page = 999999;
    else
        pg.page = atoi( arg.c_str( ) );
}

static int vault_page_count( int total )
{
    return ( total + VAULT_PAGE_SIZE - 1 ) / VAULT_PAGE_SIZE;
}

// '<stem> <page>' as a hint. The link label carries no quotes: a client that
// refuses the cmd attribute sends the label instead, and that must still be the
// working command, not a quote-led 'say'.
static DLString vault_page_link( const VaultPager &pg, int page )
{
    if ( !pg.linkable )
        return fmt( 0, "{y'%s %d'{x", pg.say.c_str( ), page );
    return fmt( 0, "{y'{hc'%s %d'%s %d{hx'{x", pg.cmd.c_str( ), page, pg.say.c_str( ), page );
}

// Settle pg.page against 'total' rows. Past the end: with fallback show page 1
// (find, where a trailing number may belong to the item name), otherwise print
// one line naming the last page and return false.
static bool vault_page_valid( Character *ch, int total, VaultPager &pg, lang_t lang, bool fallback )
{
    int pages = vault_page_count( total );
    if ( pg.page >= 1 && pg.page <= pages )
        return true;

    if ( fallback ) {
        pg.page = 1;
        return true;
    }

    ch->pecho( lmsg( lang,
        "There is no page %s. The last one is %s.",
        "Страницы %s нет. Последняя -- %s.",
        "Сторінки %s немає. Остання -- %s." ),
        pg.typed.c_str( ), vault_page_link( pg, pages ).c_str( ) );
    return false;
}

// Web list window title, set only when there is more than one page.
static DLString vault_page_title( int total, const VaultPager &pg, lang_t lang )
{
    int pages = vault_page_count( total );
    if ( pages <= 1 )
        return DLString::emptyString;
    return fmt( 0, lmsg( lang,
        "Vault, page %d of %d",
        "Хранилище, страница %d из %d",
        "Сховище, сторінка %d з %d" ), pg.page, pages );
}

// "Page X of Y." right under a header, so a screen reader hears it before the rows.
static void vault_page_header( Character *ch, int total, const VaultPager &pg, lang_t lang )
{
    int pages = vault_page_count( total );
    if ( pages <= 1 )
        return;
    ch->pecho( lmsg( lang,
        "Page %d of %d.",
        "Страница %d из %d.",
        "Сторінка %d з %d." ), pg.page, pages );
}

// The web list's own "next page" row: verb 'open' shows the answer as the next
// list in the same window.
static void vault_page_web_next( WebList &web, int total, const VaultPager &pg, lang_t lang )
{
    if ( !web.active( ) || !pg.linkable || pg.page >= vault_page_count( total ) )
        return;
    int row = web.row( lmsg( lang, "Next page", "Следующая страница", "Наступна сторінка" ), "next" );
    web.action( row, "open", pg.cmd + " " + DLString( pg.page + 1 ) );
}

// "Page X of Y. Next: ..." -- only while more pages follow.
static void vault_page_footer( Character *ch, int total, const VaultPager &pg, lang_t lang,
                               const DLString &cmdPrefix )
{
    int pages = vault_page_count( total );
    if ( pg.page >= pages )
        return;

    ch->pecho( lmsg( lang,
        "Page %d of %d. Next: %s. Or narrow with {y'%s find <word>'{x.",
        "Страница %d из %d. Дальше: %s. Или сузь через {y'%s найти <слово>'{x.",
        "Сторінка %d з %d. Далі: %s. Або звузь через {y'%s знайти <слово>'{x." ),
        pg.page, pages, vault_page_link( pg, pg.page + 1 ).c_str( ),
        vault_say_prefix( cmdPrefix, lang ).c_str( ) );
}

// Full listing. Over 50 entries collapses to the per-type overview unless
// forceFull (explicit 'vault list' / 'vault all'), which shows the page named
// in pageArgs, VAULT_PAGE_SIZE rows at a time.
static void vault_list( Character *ch, const std::vector<BankEntry> &entries,
                        lang_t lang, const DLString &ownerLabel, const DLString &cmdPrefix,
                        bool forceFull, DLString pageArgs, const DLString &kind )
{
    bool isClan   = ( kind == "clan" );
    bool isShared = ( kind == "account" );

    if ( entries.empty( ) ) {
        if ( !ownerLabel.empty( ) )
            ch->pecho( lmsg( lang,
                "%s's vault is empty.",
                "Хранилище %s пусто.",
                "Сховище %s порожнє." ), ownerLabel.c_str( ) );
        else if ( isClan )
            ch->pecho( lmsg( lang,
                "The clan vault is empty.",
                "Клановое хранилище пусто.",
                "Кланове сховище порожнє." ) );
        else if ( isShared )
            ch->pecho( lmsg( lang,
                "Your account's shared vault is empty.",
                "Общее хранилище твоей учетной записи пусто.",
                "Спільне сховище твого облікового запису порожнє." ) );
        else
            ch->pecho( lmsg( lang,
                "Your vault is empty.",
                "Твое хранилище пусто.",
                "Твоє сховище порожнє." ) );
        return;
    }

    int total = (int)entries.size( );
    VaultPager pg = vault_pager_list( cmdPrefix, lang );
    if ( forceFull )            // bare 'vault' at <= 50 entries is a single page
        vault_pager_arg( pg, pageArgs );
    if ( !vault_page_valid( ch, total, pg, lang, false ) )
        return;

    // Count header -- amount-aware noun via %I (1 предмет / 3 предмета / 17 предметов).
    if ( !ownerLabel.empty( ) )
        ch->pecho( lmsg( lang,
            "%s's vault holds %d %Iitem|items|items:",
            "В хранилище %s хранится %d %Iпредмет|предмета|предметов:",
            "У сховищі %s зберігається %d %Iпредмет|предмети|предметів:" ),
            ownerLabel.c_str( ), (int)entries.size( ), (int)entries.size( ) );
    else if ( isClan )
        ch->pecho( lmsg( lang,
            "The clan vault holds %d %Iitem|items|items:",
            "В клановом хранилище хранится %d %Iпредмет|предмета|предметов:",
            "У клановому сховищі зберігається %d %Iпредмет|предмети|предметів:" ),
            (int)entries.size( ), (int)entries.size( ) );
    else if ( isShared )
        ch->pecho( lmsg( lang,
            "Your account's shared vault holds %d %Iitem|items|items:",
            "В общем хранилище твоей учетной записи хранится %d %Iпредмет|предмета|предметов:",
            "У спільному сховищі твого облікового запису зберігається %d %Iпредмет|предмети|предметів:" ),
            (int)entries.size( ), (int)entries.size( ) );
    else
        ch->pecho( lmsg( lang,
            "Your vault holds %d %Iitem|items|items:",
            "В твоем хранилище хранится %d %Iпредмет|предмета|предметов:",
            "У твоєму сховищі зберігається %d %Iпредмет|предмети|предметів:" ),
            (int)entries.size( ), (int)entries.size( ) );

    WebList web( ch, "vault",
                 forceFull ? vault_page_title( total, pg, lang ) : DLString::emptyString );

    if ( entries.size( ) > 50 && !forceFull ) {
        ch->pecho( lmsg( lang,
            "Too many to list in full -- pick a type, or narrow with {y'%s find <word>'{x:",
            "Слишком много, чтобы показать все -- выбери тип или сузь через {y'%s найти <слово>'{x:",
            "Забагато, щоб показати все -- обери тип або звузь через {y'%s знайти <слово>'{x:" ),
            vault_say_prefix( cmdPrefix, lang ).c_str( ) );
        ch->pecho( "%s", vault_type_summary_line( entries, lang, cmdPrefix, &web ).c_str( ) );
        web.send( );
        ch->pecho( lmsg( lang,
            "({y'%s list'{x shows every entry, page by page.)",
            "({y'%s список'{x покажет все записи по страницам.)",
            "({y'%s список'{x покаже всі записи посторінково.)" ), vault_say_prefix( cmdPrefix, lang ).c_str( ) );
        return;
    }

    vault_page_header( ch, total, pg, lang );
    int from = ( pg.page - 1 ) * VAULT_PAGE_SIZE;
    int to = std::min( total, from + VAULT_PAGE_SIZE );
    for ( int i = from; i < to; i++ )
        vault_show_entry( ch, i + 1, entries[i], lang, cmdPrefix, &web );
    vault_page_web_next( web, total, pg, lang );

    ch->pecho( lmsg( lang,
        "Use {y'%s get <number|name>'{x to take one out, {y'%s find <word>'{x to search. By type:",
        "Команда {y'%s взять <номер|название>'{x достанет предмет, {y'%s найти <слово>'{x -- поищет. По типу:",
        "Команда {y'%s взяти <номер|назва>'{x дістане предмет, {y'%s знайти <слово>'{x -- пошукає. За типом:" ),
        vault_say_prefix( cmdPrefix, lang ).c_str( ), vault_say_prefix( cmdPrefix, lang ).c_str( ) );
    ch->pecho( "%s", vault_type_summary_line( entries, lang, cmdPrefix, &web ).c_str( ) );
    web.send( );
    vault_page_footer( ch, total, pg, lang, cmdPrefix );
}

/*-------------------------------------------------------------------------
 * subcommand word sets
 *------------------------------------------------------------------------*/
static const char *WORDS_PUT[]    = { "put", "store", "deposit", "положить", "сложить", "депозит", "покласти", "класти", 0 };
static const char *WORDS_GET[]    = { "get", "take", "withdraw", "взять", "снять", "взяти", "зняти", "дістати", 0 };
static const char *WORDS_FIND[]   = { "find", "search", "найти", "искать", "знайти", "шукати", 0 };
static const char *WORDS_FILTER[] = { "filter", "type", "фильтр", "фільтр", "тип", 0 };
static const char *WORDS_LIST[]   = { "list", "all", "список", "все", "усе", 0 };
static const char *WORDS_LEVEL[]  = { "level", "lvl", "уровень", "рівень", 0 };

// 'vault level' range: "30" is up to 30, "30-50" a range, either end of a
// range may be left out ("30-", "-50"). False on anything else.
static bool vault_level_range( const DLString &arg, int &lo, int &hi )
{
    DLString::size_type dash = arg.find( '-' );
    DLString loStr, hiStr = arg;
    if ( dash != DLString::npos ) {
        loStr = arg.substr( 0, dash );
        hiStr = arg.substr( dash + 1 );
    }
    if ( loStr.empty( ) && hiStr.empty( ) )
        return false;
    // Plain digits only: isNumber() takes a leading '-', which "30--5" would sneak in.
    if ( loStr.size( ) > 4 || hiStr.size( ) > 4
         || loStr.find_first_not_of( "0123456789" ) != DLString::npos
         || hiStr.find_first_not_of( "0123456789" ) != DLString::npos )
        return false;
    lo = loStr.empty( ) ? 0 : atoi( loStr.c_str( ) );
    hi = hiStr.empty( ) ? 9999 : atoi( hiStr.c_str( ) );
    if ( lo > hi )
        std::swap( lo, hi );
    return true;
}

// Print the entries at the given ORIGINAL full-list indices (so the row numbers
// match what 'vault get <n>' expects), then the get hint. Used by find, filter
// and an ambiguous get. Shows pg.page of the hits, already settled by
// vault_page_valid. webFrame false prints text only: a list window re-sends the
// command that opened it after every Get, so only a command that is safe to
// repeat (find, filter) may open one -- never 'vault get <word>'.
static void vault_show_rows( Character *ch, const std::vector<BankEntry> &entries,
                             const std::vector<int> &hitIdx, lang_t lang, const DLString &cmdPrefix,
                             const VaultPager &pg, bool webFrame )
{
    int total = (int)hitIdx.size( );
    WebList web( ch, "vault", vault_page_title( total, pg, lang ) );
    WebList *frame = webFrame ? &web : 0;

    vault_page_header( ch, total, pg, lang );
    int from = ( pg.page - 1 ) * VAULT_PAGE_SIZE;
    int to = std::min( total, from + VAULT_PAGE_SIZE );
    for ( int k = from; k < to; k++ )
        vault_show_entry( ch, hitIdx[k] + 1, entries[ hitIdx[k] ], lang, cmdPrefix, frame );

    if ( frame != 0 ) {
        vault_page_web_next( *frame, total, pg, lang );
        frame->send( );
    }

    ch->pecho( lmsg( lang,
        "Take one out with {y'%s get <number>'{x.",
        "Достать: {y'%s взять <номер>'{x.",
        "Дістати: {y'%s взяти <номер>'{x." ), vault_say_prefix( cmdPrefix, lang ).c_str( ) );
    vault_page_footer( ch, total, pg, lang, cmdPrefix );
}

/*-------------------------------------------------------------------------
 * the shared subcommand engine
 *------------------------------------------------------------------------*/
/* Both the personal vault (bank gate + player key) and
 * the clan vault (clan-hall gate + clan key) resolve their (kind,key) cell in
 * CMDRUN(vault) below, then funnel here for put/get/find/filter/list. `args` is
 * the argument tail after the optional '*<name>' override has been consumed. */
static void vault_run_ops( Character *ch, const DLString &kind, const DLString &key,
                           const DLString &ownerLabel, DLString args, lang_t lang )
{
    DLString peek = args.getOneArgument( );
    DLString sub = vault_lower( peek );
    DLString cmdPrefix = vault_cmd_prefix( ownerLabel );
    // Clan cell (no override) is labelled "the clan vault" instead of "your vault"
    // so a member never mistakes the shared store for their personal one.
    bool isClan = ( kind == "clan" );

    /*---- vault put <item> / put all / put all.<kw> ------------------------*/
    if ( vault_word_in( sub, WORDS_PUT ) ) {
        DLString itemArg = args.getOneArgument( );
        if ( itemArg.empty( ) ) {
            ch->pecho( lmsg( lang,
                "Store what?",
                "Убрать в хранилище что?",
                "Сховати що?" ) );
            return;
        }

        bool bulkAll = arg_is_all( itemArg );
        bool bulkDot = !bulkAll && arg_is_alldot( itemArg );

        if ( bulkAll || bulkDot ) {
            DLString kw;
            if ( bulkDot ) {
                size_t dot = itemArg.find( '.' );
                kw = ( dot != DLString::npos ) ? DLString( itemArg.substr( dot + 1 ) ) : DLString( "" );
            }

            int stored = 0, skipped = 0;
            Object *obj_next = 0;
            for ( Object *obj = ch->carrying; obj != 0; obj = obj_next ) {
                obj_next = obj->next_content;                 // capture: bank_deposit extracts obj
                if ( obj->wear_loc != wear_none )             // never bank worn gear
                    continue;
                if ( !ch->can_see( obj ) )
                    continue;
                if ( bulkDot && !obj_has_name( obj, kw, ch ) )
                    continue;

                if ( vault_policy_reason( obj ) != 0 ) { skipped++; continue; }
                if ( !bank_deposit( obj, kind, key ) )  { skipped++; continue; }
                stored++;
            }

            if ( stored > 0 )
                ch->getPC( )->save( );

            if ( stored == 0 && skipped == 0 ) {
                ch->pecho( lmsg( lang,
                    "You have nothing like that to store.",
                    "У тебя нет такого, чтобы убрать в хранилище.",
                    "У тебе немає такого, щоб сховати у сховище." ) );
                return;
            }

            if ( !ownerLabel.empty( ) )
                ch->pecho( lmsg( lang,
                    "You store %d %Iitem|items|items in %s's vault.",
                    "Ты убираешь %d %Iпредмет|предмета|предметов в хранилище %s.",
                    "Ти ховаєш %d %Iпредмет|предмети|предметів до сховища %s." ), stored, stored, ownerLabel.c_str( ) );
            else if ( isClan )
                ch->pecho( lmsg( lang,
                    "You store %d %Iitem|items|items in the clan vault.",
                    "Ты убираешь %d %Iпредмет|предмета|предметов в клановое хранилище.",
                    "Ти ховаєш %d %Iпредмет|предмети|предметів до кланового сховища." ), stored, stored );
            else
                ch->pecho( lmsg( lang,
                    "You store %d %Iitem|items|items in your vault.",
                    "Ты убираешь %d %Iпредмет|предмета|предметов в свое хранилище.",
                    "Ти ховаєш %d %Iпредмет|предмети|предметів до свого сховища." ), stored, stored );

            if ( skipped > 0 )
                ch->pecho( lmsg( lang,
                    "Skipped %d %Iitem|items|items (unique, timed, hero rewards or unstorable).",
                    "Пропущено %d %Iпредмет|предмета|предметов (уникальные, с таймером, награды квестора или несохраняемые).",
                    "Пропущено %d %Iпредмет|предмети|предметів (унікальні, з таймером, нагороди квестора або незберігані)." ), skipped, skipped );
            return;
        }

        Object *obj = get_obj_carry( ch, itemArg );
        if ( obj == 0 ) {
            ch->pecho( lmsg( lang,
                "You aren't carrying '%s'.",
                "У тебя нет с собой '%s'.",
                "У тебе немає з собою '%s'." ), itemArg.c_str( ) );
            return;
        }

        int reason = vault_policy_reason( obj );
        if ( reason == 1 ) {
            ch->pecho( lmsg( lang,
                "Limited items can't be stored in a vault yet.",
                "Уникальные предметы пока нельзя убирать в хранилище.",
                "Унікальні предмети поки не можна ховати у сховище." ) );
            return;
        }
        if ( reason == 2 ) {
            ch->pecho( lmsg( lang,
                "Items with a running timer can't be stored.",
                "Предметы с активным таймером нельзя убрать в хранилище.",
                "Предмети з активним таймером ховати не можна." ) );
            return;
        }
        if ( reason == 3 ) {
            ch->pecho( lmsg( lang,
                "Hero rewards from the quest master can't be stored in a vault.",
                "Награды квестора нельзя убрать в хранилище.",
                "Нагороди квестора не можна ховати у сховище." ) );
            return;
        }

        // Capture name BEFORE deposit: bank_deposit extracts obj (obj is gone
        // after a true return, and must not be dereferenced).
        DLString name = obj->getShortDescr( '4', lang );   // accusative: "store <acc> in the vault"

        if ( !bank_deposit( obj, kind, key ) ) {
            ch->pecho( lmsg( lang,
                "That can't be stored in a vault.",
                "Это нельзя убрать в хранилище.",
                "Це не можна сховати у сховище." ) );
            return;
        }

        if ( !ownerLabel.empty( ) )
            ch->pecho( lmsg( lang,
                "You store %s in %s's vault.",
                "Ты убираешь %s в хранилище %s.",
                "Ти ховаєш %s до сховища %s." ), name.c_str( ), ownerLabel.c_str( ) );
        else if ( isClan )
            ch->pecho( lmsg( lang,
                "You store %s in the clan vault.",
                "Ты убираешь %s в клановое хранилище.",
                "Ти ховаєш %s до кланового сховища." ), name.c_str( ) );
        else
            ch->pecho( lmsg( lang,
                "You store %s in your vault.",
                "Ты убираешь %s в свое хранилище.",
                "Ти ховаєш %s до свого сховища." ), name.c_str( ) );

        // Persist the inventory change now: the cell is on disk instantly, so
        // save ch too or a crash inside the ~60s autosave window would leave the
        // pfile still holding the item (dupe on withdraw). ch is who lost it,
        // including the immortal owner-override case.
        ch->getPC( )->save( );
        return;
    }

    /*---- vault find <word> ------------------------------------------------*/
    if ( vault_word_in( sub, WORDS_FIND ) ) {
        DLString kw = args.getOneArgument( );
        if ( kw.empty( ) ) {
            ch->pecho( lmsg( lang, "Find what?", "Найти что?", "Знайти що?" ) );
            return;
        }
        VaultPager pg = vault_pager_find( cmdPrefix, lang, kw );
        vault_pager_arg( pg, args );

        std::vector<BankEntry> entries;
        vault_browse_sorted( kind, key, entries, lang );

        // Keep ORIGINAL indices: 'vault get <n>' numbers the full list, so the
        // rows shown here must carry their full-list number, not a 1..N reindex.
        DLString kwLower = kw.toLower( );
        std::vector<int> hitIdx;
        for ( size_t i = 0; i < entries.size( ); i++ ) {
            OBJ_INDEX_DATA *proto = get_obj_index( entries[i].vnum );
            if ( vault_entry_matches( entries[i], proto, lang, kwLower ) )
                hitIdx.push_back( (int)i );
        }

        if ( hitIdx.empty( ) ) {
            ch->pecho( lmsg( lang,
                "Nothing in the vault matches '%s'.",
                "В хранилище нет ничего похожего на '%s'.",
                "У сховищі нема нічого схожого на '%s'." ), kw.c_str( ) );
            return;
        }

        // A trailing number past the last page may be part of the item's name.
        vault_page_valid( ch, (int)hitIdx.size( ), pg, lang, true );

        ch->pecho( lmsg( lang,
            "Vault entries matching '%s':",
            "Записи хранилища по '%s':",
            "Записи сховища за '%s':" ), kw.c_str( ) );
        vault_show_rows( ch, entries, hitIdx, lang, cmdPrefix, pg, true );
        return;
    }

    /*---- vault filter [<type>] --------------------------------------------*/
    if ( vault_word_in( sub, WORDS_FILTER ) ) {
        DLString typeArg = args.getOneArgument( );

        std::vector<BankEntry> entries;
        vault_browse_sorted( kind, key, entries, lang );

        // No type given -> show the per-type overview of what's actually there.
        if ( typeArg.empty( ) ) {
            if ( entries.empty( ) ) {
                vault_list( ch, entries, lang, ownerLabel, cmdPrefix, true, DLString::emptyString, kind );
                return;
            }
            ch->pecho( lmsg( lang,
                "Filter by which item type?",
                "Отфильтровать по какому типу?",
                "Відфільтрувати за яким типом?" ) );
            ch->pecho( "%s", vault_type_summary_line( entries, lang, cmdPrefix ).c_str( ) );
            return;
        }

        int ft = vault_type_lookup( typeArg, lang );
        if ( ft == NO_FLAG ) {
            ch->pecho( lmsg( lang,
                "Unknown item type '%s'.",
                "Неизвестный тип предмета '%s'.",
                "Невідомий тип предмета '%s'." ), typeArg.c_str( ) );
            return;
        }

        std::vector<int> hitIdx;
        for ( size_t i = 0; i < entries.size( ); i++ ) {
            OBJ_INDEX_DATA *proto = get_obj_index( entries[i].vnum );
            if ( vault_entry_type( entries[i], proto ) == ft )
                hitIdx.push_back( (int)i );
        }

        if ( hitIdx.empty( ) ) {
            ch->pecho( lmsg( lang,
                "No %s in the vault.",
                "В хранилище нет ни одного типа '%s'.",
                "У сховищі нема жодного типу '%s'." ), vault_type_label( ft, lang ).c_str( ) );
            return;
        }

        VaultPager pg = vault_pager_filter( cmdPrefix, lang, ft );
        vault_pager_arg( pg, args );
        if ( !vault_page_valid( ch, (int)hitIdx.size( ), pg, lang, false ) )
            return;

        ch->pecho( lmsg( lang,
            "Vault entries of type %s:",
            "Записи хранилища типа %s:",
            "Записи сховища типу %s:" ), vault_type_label( ft, lang ).c_str( ) );
        vault_show_rows( ch, entries, hitIdx, lang, cmdPrefix, pg, true );
        return;
    }

    /*---- vault level <n|lo-hi> [<page>] ----------------------------------*/
    if ( vault_word_in( sub, WORDS_LEVEL ) ) {
        DLString rangeArg = args.getOneArgument( );
        int lo, hi;
        if ( rangeArg.empty( ) || !vault_level_range( rangeArg, lo, hi ) ) {
            ch->pecho( lmsg( lang,
                "Which levels? {y'%1$s level 30'{x shows level 30 and below, {y'%1$s level 30-50'{x a range.",
                "Какие уровни? {y'%1$s уровень 30'{x покажет 30 уровень и ниже, {y'%1$s уровень 30-50'{x -- промежуток.",
                "Які рівні? {y'%1$s рівень 30'{x покаже 30 рівень і нижче, {y'%1$s рівень 30-50'{x -- проміжок." ),
                vault_say_prefix( cmdPrefix, lang ).c_str( ) );
            return;
        }

        std::vector<BankEntry> entries;
        vault_browse_sorted( kind, key, entries, lang );

        std::vector<int> hitIdx;
        for ( size_t i = 0; i < entries.size( ); i++ ) {
            OBJ_INDEX_DATA *proto = get_obj_index( entries[i].vnum );
            int lvl = vault_entry_level( entries[i], proto );
            if ( lvl >= lo && lvl <= hi )
                hitIdx.push_back( (int)i );
        }

        if ( hitIdx.empty( ) ) {
            ch->pecho( lmsg( lang,
                "Nothing in the vault of level %s.",
                "В хранилище нет ничего %s уровня.",
                "У сховищі нема нічого %s рівня." ), rangeArg.c_str( ) );
            return;
        }

        VaultPager pg = vault_pager( cmdPrefix, lang, "level",
                                     lmsg( lang, "level", "уровень", "рівень" ), rangeArg, rangeArg );
        vault_pager_arg( pg, args );
        if ( !vault_page_valid( ch, (int)hitIdx.size( ), pg, lang, false ) )
            return;

        if ( lo == 0 )
            ch->pecho( lmsg( lang,
                "Vault entries of level %d and below:",
                "Записи хранилища %d уровня и ниже:",
                "Записи сховища %d рівня і нижче:" ), hi );
        else
            ch->pecho( lmsg( lang,
                "Vault entries of level %d to %d:",
                "Записи хранилища с %d по %d уровень:",
                "Записи сховища з %d по %d рівень:" ), lo, hi );
        vault_show_rows( ch, entries, hitIdx, lang, cmdPrefix, pg, true );
        return;
    }

    /*---- vault list -------------------------------------------------------*/
    // Bare 'vault' collapses a >50 list to the per-type overview; an explicit
    // 'vault list [<page>]' / 'vault all [<page>]' pages the full list. arg_is_all catches every
    // localized "all" synonym (всі/усі/всё/всем/усім...) so a bare all-token
    // always LISTS -- bulk withdrawal stays reachable only via 'vault get all'.
    if ( sub.empty( ) || vault_word_in( sub, WORDS_LIST ) || arg_is_all( sub ) ) {
        std::vector<BankEntry> entries;
        vault_browse_sorted( kind, key, entries, lang );
        vault_list( ch, entries, lang, ownerLabel, cmdPrefix, !sub.empty( ), args, kind );
        return;
    }

    /*---- vault get <n|word> / get all / get all.<kw>  (and bare 'vault <n>') */
    // Anything not matched above is a withdrawal target: an explicit 'get', a
    // bare number, a bare keyword, or all / all.<kw>.
    DLString target;
    if ( vault_word_in( sub, WORDS_GET ) )
        target = args.getOneArgument( );
    else
        target = peek;              // bare 'vault <n>' / 'vault <word>'

    if ( target.empty( ) ) {
        ch->pecho( lmsg( lang, "Take out what?", "Достать что?", "Дістати що?" ) );
        return;
    }

    std::vector<BankEntry> entries;
    vault_browse_sorted( kind, key, entries, lang );
    if ( entries.empty( ) ) {
        vault_list( ch, entries, lang, ownerLabel, cmdPrefix, true, DLString::emptyString, kind );   // prints the empty message
        return;
    }

    bool bulkAll = arg_is_all( target );
    bool bulkDot = !bulkAll && arg_is_alldot( target );

    if ( bulkAll || bulkDot ) {
        DLString kw;
        if ( bulkDot ) {
            size_t dot = target.find( '.' );
            kw = ( dot != DLString::npos ) ? DLString( target.substr( dot + 1 ) ).toLower( ) : DLString( "" );
        }

        // Collect target Ids up front -- Ids are stable across withdrawals, so a
        // withdrawal that unlinks a cell can't disturb the rest of the loop.
        std::vector<long long> ids;
        int foreign = 0;
        for ( size_t i = 0; i < entries.size( ); i++ ) {
            if ( bulkDot ) {
                OBJ_INDEX_DATA *proto = get_obj_index( entries[i].vnum );
                if ( !vault_entry_matches( entries[i], proto, lang, kw ) )
                    continue;
            }
            if ( vault_entry_foreign( ch, entries[i] ) ) {
                foreign++;
                continue;
            }
            ids.push_back( entries[i].id );
        }

        if ( foreign > 0 )
            ch->pecho( lmsg( lang,
                "%d personal %Iitem|items|items %Ibelongs|belong|belong to another character -- only the owner can take %Iit|them|them out.",
                "%d %Iименной|именных|именных %Iпредмет|предмета|предметов %Iпринадлежит|принадлежат|принадлежат другому персонажу -- достать %Iего|их|их может только владелец.",
                "%d %Iіменний|іменні|іменних %Iпредмет|предмети|предметів %Iналежить|належать|належать іншому персонажу -- дістати %Iйого|їх|їх може лише власник." ),
                foreign, foreign, foreign, foreign, foreign );

        if ( ids.empty( ) && foreign > 0 )
            return;

        if ( ids.empty( ) ) {
            ch->pecho( lmsg( lang,
                "Nothing in the vault matches '%s'.",
                "В хранилище нет ничего похожего на '%s'.",
                "У сховищі нема нічого схожого на '%s'." ), target.c_str( ) );
            return;
        }

        int got = 0;
        for ( size_t k = 0; k < ids.size( ); k++ )
            if ( bank_withdraw_entry( ch, kind, key, ids[k] ) )
                got++;

        if ( got > 0 )
            ch->getPC( )->save( );

        ch->pecho( lmsg( lang,
            "You take %d %Iitem|items|items out of the vault.",
            "Ты достаешь %d %Iпредмет|предмета|предметов из хранилища.",
            "Ти дістаєш %d %Iпредмет|предмети|предметів зі сховища." ), got, got );

        int failed = (int)ids.size( ) - got;
        if ( failed > 0 )
            ch->pecho( lmsg( lang,
                "Couldn't retrieve %d %Ientry|entries|entries (kept for a fix).",
                "Не удалось достать %d %Iзапись|записи|записей (сохранены для починки).",
                "Не вдалося дістати %d %Iзапис|записи|записів (збережено для полагодження)." ), failed, failed );
        return;
    }

    long long targetId = 0;
    int targetIdx = -1;
    bool found = false;

    if ( target.isNumber( ) ) {
        int n = atoi( target.c_str( ) );
        if ( n >= 1 && n <= (int)entries.size( ) ) {
            targetId = entries[n - 1].id;
            targetIdx = n - 1;
            found = true;
        }
        else {
            ch->pecho( lmsg( lang,
                "No entry number %d in the vault.",
                "В хранилище нет записи под номером %d.",
                "У сховищі нема запису під номером %d." ), n );
            return;
        }
    }
    else {
        // keyword: collect matches by display index
        DLString targetLower = target.toLower( );
        std::vector<int> matchIdx;
        for ( size_t i = 0; i < entries.size( ); i++ ) {
            OBJ_INDEX_DATA *proto = get_obj_index( entries[i].vnum );
            if ( vault_entry_matches( entries[i], proto, lang, targetLower ) )
                matchIdx.push_back( (int)i );
        }

        if ( matchIdx.empty( ) ) {
            ch->pecho( lmsg( lang,
                "Nothing in the vault matches '%s'.",
                "В хранилище нет ничего похожего на '%s'.",
                "У сховищі нема нічого схожого на '%s'." ), target.c_str( ) );
            return;
        }
        if ( matchIdx.size( ) > 1 ) {
            ch->pecho( lmsg( lang,
                "Several entries match '%s' -- pick a number:",
                "Несколько записей похожи на '%s' -- выбери номер:",
                "Декілька записів схожі на '%s' -- обери номер:" ), target.c_str( ) );
            // Same hits as 'vault find <target>', so its pages continue this list.
            VaultPager pg = vault_pager_find( cmdPrefix, lang, target );
            vault_show_rows( ch, entries, matchIdx, lang, cmdPrefix, pg, false );
            return;
        }

        targetId = entries[ matchIdx[0] ].id;
        targetIdx = matchIdx[0];
        found = true;
    }

    if ( !found )
        return;

    if ( vault_entry_foreign( ch, entries[targetIdx] ) ) {
        ch->pecho( lmsg( lang,
            "That is %s's personal item -- only they can take it out.",
            "Это именной предмет персонажа %s -- достать его может только владелец.",
            "Це іменний предмет персонажа %s -- дістати його може лише власник." ),
            vault_capitalize( entries[targetIdx].owner ).c_str( ) );
        return;
    }

    if ( !bank_withdraw_entry( ch, kind, key, targetId ) ) {
        ch->pecho( lmsg( lang,
            "Couldn't retrieve that entry -- it may be corrupt (kept for a fix).",
            "Не удалось достать эту запись -- возможно, она повреждена (сохранена для починки).",
            "Не вдалося дістати цей запис -- можливо, він пошкоджений (збережено для полагодження)." ) );
        return;
    }

    // Locate the just-materialized object by Id for a correct name.
    DLString name;
    for ( Object *o = ch->carrying; o != 0; o = o->next_content )
        if ( o->getID( ) == targetId ) {
            name = o->getShortDescr( '4', lang );   // accusative: "take <acc> out of the vault"
            break;
        }
    if ( name.empty( ) )
        name = lmsg( lang, "the item", "предмет", "предмет" );

    ch->pecho( lmsg( lang,
        "You take %s out of the vault.",
        "Ты достаешь %s из хранилища.",
        "Ти дістаєш %s зі сховища." ), name.c_str( ) );

    // Persist the pickup: the cell was unlinked on disk instantly, so save ch too
    // or a crash inside the ~60s autosave window would lose the item (gone from
    // both the vault and the pfile). ch is who received it.
    ch->getPC( )->save( );
}

/*-------------------------------------------------------------------------
 * the command -- resolve which cell the room context opens, then run the ops
 *
 * One command, two cells decided by the room: a bank room opens the caller's
 * PERSONAL vault (kind="player", key=pc name); a clan-hall room (its clan tag ==
 * the caller's clan) opens the CLAN vault (kind="clan", key=clan tag). Immortals
 * bypass the clan-membership requirement so they can service any hall they stand
 * in. The optional immortal override '*<name>' targets another cell of whichever
 * kind the current room implies (a player at a bank, a clan at a clan hall).
 * Flowers has no clan-tagged hall rooms, so its members never reach the clan
 * branch -- no clan vault, by design.
 *------------------------------------------------------------------------*/
CMDRUN( vault )
{
    lang_t lang = viewerLang( ch );

    if ( ch->is_npc( ) ) {
        ch->pecho( lmsg( lang, "Not for mobs.", "Не для мобов.", "Не для мобів." ) );
        return;
    }

    DLString args = constArguments;

    // Peek at a leading '*<name>' override without committing the consume until we
    // know it's a legit immortal override.
    DLString overrideName;
    {
        DLString probe = args;
        DLString first = probe.getOneArgument( );
        if ( !first.empty( ) && first.at( 0 ) == '*' ) {
            if ( !ch->is_immortal( ) ) {
                ch->pecho( lmsg( lang,
                    "Only immortals can open someone else's vault.",
                    "Только бессмертные могут открыть чужое хранилище.",
                    "Лише безсмертні можуть відкрити чуже сховище." ) );
                return;
            }
            overrideName = first.substr( 1 );
            args = probe;                        // commit: '*name' is now consumed
        }
    }

    // Context = the room. Clan hall takes precedence over a bank (a clan hall is
    // never also a money bank, but the order makes the intent explicit).
    bool atClanHall = ch->in_room != 0
        && ch->in_room->pIndexData->clan != clan_none
        && ( ch->is_immortal( ) || ch->in_room->pIndexData->clan == ch->getClan( ) );

    Behavior *bankBhv = behaviorManager->findExisting( "bank" );
    bool inBank = bankBhv != 0
        && ch->in_room != 0
        && ch->in_room->pIndexData->behaviors.isSet( bankBhv->getIndex( ) );

    DLString kind, key, ownerLabel;

    if ( atClanHall ) {
        kind = "clan";
        if ( !overrideName.empty( ) ) {
            if ( !vault_safe_name( overrideName ) ) {
                ch->pecho( lmsg( lang,
                    "Usage: vault *<clan> [subcommand]  (letters/digits only)",
                    "Использование: vault *<клан> [подкоманда]  (только буквы/цифры)",
                    "Використання: vault *<клан> [підкоманда]  (лише літери/цифри)" ) );
                return;
            }
            key = overrideName.toLower( );
            ownerLabel = vault_capitalize( overrideName );
        }
        else {
            // Member (or immortal) opens the hall's own clan cell.
            key = ch->in_room->pIndexData->clan.getName( ).toLower( );
        }
    }
    else if ( inBank ) {
        kind = "player";
        DLString charName;
        PCharacter *pch = 0;

        if ( !overrideName.empty( ) ) {
            if ( !vault_safe_name( overrideName ) ) {
                ch->pecho( lmsg( lang,
                    "Usage: vault *<owner> [subcommand]  (letters/digits only)",
                    "Использование: vault *<владелец> [подкоманда]  (только буквы/цифры)",
                    "Використання: vault *<власник> [підкоманда]  (лише літери/цифри)" ) );
                return;
            }
            charName = overrideName;
            ownerLabel = vault_capitalize( overrideName );
        }
        else {
            pch = ch->getPC( );
            if ( pch == 0 ) {
                ch->pecho( lmsg( lang,
                    "You have no vault.",
                    "У тебя нет хранилища.",
                    "У тебе немає сховища." ) );
                return;
            }
            charName = pch->getName( );
        }

        // Key is the pfile-canonical lowercase form (delete/rename cleanup and
        // the owner's own vault land on the same cell); label stays capitalized.
        key = charName.toLower( );

        // Grandfather/lift first, so a vault that already held items -- or an
        // unlock bought before the account link -- is never shown as locked.
        if ( pch != 0 )
            bank_vault_grandfather( pch );

        // An account-linked character opens the account's SHARED cell. Every
        // member's old personal cell is folded into it on open (entries are named
        // by unique object Id, so nothing collides), so an alt's items show up no
        // matter which character opens the vault first.
        DLString acct = bank_vault_account( charName );
        if ( !acct.empty( ) ) {
            std::list<DLString> members = AccountManager::charsOf( acct );
            for ( std::list<DLString>::const_iterator m = members.begin( ); m != members.end( ); m++ )
                bank_merge_owner( "player", m->toLower( ), "account", acct );

            kind = "account";
            key = acct;
        }

        if ( pch != 0 && !pch->is_immortal( ) && !bank_vault_unlocked( pch ) ) {
            ch->pecho( lmsg( lang,
                "Your vault is locked. Any questor opens it for 1000 quest points ({yquest buy vault{x) -- once for every character on your account.",
                "Твое хранилище закрыто. Любой квестор откроет его за 1000 квестовых очков ({yквест купить хранилище{x) -- один раз для всех персонажей твоей учетной записи.",
                "Твоє сховище зачинене. Будь-який квестор відчинить його за 1000 квестових очок ({yквест купити сховище{x) -- один раз для всіх персонажів твого облікового запису." ) );
            return;
        }
    }
    else {
        ch->pecho( lmsg( lang,
            "You need to be at a bank (for your own vault) or in your clan's hall (for the clan vault).",
            "Чтобы добраться до своего хранилища, нужно быть в банке, а до кланового -- в зале клана.",
            "Щоб дістатися до свого сховища, треба бути в банку, а до кланового -- у залі клану." ) );
        return;
    }

    vault_run_ops( ch, kind, key, ownerLabel, args, lang );
}
