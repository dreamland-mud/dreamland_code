/* $Id$
 *
 * ruffina, 2004
 */
#include <string.h>

#include "logstream.h"
#include "grammar_entities_impl.h"
#include "json_utils_ext.h"
#include "xmljsonvalue.h"
#include "olcstate.h"
#include "olc.h"
#include "sedit.h"
#include "eeedit.h"
#include "pcharacter.h"
#include "behavior.h"
#include "room.h"
#include "security.h"
#include "interp.h"
#include "arg_utils.h"
#include "websocketrpc.h"
#include "stringlist.h"
#include "olcops.h"
#include "globalbitvector.h"
#include "globalregistry.h"
#include "material-table.h"
#include "mobilespecial.h"


/*--------------------------------------------------------------------------
 * OLCCommand
 *-------------------------------------------------------------------------*/
OLCCommand::OLCCommand( const DLString &n ) : name( n )
{
}

const DLString& OLCCommand::getName( ) const
{
    return name;
}

short OLCCommand::getLog( ) const
{
    return LOG_ALWAYS;
}

bool OLCCommand::matches( const DLString &argument ) const
{
    // TODO match Russian names.
    return !argument.empty( ) && argument.strPrefix( name );
}

int OLCCommand::properOrder( Character * ) const
{
    return RC_ORDER_ERROR;
}

int OLCCommand::dispatch( const InterpretArguments &iargs )
{
    return RC_DISPATCH_OK;
}

int OLCCommand::dispatchOrder( const InterpretArguments &iargs )
{
    return RC_DISPATCH_NOT_HERE;
}

void OLCCommand::entryPoint( Character *ch, const DLString &cArguments )
{
    // Main method called from command interpreter
    
    char args[MAX_STRING_LENGTH];

    strcpy( args, cArguments.c_str( ) );
    run( ch->getPC( ), args );        
}

/*--------------------------------------------------------------------------
 * OLCInterpretLayer 
 *-------------------------------------------------------------------------*/
void
OLCInterpretLayer::putInto( )
{
    interp->put( this, CMDP_FIND, 5 );
}

bool 
OLCInterpretLayer::process( InterpretArguments &iargs )
{
    if (iargs.ch->is_npc( ))
        return true;
    
    OLCState::Pointer state = OLCState::getOLCState(iargs.d);
    if (!state) {
        return true;
    }

    // A command that reaches interpret() without going through the editor's
    // handle() (e.g. /api/force) has no owner, and every OLC command reads
    // owner->character. Treat it as if no editor were open.
    if (!state->isHandling( ))
        return true;
    
    if(iargs.cmdName.empty())
        iargs.cmdName = "show";

    if(iargs.cmdName == "?")
        iargs.cmdName = "olchelp";

    // A web menu pick: 'olcpick <key> <cmd> <args>'. Run it only on the entity
    // the menu was drawn for.
    if (iargs.cmdName == "olcpick") {
        DLString args = iargs.cmdArgs;
        DLString key = args.getOneArgument( );
        DLString current = state->getMenuKey( );

        if (key != current) {
            iargs.ch->pecho( "Это меню было нарисовано для {W%s{x, а сейчас открыт {W%s{x. Набери {y{hcshow{x и выбери заново.",
                             key.c_str( ), current.empty( ) ? "другой редактор" : current.c_str( ) );
            return false;
        }

        iargs.cmdName = args.getOneArgument( );
        iargs.cmdArgs = args;

        // An empty name would prefix-match the head of the command chain.
        if (iargs.cmdName.empty( ))
            iargs.cmdName = "show";
    }

    iargs.pCommand = state->findCommand( iargs.ch->getPC( ), iargs.cmdName );

    if (iargs.pCommand) 
        iargs.advance( );
    
    return true;
}

/*--------------------------------------------------------------------------
 * OLCState 
 *-------------------------------------------------------------------------*/
OLCState::OLCState() : lastChanged(false), pendingDone(false), aiAsked(false), aiVnum(0), aiDeferred(false), journalProfile("immortal"), journalSource("editor"),
                       fenceRoom(0), reached(false), owner(0), inSedit(false), strEditor(*this)
{
}

bool OLCState::fenceHolds( PCharacter *ch ) const
{
    return fenceRoom <= 0 || (ch->in_room && ch->in_room->vnum == fenceRoom);
}

void OLCState::journal( PCharacter *ch, const DLString &cmd, const DLString &args )
{
    lastChanged = true;
    pendingDone = true;
    olc_journal(ch->getName(), journalProfile, journalSource,
                getJournalKind(), getJournalVnum(), cmd, args);
}

DLString OLCState::getJournalKind( ) const
{
    return "olc";
}

DLString OLCState::getMenuKey( )
{
    int vnum = getJournalVnum( );
    if (vnum == 0)
        return DLString::emptyString;
    return olc_menu_key_part( getJournalKind( ) ) + ":" + DLString( vnum );
}

DLString OLCState::currentMenuKey;
bool OLCState::currentWeb = false;

OLCMenuKeyScope::OLCMenuKeyScope( const DLString &key, Character *viewer )
        : saved( OLCState::currentMenuKey ), savedWeb( OLCState::currentWeb )
{
    OLCState::currentMenuKey = key;
    OLCState::currentWeb = is_websock( viewer );
}

OLCMenuKeyScope::~OLCMenuKeyScope( )
{
    OLCState::currentMenuKey = saved;
    OLCState::currentWeb = savedWeb;
}

