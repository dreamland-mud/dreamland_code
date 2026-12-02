/* $Id: notecommand.cpp,v 1.1.2.17.6.14 2009/08/16 02:50:31 rufina Exp $
 *
 * ruffina, 2004
 */

#include "locale.h"
#include "logstream.h"
#include "notemanager.h"
#include "notethread.h"
#include "note.h"
#include "noteattrs.h"
#include "listfilter_val.h"    
#include "notehooks.h"
#include "noteflags.h"

#include "class.h"

#include "pcharacter.h"
#include "pcharactermanager.h"
#include "xmlpcstringeditor.h"
#include "commandmanager.h"

#include "dreamland.h"
#include "merc.h"

#include "arg_utils.h"
#include "comm.h"
#include "ban.h"
#include "descriptor.h"
#include "act.h"
#include "mudtags.h"
#include "def.h"
#include "l10n.h"
#include "websocketrpc.h"

void NoteCommand::setThread(NoteThread::Pointer thread)
{
    this->thread = thread;

    commandManager->registrate( Pointer( this ) );
}

NoteThread::Pointer NoteCommand::getThread() const
{
    return thread;
}

void NoteCommand::unsetThread()
{
    commandManager->unregistrate( Pointer( this ) );
    
    thread.clear();
}

bool NoteCommand::saveCommand() const
{
    if (thread)
        return NoteManager::getThis()->saveXML(*thread, thread->getName());

    return false;
}


void NoteCommand::run( Character* cch, const DLString& constArguments ) 
{
    XMLAttributeNoteData::Pointer attr;
    PCharacter *ch;
    DLString arguments = constArguments;
    DLString cmd = arguments.getOneArgument( );
    
    if (!thread)
        throw Exception("Note command not connected to a thread");

    if (cch->is_npc( ))
        return;

    ch = cch->getPC( );

    if (cmd.empty( )) {
        if (thread->canRead( ch ))
            cmd = "read";
        else {
            ch->pecho( _("Ты не можешь читать {W%N4{x."), thread->getMltNameFor( viewerLang( ch ) ).c_str( ) );
            return;
        }
    }
    
    if (arg_is(cmd, "dump") && ch->isCoder( )) {
        thread->dump( );
        ch->pecho( "Ok." );
        return;
    }

    if (arg_is_strict(cmd, "flag") && ch->isCoder()) {
        doFlag(ch, arguments);
        return;
    }

    if (arg_is_strict(cmd, "save") && ch->isCoder()) {
        thread->saveAllBuckets();
        ch->pecho("Ok.");
        return;
    }

    if (thread->canRead( ch )) {
        if (arg_is(cmd, "read")) {
            doRead( ch, arguments );
            return;
        }
        else if (arg_is(cmd, "copy") && !arg_is_strict( cmd, "note.to" )) {
            doCopy( ch, arguments );
            return;
        }
        else if (arg_is_list( cmd )) {
            doList( ch, arguments );
            return;
        }
        else if (arg_is(cmd, "catchup")) {
            doCatchup( ch );
            return;
        }
        else if (arg_is(cmd, "uncatchup")) {
            doUncatchup( ch, arguments );
            return;
        }
    }

    if (!thread->canWrite( ch )) {
        ch->pecho( _("У тебя недостаточно привилегий для написания {W%N2{x."), thread->getMltNameFor( viewerLang( ch ) ).c_str( ) );
        return;
    }

    if (!IS_SET(ch->act, PLR_CONFIRMED) && ch->getRemorts( ).size( ) == 0) {
        ch->pecho(_("Ты не можешь ничего написать, пока тебя не подтвердили Боги.") );
        return;
    }

    if (thread->canRead( ch )) {
        if (arg_is(cmd, "del")) {
            doRemove( ch, arguments );
            return;
        }
    }

    static const DLString nopost( "nopost" );
    if (ch->getAttributes( ).isAvailable( nopost ) || banManager->check( ch->desc, BAN_COMMUNICATE )) {
        ch->pecho( _("Боги лишили тебя возможности писать сообщения.") );
        return;
    }

    attr = ch->getAttributes( ).getAttr<XMLAttributeNoteData>( "notedata" );
    
    if (thread->canRead( ch ) && arg_is(cmd, "forward")) {
        doForward( ch, attr, arguments );
        return;
    }
    else if (cmd == "+") {
        doLinePlus( ch, attr, arguments );
        return;
    }
    else if (arg_is_paste(cmd)) {
        doPaste( ch, attr );
        return;
    }
    else if (cmd == "-") {
        doLineMinus( ch, attr );
        return;
    }
    else if (arg_is(cmd, "subj")) {
        doSubject( ch, attr, arguments );
        return;
    }
    else if (arg_is_strict( cmd, "note.to" )) {
        doTo( ch, attr, arguments );
        return;
    }
    else if (arg_is_strict( cmd, "note.from" )) {
        if (doFrom( ch, attr, arguments ))
            return;
    }
    else if (arg_is_clear(cmd)) {
        if (doClear( ch, attr ))
            return;
    }
    else if (arg_is_show(cmd)) {
        if (doShow( ch, attr ))
            return;
    }
    else if (arg_is(cmd, "post")) {
        if (doPost( ch, attr ))
            return;
    }
    else {
        ch->pecho(_("Неверная команда, смотри {W? письмо синтаксис{x."));
        return;
    }
    
    echo( ch, thread->msgNoCurrent, "Ты не пишешь никакого письма." );
}

