#include <sstream>
#include "logstream.h"
#include "maniplist.h"
#include "commandmanager.h"


Manip::Manip( const DLString &cmdName, const DLString &args ) 
{
    this->cmdName = cmdName;
    cmd = commandManager->findExact( cmdName );
    this->args = args;
}

DLString Manip::toString( lang_t lang ) const
{
    if (cmd.isEmpty()) {
        LogStream::sendError() << "WEB: menu item has invalid command " << cmdName << endl;
        return DLString::emptyString;
    }

    // The entry is dispatched back through the parser as typed, so it must be
    // the command's name in the reader's language, not the Russian one for
    // everybody. getNameFor already falls back when a slot is empty.
    return cmd->getNameFor( lang ) + " " + args;
}

// Menu commands carry pocket names and item keywords inside a double-quoted
// attribute. The mudtags pass turns < and > into entities but leaves & and "
// alone: a " would end the attribute and add new ones, and a typed &lt;
// would reach the client as a real <. A brace becomes an entity too: as a
// brace the tag pass reads a tag ({h, or {x ending the {Iw), and a doubled
// one prints as a stray brace for telnet readers.
static DLString attr_escape( const DLString &value )
{
    DLString out;

    for (DLString::size_type i = 0; i < value.size( ); i++)
        switch (value[i]) {
        case '&': out << "&amp;"; break;
        case '"': out << "&quot;"; break;
        case '{': out << "&#123;"; break;
        default: out << value[i]; break;
        }

    return out;
}

const DLString ManipList::TAG = "m";
const DLString ManipList::ATTR_CMD = "c";
const DLString ManipList::ATTR_LOCAL = "l";
const DLString ManipList::THIS = "$";

ManipList::~ManipList( )
{
}

DLString ManipList::toString( ) const 
{
    ostringstream buf;

    buf << "{Iw<" << TAG << " ";
    
    if (manips.size( ) > 0) {
        buf << ATTR_CMD << "=\"";
        for (list<Manip>::const_iterator m = manips.begin( );
             m != manips.end( );
             m++)
        {
            buf << attr_escape( m->toString( lang ) ) << ",";
        }

        buf << "\" ";
    }
   
    if (locals.size( ) > 0) {
        buf << ATTR_LOCAL << "=\"";
        for (list<Manip>::const_iterator m = locals.begin( );
             m != locals.end( );
             m++)
        {
            buf << attr_escape( m->toString( lang ) ) << ",";
        }
        buf << "\" ";
    }

    buf << "i=\"" << getID( ) << "\">{Ix"
        << descr << "{Iw</" << TAG << ">{Ix";
    return buf.str( );
}