// Inside an editor the pick names the entity it was drawn for, see OLCInterpretLayer.
DLString olc_menu_id( const DLString &cmd )
{
    if (OLCState::currentMenuKey.empty( ))
        return cmd;
    return "olcpick " + OLCState::currentMenuKey + " " + cmd;
}

DLString olc_menu_key_part( const DLString &part )
{
    DLString result;
    for (auto c: part.colourStrip( )) {
        if (c == ' ')
            result += '_';
        else if (c != ',' && c != '\'' && c != '$')
            result += c;
    }
    return result;
}

int OLCState::getJournalVnum( ) const
{
    return 0;
}

OLCState::Pointer OLCState::getOLCState(Descriptor *d)
{
    OLCState::Pointer state;

    if (!d || d->handle_input.empty( ))
        return state;
    
    state = d->handle_input.front( ).getDynamicPointer<OLCState>( );
    return state;
}

int 
OLCState::handle(Descriptor *d, char *arg)
{
    int rc = 0;
    
    owner = d;
    if(inSedit.getValue( ))
        strEditor.eval(arg);
    else
        rc = InterpretHandler::handle(d, arg);
    owner = 0;

    return rc;
}

void OLCState::prompt( Descriptor *d )
{
    if(inSedit.getValue( ))
        strEditor.prompt(d);
    else
        statePrompt(d);
}

void OLCState::attach( PCharacter *ch ) 
{
    if (ch->desc)
        ch->desc->handle_input.push_front( this );
}

void OLCState::detach( PCharacter *ch ) 
{
    if (!ch->desc)
        return;

    handle_input_t::iterator i;
    handle_input_t &hi = ch->desc->handle_input;

    for(i = hi.begin(); i != hi.end(); i++)
        if(**i == this) {
            hi.erase(i);
            return;
        }
}


bool OLCState::can_edit( Character *ch, int vnum )
{
    if (!ch->is_npc( )) {
        XMLAttributeOLC::Pointer attr;
        int sec = ch->getPC( )->getSecurity();
        
        if (sec <= 0)
            return false;
        else if (sec > 9)
            return true;
            
        attr = ch->getPC( )->getAttributes( ).findAttr<XMLAttributeOLC>( "olc" );
        
        if (attr) {
            XMLAttributeOLC::RangeList::iterator i;
            for (i = attr->vnums.begin( ); i != attr->vnums.end( ); i++) 
                if (i->minVnum <= vnum && vnum <= i->maxVnum)
                    return true;
        }
    }

    return false;
}

bool OLCState::can_edit( Character *ch, AreaIndexData *pArea )
{
    if (!ch->is_npc( )) {
        XMLAttributeOLC::Pointer attr;
        int a = pArea->min_vnum, b = pArea->max_vnum;
        int sec = ch->getPC( )->getSecurity();
        
        if (sec <= 0)
            return false;
        else if (sec > 9)
            return true;
            
        attr = ch->getPC( )->getAttributes( ).findAttr<XMLAttributeOLC>( "olc" );

        if (attr) {
            XMLAttributeOLC::RangeList::iterator i;
            for (i = attr->vnums.begin( ); i != attr->vnums.end( ); i++) 
                if ((a <= i->minVnum && i->maxVnum <= b)
                    || (i->minVnum <= b && b <= i->maxVnum)
                    || (i->minVnum <= a && a <= i->maxVnum))
                {
                    return true;
                }
        }
                
    }

    return false;
}

/* returns corresponding area pointer for mob/room/obj vnum */
AreaIndexData *OLCState::get_vnum_area(int vnum)
{
    for(auto &pArea: areaIndexes)
        if (vnum >= pArea->min_vnum && vnum <= pArea->max_vnum)
            return pArea;
        
    return 0;
}

static const char * SEDIT_SYNTAX = ""
"{gВход во встроенный редактор. {y{hcq{hx{g - выход, {y{hch{hx{g - справка.{x\r\n";

bool
OLCState::sedit(DLString &original)
{
    if(inSedit.getValue( )) {
        ostringstream os;
        strEditor.lines.tostream(os);
        original = os.str( );
        inSedit.setValue( false );
        return true;
    } else {
        strEditor.clear( );
        strEditor.setBuffer( original );
        strEditor.clear_undo( );
        inSedit.setValue( true );

        if (owner && owner->character)
            owner->character->send_to(SEDIT_SYNTAX);

        return false;
    }
}

bool
OLCState::sedit(XMLString &original)
{
    DLString orig = original.getValue( );

    if(!sedit(orig))
        return false;
    
    original.setValue(orig);
    return true;
}

bool
OLCState::xmledit(XMLDocument::Pointer &xml)
{
    ostringstream os;
    if(xml)
        xml->save( os );
    
    DLString buf = os.str( );
    
    if(!sedit(buf))
        return false;

    try {
        XMLDocument::Pointer doc(NEW);
        istringstream is( buf );
        doc->load( is );

        if (!doc->getFirstNode())
            throw Exception("empty root node. Use 'behavior clear' instead.");

        xml = doc;
        return true;
    } catch (const exception &e) {
        owner->send((DLString("XML parse error: ") + e.what( ) + "\r\n").c_str( ));
    }
    return false;
}

/**
 * Serialize a legacy behavior XML blob into the web editor (Monaco popup),
 * same mechanism as 'desc web' etc. On save the client replays 'saveCommand',
 * which is expected to call xmleditPaste() to parse the edited text back.
 */