/**
 * A note argument is either the reader's own list number ('158') or the
 * note's stable id ('#1731000000'), which is the same for every reader
 * and so can be quoted to others.
 */
bool NoteCommand::isNoteArg( const DLString &arg )
{
    if (!arg.empty( ) && arg.at( 0 ) == '#')
        return DLString( arg.substr( 1 ) ).isNumber( );

    return arg.isNumber( );
}

/** Throws ExceptionBadType on a number that doesn't fit. */
const Note * NoteCommand::findNoteArg( PCharacter *ch, const DLString &arg ) const
{
    if (arg.at( 0 ) == '#')
        return thread->getNoteById( ch, DLString( arg.substr( 1 ) ).toLong( ) );

    return thread->getNoteAtPosition( ch, arg.toInt( ) );
}

/** The same answer for a missing id and for a note this reader can't see. */
void NoteCommand::echoNoteNotFound( PCharacter *ch, const DLString &arg ) const
{
    if (arg.at( 0 ) == '#')
        ch->pecho( _("Не найдено %N2 с таким номером."), thread->getMltNameFor( viewerLang( ch ) ).c_str( ) );
    else
        ch->pecho( _("Так много %N2 еще не написали."), thread->getMltNameFor( viewerLang( ch ) ).c_str( ) );
}

/**
 * Coder command:
 * '<note> flag <id> <flags>' - sets specified flag on a note with given number.
 * Note bucket is not saved, run '<note> save' to do so.
 */
void NoteCommand::doFlag(PCharacter *ch, DLString &arguments )
{
    DLString arg = arguments.getOneArgument( );
    const Note *cnote;
    
    if (!isNoteArg(arg)) {
        if (arg.empty())
            ch->pecho(_("Укажите номер письма."));
        else
            ch->pecho(_("Неправильный номер письма."));
        ch->pecho( _("Использование: %s flag <number> <flags to set|none>"), thread->getName( ).c_str( ) );
        return;
    }

    try {
        cnote = findNoteArg( ch, arg );
    } catch (const ExceptionBadType& e) {
        ch->pecho( _("Неправильный номер письма.") );
        ch->pecho( _("Использование: %s flag <number> <flags to set|none>"), thread->getName( ).c_str( ) );
        return;
    }

    if (!cnote) {
        echoNoteNotFound( ch, arg );
        return;
    }
        
    Note *note = thread->findNote(cnote->getID());
    if (!note) {
        ch->pecho(_("Что-то пошло не так, письмо не найдено."));
        return;
    }

    bitstring_t flags = (arguments == "none") ? 0 : note_flags.bitstring(arguments, false); 
    if (flags == NO_FLAG) {
        ch->pecho(_("Флаг не найден."));
        return;
    }

    note->setFlags(flags);
    ch->pecho(_("%^N3 номер %d установлены флаги %s."), 
            thread->getThreadNameFor( viewerLang( ch ) ).c_str(), thread->getNoteNumber( ch, note ), note->getFlags().names().c_str());
    ch->pecho(_("Используйте команду '%s save' для сохранения изменений на диск."), getName().c_str());
}

bool NoteCommand::doShow( PCharacter *ch, XMLAttributeNoteData::Pointer attr ) const
{
    XMLNoteData *note;

    if (( note = attr->findNote( *thread ) )) {
        ostringstream buf;
        note->toStream( buf );
        page_to_char( buf.str( ).c_str( ), ch );
        return true;
    }

    return false;
}

