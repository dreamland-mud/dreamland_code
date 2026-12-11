#include "nobug.h"
#include "penaltytime.h"

#include "admincommand.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "xmlattribute.h"
#include "wiznet.h"
#include "def.h"
#include "l10n.h"

/*---------------------------------------------------------------------------
 * 'nobug' command: nobug <player> [<time>|forever|off]
 *--------------------------------------------------------------------------*/
CMDADM( nobug )
{
    try {
        DLString arguments = constArguments;
        DLString name = arguments.getOneArgument( );

        if (name.empty( )) {
            ch->pecho("Nobug whom?");
            return;
        }

        PCMemoryInterface *pci = PCharacterManager::find( name );
        if (!pci) {
            ch->pecho("Player not found. Give the full name.");
            return;
        }

        XMLAttributes *attributes = &pci->getAttributes( );
        XMLAttributeNoBug::Pointer attr;
        arguments.stripWhiteSpace( );

        if (arguments == "off") {
            attr = attributes->findAttr<XMLAttributeNoBug>( "nobug" );

            if (attr) {
                attr->end( pci );
                attributes->eraseAttribute( "nobug" );
                PCharacterManager::saveMemory( pci );
                ch->pecho("NOBUG removed.");
                wiznet( WIZ_PENALTIES, WIZ_SECURE, 0,
                        "%^C1 restores bug reports to %s.", ch, pci->getName( ).c_str( ) );
            }
            else {
                ch->pecho("No NOBUG to remove.");
            }
        }
        else if (arguments.empty( )) {
            attr = attributes->findAttr<XMLAttributeNoBug>( "nobug" );

            if (attr)
                ch->pecho( "%s", attr->getUntilString( false ).c_str( ) );
            else
                ch->pecho("none");
        }
        else {
            int second = (arguments == "forever") ? -1 : Date::getSecondFromString( arguments );

            attr = attributes->getAttr<XMLAttributeNoBug>( "nobug" );
            attr->setTime( second );
            attr->start( pci );
            PCharacterManager::saveMemory( pci );

            ch->pecho("NOBUG set.");
            wiznet( WIZ_PENALTIES, WIZ_SECURE, 0,
                    "%^C1 revokes %s's bug reports.", ch, pci->getName( ).c_str( ) );
        }
    }
    catch (const ExceptionBadDateString& ex) {
        ch->pecho( "%s", ex.what( ) );
    }
}

/*---------------------------------------------------------------------------
 *  XMLAttributeNoBug
 *--------------------------------------------------------------------------*/
XMLAttributeNoBug::XMLAttributeNoBug( )
{
}

void XMLAttributeNoBug::start( PCMemoryInterface *pcm ) const
{
    PCharacter *pch;

    if ((pch = dynamic_cast<PCharacter *>( pcm )))
        pch->pecho( _("Боги запретили тебе сообщать об ошибках %1$s."), penalty_until( time.getValue( ), getTime( ), pch ).c_str( ) );
}

void XMLAttributeNoBug::end( PCMemoryInterface *pcm ) const
{
    PCharacter *pch;

    if ((pch = dynamic_cast<PCharacter *>( pcm )))
        pch->pecho(_("Боги снова разрешили тебе сообщать об ошибках."));
}