bool
OLCState::xmleditWeb(XMLDocument::Pointer &xml, const DLString &saveCommand)
{
    ostringstream os;
    if (xml)
        xml->save( os );

    return editorWeb(os.str( ), saveCommand);
}

/**
 * Parse the web editor buffer (filled by editor_save) back into an XML blob.
 * Mirrors xmledit()'s parse+validate, but reads from the 'edstate' buffer
 * instead of the inline string editor.
 */
bool
OLCState::xmleditPaste(XMLDocument::Pointer &xml)
{
    PCharacter *ch = owner->character->getPC();
    DLString buf = ch->getAttributes().getAttr<XMLAttributeEditorState>("edstate")->regs[0].dump( );

    try {
        XMLDocument::Pointer doc(NEW);
        istringstream is( buf );
        doc->load( is );

        if (!doc->getFirstNode())
            throw Exception("empty root node. Use 'oldbehavior clear' instead.");

        xml = doc;
        return true;
    } catch (const exception &e) {
        owner->send((DLString("XML parse error: ") + e.what( ) + "\r\n").c_str( ));
    }
    return false;
}

void
OLCState::seditDone( )
{
    if(!owner) {
        LogStream::sendError() << "olc: seditDone: no owner" << endl;
        return;
    }
    
    Character *ch = owner->character;
    if(!ch) {
        LogStream::sendError() << "olc: seditDone: no character" << endl;
        return;
    }

    PCharacter *pch = ch->getPC( );
    
    CommandBase::Pointer cmd;
    
    cmd = findCommand(pch, lastCmd.getValue( ).c_str( ));

    if(!cmd) {
        LogStream::sendError() << "olc: seditDone: command not found to repeat" << endl;
        return;
    }
    
    cmd->entryPoint(pch, lastArgs.getValue( ).c_str( ));

    if(inSedit.getValue( )) {
        LogStream::sendError() << "olc: seditDone: still in sedit after command repeat" << endl;
        inSedit.setValue( false );
        return;
    }
    strEditor.clear( );
}

bool OLCState::enumerationArrayEdit(EnumerationArray &field)
{
    PCharacter *ch = owner->character->getPC();
    const char *cmd = lastCmd.c_str();
    DLString args = lastArgs;
    DLString valueName = args.getOneArgument();
    const FlagTable *table = field.getTable();
    int index = table->value(valueName);
    Integer value;

    
    if (index == NO_FLAG || !Integer::tryParse(value, args)) {
        ptc(ch, "Формат: %s <param name> <число>\r\n", cmd);
        ptc(ch, "        %s <param name> 0\r\n", cmd);
        return false;
    }

    field[index] = value;
    ptc(ch, "Поле %s установлено в %d.\r\n", table->fields[index].name, value);
    return true;
}

bool OLCState::flagBitsEdit(Flags &field)
{
    return flagBitsEdit(*field.getTable(), field);
}

bool OLCState::flagBitsEdit(const FlagTable &table, Flags &field)
{
    int value = field.getValue();
    bool rc = flagBitsEdit(table, value);
    if (rc)
        field.setValue(value);
    return rc;
}

bool OLCState::flagBitsEdit(const FlagTable &table, int &field)
{
    PCharacter *ch = owner->character->getPC();
    const char *cmd = lastCmd.c_str();
    DLString args = lastArgs;
    DLString tabname = FlagTableRegistry::getName(&table);

    if (args.empty()) {
        ptc(ch, "Использование:\r\n{y%s{x флаги - установить или снять указанные флаги\r\n{y{hc? %s{x - показать таблицу флагов\r\n",
            cmd, tabname.c_str());
        return false;
    }

    bitstring_t value = table.bitstring(args);
    if (value == NO_FLAG) {
        ptc(ch, "Не найдено ни одного флага по строке '%s'. Используй {y{hc? %s{x для таблицы всех флагов.\r\n",
             args.c_str(), tabname.c_str()); 
        return false;
    }

    field ^= value;
    ptc(ch, "Новое значение поля {g%s{x:\r\n%s\r\n", cmd, table.names(field).c_str());
    return true;
}

bool OLCState::flagValueEdit(Enumeration &field)
{
    return flagValueEdit(*field.getTable(), field);
}

bool OLCState::flagValueEdit(const FlagTable &table, Flags &field)
{
    int value = field.getValue();
    bool rc = flagValueEdit(table, value);
    if (rc)
        field.setValue(value);
    return rc;
}

bool OLCState::flagValueEdit(const FlagTable &table, int &field)
{
    PCharacter *ch = owner->character->getPC();
    const char *cmd = lastCmd.c_str();
    DLString args = lastArgs;
    DLString tabname = FlagTableRegistry::getName(&table);

    if (args.empty()) {
        ptc(ch, "Использование:\r\n{y%s{x значение - установить значение\r\n{y{hc? %s{x - показать таблицу возможных значений\r\n",
            cmd, tabname.c_str());
        return false;
    }

    int value = table.value(args);
    if (value == NO_FLAG) {
        ptc(ch, "Значение '%s' не найдено. Используй {y{hc? %s{x для таблицы возможных значений.\r\n",
           cmd, tabname.c_str());
        return false;
    }

    field = value;
    ptc(ch, "Новое значение поля {g%s{x: %s (%s)\r\n", cmd, table.name(field).c_str(), table.message(field).c_str());
    return true;
}