bool NoteCommand::doClear( PCharacter *ch, XMLAttributeNoteData::Pointer attr ) const
{
    XMLNoteData *note;

    if (( note = attr->findNote( *thread ) )) {
        attr->clearNote( *thread );
        ch->pecho( "Ok." );
        return true;
    }

    return false;
}

void NoteCommand::doSubject( PCharacter *ch, XMLAttributeNoteData::Pointer attr, const DLString &arguments ) const
{
    XMLNoteData *note = attr->makeNote( ch, *thread );
    note->setSubject( arguments );
    ch->pecho( "Ok." );
}

void NoteCommand::doTo( PCharacter *ch, XMLAttributeNoteData::Pointer attr, const DLString &arguments ) const
{
    ostringstream buf;

    XMLNoteData *note = attr->makeNote( ch, *thread );
    note->setRecipient( arguments );
    
    if (!Note::parseRecipient( ch, arguments, buf ))
        echo( ch, thread->msgToError, "{RТвое сообщение никто не получит!{x" );
    else
        echo( ch, thread->msgToOk, "Твое сообщение получат:\r\n", buf.str( ) );
}

void NoteCommand::doLinePlus( PCharacter *ch, XMLAttributeNoteData::Pointer attr, const DLString &arguments ) const
{
    XMLNoteData *note = attr->makeNote( ch, *thread );

    if (!ch->isCoder( ) && note->getBodySize( ) > 4096) 
        echo( ch, thread->msgTooLong, "Слишком длинное сообщение." );
    else {
        note->addLine( arguments );
        ch->pecho( "Ok." );
    }
}

void NoteCommand::doLineMinus( PCharacter *ch, XMLAttributeNoteData::Pointer attr ) const
{
    XMLNoteData *note = attr->makeNote( ch, *thread );

    if (note->isBodyEmpty( )) 
        ch->pecho( _("Больше нечего удалять.") );
    else {
        note->delLine( );
        ch->pecho( "Ok." );
    }
}

void NoteCommand::doPaste( PCharacter *ch, XMLAttributeNoteData::Pointer attr ) const
{
    XMLNoteData *note = attr->makeNote( ch, *thread );

    const Editor::reg_t &reg = ch->getAttributes()
        .getAttr<XMLAttributeEditorState>("edstate")->regs[0];

    note->clearBody( );
    
    for(Editor::reg_t::const_iterator i = reg.begin(); i != reg.end(); i++)
        note->addLine( *i );

    ch->pecho( "Ok." );
}

void NoteCommand::doCatchup( PCharacter *ch ) const
{
    ch->getAttributes( ).getAttr<XMLAttributeLastRead>( "lastread" )->updateStamp( *thread );
    ch->pecho( "Ok." );
}

void NoteCommand::doCopy( PCharacter *ch, DLString &arguments ) const
{
    const Note *note;
    DLString arg = arguments.getOneArgument( );
   
    if (arg.empty( )) {
        XMLAttributeNoteData::Pointer attr = ch->getAttributes( ).getAttr<XMLAttributeNoteData>( "notedata" );
        XMLNoteData *note = attr->findNote( *thread );
            if (!note) {
                ch->pecho(_("Ты не редактируешь сообщение, копировать нечего."));
                return;
        }

        ostringstream buf;
        note->linesToStream( buf );
        ch->getAttributes().getAttr<XMLAttributeEditorState>("edstate")
            ->regs[0].split(buf.str( ));
        ch->pecho( _("Текущее сообщение скопировано в буфер.") );
        return;
    }
 
    if (isNoteArg( arg )) {
        try {
            note = findNoteArg( ch, arg );

            if (note) {
                ostringstream ostr;
                note->toStream(thread->getNoteNumber( ch, note ), ostr, thread->getNoteFrom( note, ch ), thread->getNoteText( note, ch ));
                ch->getAttributes().getAttr<XMLAttributeEditorState>("edstate")
                    ->regs[0].split(ostr.str( ));
                ch->pecho( "Ok." );
            } else
                echoNoteNotFound( ch, arg );
                
        } catch (const ExceptionBadType& e) {
            ch->pecho( _("Неправильный номер письма.") );
        }
    }
    else {
        ch->pecho( _("Скопировать какой номер?") );
    }
}