bool OLCState::genderEdit(XMLString &field)
{
    PCharacter *ch = owner->character->getPC();
    DLString args = lastArgs;

    if (args.empty()) {
        stc("Syntax:  gender m|f|n|p\n\r", ch);
        return false;
    }

    field = Grammar::MultiGender(args.getOneArgument().c_str()).toString();

    ptc(ch, "Grammatical gender set to '%s'.\n\r", field.c_str());
    return true;
}

bool OLCState::genderEdit(Grammar::MultiGender &field)
{
    PCharacter *ch = owner->character->getPC();
    DLString args = lastArgs;

    if (args.empty()) {
        stc("Syntax:  gender m|f|n|p\n\r", ch);
        return false;
    }

    field = Grammar::MultiGender(args.getOneArgument().c_str());

    ptc(ch, "Grammatical gender set to '%s'.\n\r", field.toString());
    return true;
}

bool OLCState::numberEdit(int minValue, int maxValue, int &field)
{
    PCharacter *ch = owner->character->getPC();
    const char *cmd = lastCmd.c_str();
    DLString args = lastArgs;

    if (args.empty()) {
        ptc(ch, "Использование:\r\n{y%s{x число - установить значение в диапазоне от %d до %d\r\n",
            cmd, minValue, maxValue);
        return false;
    }
    
    int value = atoi(args.getOneArgument().c_str());
    if (value < minValue || value > maxValue) {
        ptc(ch, "Значение должно лежать в диапазоне от %d до %d.\r\n", minValue, maxValue);
        return false;
    }

    field = value;
    ptc(ch, "Новое значение поля {g%s{x: %d\r\n", cmd, field);
    return true;
}

bool OLCState::numberEdit(long minValue, long maxValue, long &field)
{
    PCharacter *ch = owner->character->getPC();
    const char *cmd = lastCmd.c_str();
    DLString args = lastArgs;

    if (args.empty()) {
        ptc(ch, "Использование:\r\n{y%s{x число - установить значение в диапазоне от %d до %d\r\n",
            cmd, minValue, maxValue);
        return false;
    }
    
    long value = atol(args.getOneArgument().c_str());
    if (value < minValue || value > maxValue) {
        ptc(ch, "Значение должно лежать в диапазоне от %d до %d.\r\n", minValue, maxValue);
        return false;
    }

    field = value;
    ptc(ch, "Новое значение поля {g%s{x: %d\r\n", cmd, field);
    return true;
}

bool OLCState::rangeEdit(int minValue, int maxValue, int &field1, int &field2)
{
    PCharacter *ch = owner->character->getPC();
    const char *cmd = lastCmd.c_str();
    DLString args = lastArgs;
    DLString arg1 = args.getOneArgument();
    DLString arg2 = args.getOneArgument();
    Integer value1, value2;

    if (!Integer::tryParse(value1, arg1) || !Integer::tryParse(value2, arg2)) {
        ptc(ch, "Использование:\r\n{y%s{x число1 число2 - установить два значения. каждое в диапазоне от %d до %d\r\n",
             cmd, minValue, maxValue);        
        return false;
    }

    if (maxValue < value1 || maxValue < value2) {
        ptc(ch, "Значения должны быть не больше %d.\r\n", maxValue);
        return false;
    }

    if (minValue > value1 || minValue > value2) {
        ptc(ch, "Значения должны быть не меньше %d.\r\n", minValue);
        return false;
    }

    if (value1 > value2) {
        stc("Первое число должно быть меньше или равно второму.\r\n", ch);
        return false;
    }

    field1 = value1;
    field2 = value2;
    ptc(ch, "Новый диапазон %s: %d .. %d\r\n", cmd, field1, field2);
    return true;
}

bool OLCState::boolEdit(bool &field)
{
    PCharacter *ch = owner->character->getPC();
    const char *cmd = lastCmd.c_str();
    DLString args = lastArgs;
    DLString arg = args.getOneArgument();

    if (arg_is_yes(arg))
        field = true;
    else if (arg_is_no(arg))
        field = false;
    else {
        ptc(ch, "Использование:\r\n{y{hc%s y{x и {y{hc%s n{x - установить значение переключателя\r\n", cmd, cmd);
        return false;
    }

    ptc(ch, "Новое значение поля {g%s{x: %s\r\n", cmd, field ? "yes" : "no");
    return true;
}

bool OLCState::diceEdit(int *field)
{
    static char syntax[] = "Использование:\r\n{y%s{w число_бросков {Wd{w число_граней {W+{w бонус\r\n";
    char buf[MAX_STRING_LENGTH], *num, *type, *bonus, *cp;
    
    PCharacter *ch = owner->character->getPC();
    const char *cmd = lastCmd.c_str();
    DLString args = lastArgs;

    if (args.empty()) {
        ptc(ch, syntax, cmd);
        return false;
    }

    strcpy(buf, args.c_str());
    num = cp = buf;

    while (isdigit(*cp))
        ++cp;
    while (*cp != '\0' && !isdigit(*cp))
        *(cp++) = '\0';

    type = cp;

    while (isdigit(*cp))
        ++cp;
    while (*cp != '\0' && !isdigit(*cp))
        *(cp++) = '\0';

    bonus = cp;

    while (isdigit(*cp))
        ++cp;
    if (*cp != '\0')
        *cp = '\0';

    if ((!is_number(num) || atoi(num) < 1)
        || (!is_number(type) || atoi(type) < 1)
        || (!is_number(bonus) || atoi(bonus) < 0)) {
        ptc(ch, syntax, cmd);
        return false;
    }

    field[DICE_NUMBER] = atoi(num);
    field[DICE_TYPE] = atoi(type);
    field[DICE_BONUS] = atoi(bonus);
    int ave = field[DICE_BONUS] + (field[DICE_TYPE]+1)*field[DICE_NUMBER]/2;

    ptc(ch, "Полю {g%{x установлено значение {W%dd%d+%d{x, среднее {W%d{x.\r\n", 
        cmd, field[DICE_NUMBER], field[DICE_TYPE], field[DICE_BONUS], ave);
    return true;
}