void NoteCommand::doRead( PCharacter *ch, DLString &arguments ) const
{
    const Note *note;
    DLString arg = arguments.getOneArgument( );
    
    if (arg.empty( ) || arg_is(arg, "next")) {
        note = thread->getNextUnreadNote( ch );
        
        if (note) 
            thread->showNoteToChar( ch, note );
        else
            ch->pecho( _("У тебя нет непрочитанных %N2."), thread->getMltNameFor( viewerLang( ch ) ).c_str( ) );
    }
    else if (isNoteArg( arg )) {
        try {
            note = findNoteArg( ch, arg );

            if (note)
                thread->showNoteToChar( ch, note );
            else
                echoNoteNotFound( ch, arg );
                
        } catch (const ExceptionBadType& e) {
            ch->pecho( _("Неправильный номер письма.") );
        }
    }
    else {
        ch->pecho( _("Прочесть какой номер?") );
    }
}

/** The web client refuses a link label with brackets or over 120 characters
 *  once HTML-escaped, and a refused link can break the next one: print those plain. */
static bool web_label_ok( const DLString &label )
{
    DLString plain = label.colourStrip( );
    size_t len = 0;

    for (char c: plain)
        switch (c) {
        case '[': case ']': case '<': case '>':
            return false;
        case '&': case '\'':
            len += 5;
            break;
        case '"':
            len += 6;
            break;
        default:
            len++;
        }

    return len > 0 && len <= 120;
}

void NoteCommand::doList( PCharacter *ch, DLString &argument ) const
{
    ostringstream buf;
    NoteThread::NoteList mynotes;
    NoteThread::NoteList::const_iterator i;
    time_t stamp = thread->getStamp( ch );
    WebList web( ch, "notes" );
    
    for (i = thread->xnotes.begin( ); i != thread->xnotes.end( ); i++)
        if ((*i)->isNoteTo( ch ) || (*i)->isNoteFrom( ch ))
            mynotes.push_back( *i );

    try {
        int cnt, last = mynotes.size( ) - 1;
        
        for (cnt = 0, i = mynotes.begin( ); i != mynotes.end( ); i++, cnt++) {
            bool hidden = thread->isNoteHidden( *i, ch, stamp );
            DLString from = thread->getNoteFrom( *i, ch );

            if (listfilter_parse( ch, cnt, last, *i, from, thread->getNoteText( *i, ch ), hidden, argument.c_str( ) )) {
                DLString label = from + ": " + (*i)->getSubject( );
                DLString readCmd = getName( ) + " read " + DLString( cnt );

                buf << "[" << cnt
                    << (hidden ? " " : "N") << "] "
                    << (web_label_ok( label ) ? web_cmd( ch, readCmd, label ) : label) << "{x";
                if (ch->isCoder() && (*i)->getFlags().getValue() != 0)
                    buf << "  {D[" << (*i)->getFlags().names() << "]{x";
                buf << endl;

                int row = web.row( DLString( cnt ) + ". " + from + ": " + (*i)->getSubject( ),
                                   DLString( cnt ) );
                web.data( row, "unread", !hidden );
                web.action( row, "read", getName( ) + " read " + DLString( cnt ) );
            }
        }
    }
    catch (const Exception &e) {
        ch->pecho(_("Неверный формат, смотри {y{hcсправка письмо список{x.") );
        return;
    }
    
    if (buf.str( ).empty( ))
        ch->pecho( _("Не найдено ни одного сообщения.") );
    else {
        web.send( );
        page_to_char( buf.str( ).c_str( ), ch );
    }
}

void NoteCommand::doRemove( PCharacter *ch, DLString &arguments )
{
    const Note *note;
    DLString arg = arguments.getOneArgument( );
    
    if (!isNoteArg( arg )) {
        ch->pecho( _("Удалить какой номер?") );
        return;
    }

    try {
        note = findNoteArg( ch, arg );

        if (note) {
            if (ch->get_trust( ) < CREATOR && note->getAuthor( ) != ch->getName( ))
                ch->pecho( _("Ты не можешь удалить это сообщение, т.к. не являешься его автором.") );
            else {
                LogStream::sendNotice( ) 
                    << getName( ) << " remove: " 
                    << ch->getName( ) << ", id " << note->getID( ) << endl;
                thread->remove( note );
                ch->pecho( "Ok." );
            }
        }
        else
            echoNoteNotFound( ch, arg );
    } 
    catch (const ExceptionBadType& e) {
        ch->pecho( _("Неправильный номер письма.") );
    }
}

void NoteCommand::doUncatchup( PCharacter *ch, DLString &arguments ) const
{
    XMLAttributeLastRead::Pointer attr;
    DLString arg = arguments.getOneArgument( );
    
    attr = ch->getAttributes( ).getAttr<XMLAttributeLastRead>( "lastread" );

    if (arg.empty( )) {
        attr->setStamp( *thread, 0 );
        ch->pecho( _("Все %N1 помечены как непрочитанные."), thread->getMltNameFor( viewerLang( ch ) ).c_str( ) );
        return;
    }

    if (!isNoteArg( arg )) {
        ch->pecho( _("Неправильный номер письма.") );
        return;
    }

    try {
        const Note *note = findNoteArg( ch, arg );
        
        if (note) {
            attr->setStamp( *thread, note->getID( ) );
            ch->pecho( _("Все %N2, начиная с номера %d, помечены как непрочитанные."), 
                        thread->getMltNameFor( viewerLang( ch ) ).c_str( ), thread->getNoteNumber( ch, note ) );
        }
        else
            echoNoteNotFound( ch, arg );
    }
    catch (const ExceptionBadType& e) {
        ch->pecho( _("Неправильный номер письма.") );
    }
}

bool NoteCommand::doPost( PCharacter *ch, XMLAttributeNoteData::Pointer attr )
{
    XMLNoteData *notedata;

    if (!( notedata = attr->findNote( *thread ) ))
        return false;

    if (notedata->getRecipient( ).empty( )) {
        echo( ch, thread->msgNoRecepient, "Укажите адресата письма." );
        return false;
    }

    Note note;
    notedata->commit( &note );

    // Strip player-injected {h web/command tags before the note reaches recipients'
    // screens (mirrors the channel/utter fix #1082). ch is the live author, a valid
    // viewer, so an injected {I/{L can't deref; colours still render per recipient.
    // The recipient is stripped too: it prints raw in the "To:" line of every
    // reader's copy, and a junk-plus-tag token (e.g. "все {hc'cmd'Label") still
    // delivers via the "все"/"all" token while carrying a clickable command.
    // Immortal authors are trusted: their notes -- above all the god board threads
    // (change/news/questnote/penalty) -- keep {hh/{hc/{hl so announcements can link
    // help, commands and URLs. The anti-injection strip is only for mortal mail.
    if (!ch->is_immortal( )) {
        DLString noteText = note.getText( );
        mudtags_strip_web( noteText, ch );
        note.setText( noteText );
        DLString noteSubject = note.getSubject( );
        mudtags_strip_web( noteSubject, ch );
        note.setSubject( noteSubject );
        DLString noteRecipient = note.getRecipient( );
        mudtags_strip_web( noteRecipient, ch );
        note.setRecipient( noteRecipient );
    }

    note.godsSeeAlways = thread->godsSeeAlways;
    thread->attach( &note );

    echo( ch, thread->msgSent, "Письмо отправлено." );
    LogStream::sendNotice( ) 
        << getName( ) << " post: " 
        << ch->getName( ) << ", id " << note.getID( ) << endl;

    NoteHooks::processNoteMessage( **thread, note );
    attr->clearNote( *thread );
    return true;
}

bool NoteCommand::doFrom( PCharacter *ch, XMLAttributeNoteData::Pointer attr, const DLString &arguments ) const
{
    if (ch->get_trust( ) >= GOD) {
        XMLNoteData *note = attr->makeNote( ch, *thread );
        DLString arg = arguments;
        
        arg = arg.getOneArgument( );
        arg.colourstrip( );

        if (PCharacterManager::find( arg )) {
            ch->pecho( _("Подделка документов запрещена!") );
        }
        else {
            note->setFrom( arguments );
            ch->pecho( "Ok." );
        }

        return true;
    }

    return false;
}

void NoteCommand::doForward( PCharacter *ch, XMLAttributeNoteData::Pointer attr, DLString &arguments ) const
{
    const Note *orig;
    XMLNoteData *note;
    ostringstream buf;
    DLString arg = arguments.getOneArgument( );
    
    if (!isNoteArg( arg )) {
        ch->pecho( _("Перенаправить какой номер?") );
        return;
    }

    try {
        orig = findNoteArg( ch, arg );
    } 
    catch (const ExceptionBadType& e) {
        ch->pecho( _("Неправильный номер письма.") );
        return;
    }

    if (!orig) {
        echoNoteNotFound( ch, arg );
        return;
    }

    note = attr->makeNote( ch, *thread );
    orig->toForwardStream( buf, thread->getNoteFrom( orig, ch ), thread->getNoteText( orig, ch ) );
    note->addLine( buf.str( ) );
    ch->pecho( "Ok." );
}

void NoteCommand::echo( PCharacter *ch, const DLString &msg, const DLString &defaultMsg, const DLString &arg ) const
{
    ostringstream buf;
    buf << (msg.empty( ) ? defaultMsg : msg) << arg << endl;
    ch->send_to( buf );
}