bool OLCState::enumerationArrayWebEdit(EnumerationArray &values)
{
    PCharacter *ch = owner->character->getPC();
    const char *cmd = lastCmd.c_str();
    DLString args = lastArgs;
    DLString arg = args.getOneArgument();
    const FlagTable *table = values.getTable();

    if (arg.empty()) {
        // Launch web editor.
        editorWeb(show_enum_array_web(values), lastCmd +" paste");
        return false;
    }

    if (arg_is_help(arg)) {
        // Show usage.
        stc("Использование:\r\n", ch);
        ptc(ch, "    %s - запустить веб-редактор массива значений\r\n", cmd);
        ptc(ch, "    %s paste - установить значения из буфера веб-редактора\r\n", cmd);
        ptc(ch, "    %s <string> - установить значения из строки\r\n", cmd);
        return false;
    }

    DLString newValue;
    if (arg_is_paste(arg)) {
        // Grab value from the editor buffer.
        editorPaste(newValue, ED_NO_NEWLINE);
    } else {
        // Grab value from command argument.
        newValue = lastArgs;
    }

    // Split values string by comma, receiving name+value pairs
    auto pairs = newValue.split(",");
    for (auto &pair: pairs) {
        DLString name = pair.getOneArgument();
        DLString value = pair.getOneArgument();        

        // Do a strict search inside a flag table for provided flag name.
        int index = table->index(name, true);
        if (index == NO_FLAG) {
            ptc(ch, "Вхождение %s не найдено в таблице %s.\r\n", 
                name.c_str(), values.getTableName().c_str());
            return false;
        }

        // Convert provided flag value to an integer.
        Integer v;
        if (!Integer::tryParse(v, value)) {
            ptc(ch, "Неверное числовое значение %s для %s.\r\n",
                  value.c_str(), name.c_str());
            return false;
        }

        values[index] = v;
    }

    return true;
}

bool OLCState::stringListEdit(XMLStringList &values)
{
    PCharacter *ch = owner->character->getPC();
    const char *cmd = lastCmd.c_str();
    DLString args = lastArgs;
    DLString arg = args.getOneArgument();

    if (arg.empty()) {
        // Launch web editor.
        editorWeb(values.toList().toString(), lastCmd +" paste");
        return false;
    }

    if (arg_is_help(arg)) {
        // Show usage.
        stc("Использование:\r\n", ch);
        ptc(ch, "    %s - запустить веб-редактор синонимов\r\n", cmd);
        ptc(ch, "    %s paste - установить синонимы из буфера веб-редактора\r\n", cmd);
        ptc(ch, "    %s <string> - установить синонимы из строки\r\n", cmd);
        return false;
    }

    DLString newValue;
    if (arg_is_paste(arg)) {
        // Grab value from the editor buffer.
        editorPaste(newValue, ED_NO_NEWLINE);
    } else {
        // Grab value from command argument.
        newValue = lastArgs;
    }

    // Try to assign new aliases from a space-separated string.
    StringList newAliases(newValue);
    if (newAliases.empty()) {
        values.clear();
        stc("Все синонимы очищены.\r\n", ch);
    } else {
        values.clear();
        for (auto &a: newAliases)
            values.push_back(a);
        ptc(ch, "Установлены новые синонимы: %s\r\n", values.toList().toString().c_str());
    }

    return true;

}

bool OLCState::editorCopy(const char *field)
{
    DLString source = field ? field : DLString::emptyString;
    PCharacter *ch = owner->character->getPC();
    ch->getAttributes().getAttr<XMLAttributeEditorState>("edstate")->regs[0].split(source);
    ptc(ch, "Описание скопировано в буфер.\r\n");
    return false;
}

bool OLCState::editorCopy(const DLString &original)
{
    return editorCopy(original.c_str());
}

static void apply_editor_flags(DLString &original, editor_flags flags)
{
    if (IS_SET(flags, ED_UPPER_FIRST_CHAR)) {
        original.upperFirstCharacter();
    }

    if (IS_SET(flags, ED_UPPERCASE))
        original.toUpper();

    if (IS_SET(flags, ED_NO_NEWLINE)) {
        original.erase( 
            original.find_last_not_of('\r') + 1);
        original.erase( 
            original.find_last_not_of('\n') + 1);
    }

    if (IS_SET(flags, ED_ADD_NEWLINE)) {
        if (original.empty() || original.at(original.size() - 1) != '\n')
            original << "\n";
    }
}

bool OLCState::editorPaste(DLString &original, editor_flags flags)
{
    PCharacter *ch = owner->character->getPC();
    original = ch->getAttributes().getAttr<XMLAttributeEditorState>("edstate")->regs[0].dump( );
    apply_editor_flags(original, flags);
    ptc(ch, "Описание вставлено из буфера.\r\n");
    return true;
}

bool OLCState::editor(const char *argument, InflectedString &russian, editor_flags flags)
{
    DLString original = russian.getFullForm();
    
    if (!editor(argument, original, flags))
        return false;
    
    russian.setFullForm(original.c_str());
    return true;
}

bool OLCState::editor(const char *argument, XMLStringList &values, editor_flags flags)
{
    DLString original = values.toList().join("\n");

    if (!editor(argument, original, flags))
        return false;

    auto newLines = original.split("\n");
    values.clear();
    for (auto &line: newLines)
        values.push_back(line);

    return true;
}

bool OLCState::editor(const char *argument, XMLJsonValue &value, editor_flags flags)
{
    DLString text = JsonUtils::toString(value);
    PCharacter *ch = owner->character->getPC();

    if (!editor(argument, text, flags))
        return false;

    ostringstream errbuf;

    if (!JsonUtils::validate(text, errbuf)) {
        ch->pecho("Ошибка парсинга JSON:");
        ch->pecho(errbuf.str());
        ch->pecho("Отредактируйте текст еще раз ({y{hc%s web{x).", lastCmd.c_str());
        return false;
    }

    JsonUtils::fromString(text, value);

    return true;
}

/**
 * Runs 'webedit' for the provided string, remembering invoked command ('desc', 'short' etc)
 * inside an attribute. '<desc> paste' will be done from the attribute's event handler once 
 * webedit has finished.
 */
bool OLCState::editorWeb(const DLString &original, const DLString &saveCommand, editor_flags flags)
{
    PCharacter *ch = owner->character->getPC();

    editorCopy(original);

    XMLAttributeOLC::Pointer attr = ch->getAttributes().getAttr<XMLAttributeOLC>("olc");
    attr->saveCommand.setValue(saveCommand);

    if (IS_SET(flags, ED_HELP_HINTS))
        interpret_raw(ch, "webedit", "help");
    else if (IS_SET(flags, ED_JSON))
        interpret_raw(ch, "webedit", "json");
    else
        interpret_raw(ch, "webedit");
        
    return false;
}

bool OLCState::editor(const char *argument, DLString &original, editor_flags flags)
{
    PCharacter *ch = owner->character->getPC();
    DLString args = argument;
    DLString command = args.getOneArgument();
    const char *cmd = lastCmd.c_str();

    if (command.empty()) {
        if (!sedit(original)) 
            return false;
        
        apply_editor_flags(original, flags);
        stc("Описание установлено.\n\r", ch);
        return true;
    }

    if (arg_is_copy(command)) 
        return editorCopy(original);

    if (arg_is_strict(command, "pastedone")) {
        bool rc = editorPaste(original, flags);
        if (rc)
            handle(ch->desc, "done");
        return rc;
    }

    if (arg_is_paste(command))
        return editorPaste(original, flags);

    if (arg_is_web(command)) {
        DLString pasteCmd = IS_SET(flags, ED_CALL_DONE) ? "pastedone" : "paste";
        return editorWeb(original, lastCmd + " " + pasteCmd, flags);
    }

    if (arg_is_help(command)) {
        stc("Команды редактора:\n\r", ch);
        ptc(ch, "%s        : войти во встроенный редактор описаний\n\r", cmd);
        ptc(ch, "%s web    : отредактировать описание в вебредакторе\n\r", cmd);
        ptc(ch, "%s copy   : скопировать описание в буфер\n\r", cmd);
        ptc(ch, "%s paste  : заменить описание на то, что в буфере\n\r", cmd);
        ptc(ch, "%s строка : заменить описание на строку\r\n", cmd);
        ptc(ch, "%s ?      : вывести эту подсказку\r\n", cmd);
        return false;
    }

    original = argument;
    apply_editor_flags(original, flags);
    ptc(ch, "Описание установлено в строку %s\r\n", original.c_str());
    return true;
}

static ExtraDescription * safe_extra_descr(PCharacter *ch, const char *keyword, ExtraDescrList &list)
{
    ExtraDescription *ed = list.findUnstrict(keyword);

    if (!ed) {
        ed = new ExtraDescription();
        ed->keyword = keyword;
        list.push_back(ed);
        ptc(ch, "Создано новое экстра-описание [%s].\r\n", keyword);
    }

    return ed;
}

bool OLCState::extraDescrEdit(ExtraDescrList &list)
{
    char buf[MAX_STRING_LENGTH];
    PCharacter *ch = owner->character->getPC();
    const char *cmd = lastCmd.c_str();
    char command[MAX_INPUT_LENGTH];
    char *keyword;
    lang_t lang = DLString("ua").strPrefix(lastCmd) ? UA : (DLString("ru").strPrefix(lastCmd) ? RU : EN);

    strcpy(buf, lastArgs.c_str());
    keyword = one_argument(buf, command);

    if (!*command || !*keyword) {
        ptc(ch, "Синтаксис:\r\n%s set [keyword]    - войти во встроенный редактор экстра-описания\n\r", cmd);
        ptc(ch, "%s web [keyword]    - отредактировать экстра-описание в вебредакторе\n\r", cmd);        
        ptc(ch, "%s copy [keyword]   - скопировать экстра-описание в буфер\n\r", cmd);
        ptc(ch, "%s paste [keyword]  - установить экстра-описание из буфера\n\r", cmd);
        ptc(ch, "%s delete [keyword] - удалить экстра-описание\n\r", cmd);
        return false;
    }

    if (arg_is_copy(command)) {
        return editorCopy(
                    safe_extra_descr(ch, keyword, list)->description[lang]);
    }

    if (arg_is_paste(command)) {
        return editorPaste(
                    safe_extra_descr(ch, keyword, list)->description[lang]);
    }

    if (arg_is_web(command)) {
        return editorWeb(
                    safe_extra_descr(ch, keyword, list)->description[lang],
                    lastCmd + " paste " + keyword);
    }

    if (arg_is(command, "set")) {
        return sedit(
                    safe_extra_descr(ch, keyword, list)->description[lang]);
    }

    if (arg_is(command, "delete")) {
        bool found = list.findAndDestroy(keyword);
        if (!found) {
            stc("Экстра-описание с таким ключом не найдено.\n\r", ch);
            return false;
        }

        stc("Экстра-описание удалено.\n\r", ch);
        return true;
    }

    findCommand(ch, cmd)->entryPoint(ch, "");
    return false;
}

bool OLCState::editBehaviors(GlobalBitvector &behaviors, Json::Value &props)
{
    // Remember old behavior.
    std::set<int> oldBehaviors = behaviors.toSet();
    
    bool rc = globalBitvectorEdit<Behavior>(behaviors);

    if (!rc)
        return false;

    // For all entries that used to be available but no longer there,
    // clean the entry in the props map.
    for (auto b: oldBehaviors) {
        if (!behaviors.isSet(b)) {
            Behavior *bhv = behaviorManager->find(b);
            props.removeMember(bhv->getName().c_str());
        }
    }

    // For all entries that are new, create a value in the props map
    // and copy the defaults.
    std::set<int> newBehaviors = behaviors.toSet();
    for (auto b: newBehaviors) {
        if (oldBehaviors.count(b) == 0) {
            Behavior *bhv = behaviorManager->find(b);
            props[bhv->getName()] = bhv->props;
        }
    }

    return true;
}

bool OLCState::editProps(GlobalBitvector &behaviors, Json::Value &props, const DLString &arguments, bool quiet)
{
    DLString args = arguments;
    DLString bhvNameWithUnderscore = args.getOneArgument();
    DLString propName = args.getOneArgument();
    DLString propValue = args;
    Character *ch = owner->character;

    if (bhvNameWithUnderscore.empty() || propName.empty() || propValue.empty()) {
        ptc(ch, "Использование: prop <имя поведения> <свойство> <значение>|web|delete\r\n");
        return false;
    }

    // Replace _ back with spaces.
    DLString bhvName = bhvNameWithUnderscore.substitute('_', " ");
    Behavior *bhv = behaviorManager->findExisting(bhvName);
    if (!bhv) {
        // Random property on obj index data
        if (!quiet)
            ptc(ch, "{RВнимание: поведение '%s' не существует, устанавливаю props с произвольным именем.{x\r\n", bhvName.c_str());

    }
    else {
        // Configure existing behavior
        if (!behaviors.isSet(bhv->getIndex())) {
            ptc(ch, "Поведение '%s' не установлено на этом предмете.\r\n", bhvName.c_str());
            return false;
        }

        // Guard props[bhvName] behind props.isMember: a bare props[bhvName] here is
        // non-const operator[] and INSERTS a null props[bhvName] even when we are
        // about to REJECT a typo'd prop name, polluting the prototype's props.
        if (!(props.isMember(bhvName) && props[bhvName].isMember(propName)) && !bhv->props.isMember(propName)) {
            ptc(ch, "У поведения '%s' нету свойства под названием '%s'.\r\n", bhvName.c_str(), propName.c_str());
            return false;
        }

        // Set the default for props that were added to behavior after this behavior got assigned here.
        if (!props[bhvName].isMember(propName))
            JsonUtils::copy(props[bhvName][propName], bhv->props[propName]);
    }

    Json::Value &target = props[bhvName][propName];

    if (arg_is_web(propValue)) {
        return editorWeb(JsonUtils::asString(target), lastCmd + " " + bhvNameWithUnderscore + " " + propName + " paste", ED_NO_NEWLINE);
    }

    if (arg_is(propValue, "del")) {
        props[bhvName].removeMember(propName);
        ptc(ch, "Свойство %s поведения %s удалено.\r\n", propName.c_str(), bhvName.c_str());
        return true;
    }

    DLString newValue;

    if (arg_is_paste(propValue)) {
        // Grab value from the editor buffer.
        editorPaste(newValue, ED_NO_NEWLINE);
    } else {
        // Grab value from command argument.
        newValue = propValue;
    }

    if (target.isNull()) {
        target = newValue;

    } else if (target.isNumeric() || target.isBool()) {
        if (!newValue.isNumber()) {
            ptc(ch, "Свойство '%s' должно быть числом, а не строкой.\r\n", propName.c_str());
            return false;
        }

        target = newValue.toInt();

    } else {
        target = newValue;
    }

    ptc(ch, "Свойству %s.%s установлено значение %s\r\n", bhvName.c_str(), propName.c_str(), newValue.c_str());
    return true;
}

// The yellow brackets every clickable OLC thing wears on the web.
static DLString olc_web_frame(const DLString &inner)
{
    return "{y[{W" + inner + "{y]{x";
}

DLString olc_link(Character *ch, const DLString &link, const OLCMenuFrame &frame)
{
    if (!is_websock(ch))
        return DLString(frame.open) + link + frame.close;
    return olc_web_frame(link);
}

DLString olc_cmd(Character *ch, const DLString &cmd, const DLString &seeFmt, const OLCMenuFrame &frame)
{
    return olc_link(ch, web_cmd(ch, cmd, seeFmt), frame);
}

DLString olc_head_pad(Character *ch)
{
    return is_websock(ch) ? "  " : "";
}

DLString olc_edit_button(Character *ch, const DLString &editor, const DLString &args)
{
    DLString button = web_edit_button(ch, editor, args);
    if (button.empty())
        return button;
    return olc_link(ch, button, OLC_FRAME_NONE);
}

DLString olc_edit_button(bool showWeb, Character *ch, const DLString &editor, const DLString &args)
{
    if (showWeb)
        return olc_edit_button(ch, editor, args);
    else
        return DLString::emptyString;
}

DLString flag_table_all_names(const FlagTable &table)
{
    StringList names;
    for (int i = 0; i < table.size; i++)
        names.push_back(table.fields[i].name);
    return names.join(" ");
}

// A value can't break out of the menu tag: the client splits entries on commas
// and the tag quotes its attributes with apostrophes.
static bool web_menu_value_ok(const DLString &value)
{
    return !value.empty() && value.find_first_of(",'") == DLString::npos;
}

const OLCMenuFrame OLC_FRAME_BRACKETS = { "[{W", "{x]" };
const OLCMenuFrame OLC_FRAME_NONE = { "", "" };
const OLCMenuFrame OLC_FRAME_PLAIN = { "[", "]" };

DLString olc_menu_widget(bool web, const StringList &commands, const DLString &id, const DLString &label,
                         const OLCMenuFrame &frame)
{
    // An empty label would leave nothing to click on.
    if (!web)
        return DLString(frame.open) + web_menu(commands, id, label.empty() ? DLString("{Iwnone{Ix") : label) + frame.close;

    // The triangle is an HTML entity (KOI8 has no such glyph) and sits inside
    // the toggle, so it opens the menu too. The whole string reaches only a web
    // client: no {Iw needed, which would also drop the triangle's colour. {IS
    // keeps it from screen readers, where it would be read on every field.
    DLString toggle = "{W" + (label.empty() ? DLString("none") : label) + "{IS {Y&#9660;{Ix";
    return olc_web_frame(web_menu(commands, id, toggle));
}

DLString web_list_menu(bool showWeb, const StringList &values, const DLString &cmd, const DLString &label,
                       const OLCMenuFrame &frame)
{
    if (!showWeb)
        return DLString(frame.open) + label + frame.close;

    StringList commands;
    for (auto &v: values)
        if (web_menu_value_ok(v))
            commands.push_back("$ " + v);

    return olc_menu_widget(OLCState::currentWeb, commands, olc_menu_id(cmd), label, frame);
}

DLString web_flag_menu(bool showWeb, const FlagTable &table, const DLString &cmd, const DLString &label,
                       const OLCMenuFrame &frame)
{
    StringList names;
    for (int i = 0; i < table.size; i++)
        names.push_back(table.fields[i].name);

    return web_list_menu(showWeb, names, cmd, label, frame);
}

DLString web_flag_bits_menu(bool showWeb, const FlagTable &table, const DLString &cmd, const DLString &label,
                            const OLCMenuFrame &frame)
{
    StringList names;
    for (int i = 0; i < table.size; i++)
        if (!table.enumerated || table.fields[i].value != 0)
            names.push_back(table.fields[i].name);

    return web_list_menu(showWeb, names, cmd, label, frame);
}

DLString web_registry_menu(bool showWeb, GlobalRegistryBase *registry, const DLString &cmd, const DLString &label,
                           const DLString &clearWord, const OLCMenuFrame &frame)
{
    StringList names;
    for (int i = 0; i < registry->size(); i++) {
        GlobalRegistryElement *elem = registry->find(i);
        if (elem->isValid())
            names.push_back(elem->getName());
    }
    if (!clearWord.empty())
        names.push_back(clearWord);

    return web_list_menu(showWeb, names, cmd, label, frame);
}

DLString web_bitvector_menu(bool showWeb, const GlobalBitvector &field, const DLString &cmd, const DLString &label,
                            const OLCMenuFrame &frame)
{
    GlobalRegistryBase *registry = field.getRegistry();
    StringList values;
    for (int i = 0; i < registry->size(); i++) {
        GlobalRegistryElement *elem = registry->find(i);
        if (elem->isValid())
            values.push_back(DLString(field.isSet(i) ? "-" : "+") + elem->getName());
    }

    return web_list_menu(showWeb, values, cmd, label, frame);
}

StringList spec_function_names(const DLString &clearWord)
{
    StringList names;
    for (int i = 0; spec_table[i].name != 0; i++)
        names.push_back(spec_table[i].name);
    if (!clearWord.empty())
        names.push_back(clearWord);
    return names;
}

DLString web_material_menu(bool showWeb, const DLString &cmd, const DLString &label, const DLString &clearWord,
                           const OLCMenuFrame &frame)
{
    StringList names;
    for (auto &m: material_table)
        names.push_back(m.name);
    if (!clearWord.empty())
        names.push_back(clearWord);

    return web_list_menu(showWeb, names, cmd, label, frame);
}

DLString web_gender_menu(bool showWeb, const DLString &cmd, const DLString &label, const OLCMenuFrame &frame)
{
    StringList values;
    values.push_back("m");
    values.push_back("f");
    values.push_back("n");
    values.push_back("p");
    return web_list_menu(showWeb, values, cmd, label, frame);
}

DLString web_bool_menu(bool showWeb, const DLString &cmd, const DLString &label, const OLCMenuFrame &frame)
{
    StringList values;
    values.push_back("y");
    values.push_back("n");
    return web_list_menu(showWeb, values, cmd, label, frame);
}
