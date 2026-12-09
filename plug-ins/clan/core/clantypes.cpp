/* $Id$
 *
 * ruffina, 2004
 */
#include "clantypes.h"
#include "logstream.h"

#include "object.h"
#include "objectmanager.h"
#include "clanreference.h"
#include "fenia_utils.h"

/*-----------------------------------------------------------------
 * ClanData 
 *----------------------------------------------------------------*/
const DLString ClanData::TABLE_NAME = "clan-data";
const DLString ClanData::NODE_NAME = "ClanData";

ClanData::ClanData( )  : itemID(0)
{
    defeat.resize( 5 );
    victory.resize( 5 );
}

ClanData::ClanData( const DLString &n ) : name( n ), itemID(0)
{
    defeat.resize( 5 );
    victory.resize( 5 );
}

ClanData::~ClanData( )
{
}

int ClanData::getDiplomacy( Clan *clan ) const
{
    Diplomacy::const_iterator i;
    
    i = diplomacy.find( clan->getName( ) );

    if (i == diplomacy.end( ))
        return 0;
    else
        return i->second.getValue( );
}

int ClanData::getProposition( Clan *clan ) const
{
    Diplomacy::const_iterator i;
    
    i = proposition.find( clan->getName( ) );

    // No offer on record means the status quo, not an alliance offer.
    if (i == proposition.end( ))
        return getDiplomacy( clan );
    else
        return i->second.getValue( );
}

void ClanData::setDiplomacy( Clan *clan, int dip )
{
    diplomacy[clan->getName( )] = dip;
}

void ClanData::setProposition( Clan *clan, int dip )
{
    proposition[clan->getName( )] = dip;
}

DLString ClanData::getTableName( ) const
{
    return TABLE_NAME;
}

DLString ClanData::getNodeName( ) const
{
    return NODE_NAME;
}

void ClanData::save( )
{
    saveXML( this, name, true );
}

void ClanData::load( )
{
    loadXML( this, name, true );

    // Stored data written before the bank existed carries an empty <bank/> node
    // with no type attribute, which deserializes to a null pointer. Nothing else
    // ever assigns this field, and 'clan bank' refuses to run without it -- so a
    // clan in that state could never obtain a bank by any means. Seed one.
    if (bank.isEmpty( ))
        bank.setPointer( new ClanBank );
}

void ClanData::setItem( Object *obj, bool fNotify )
{
    bool had = hasItem( );

    itemID = obj->getID( );
    save( );

    if (fNotify && !had && hasItem( ))
        gprog( "onClanRelic", "si", name.c_str( ), 1 );
}

void ClanData::unsetItem( Object *obj )
{
    if (obj->getID( ) == itemID && hasItem( )) {
        itemID = 0;
        save( );
        gprog( "onClanRelic", "si", name.c_str( ), 0 );
    }
}


/*-----------------------------------------------------------------
 * ClanMembership 
 *----------------------------------------------------------------*/
ClanCatalogItem::ClanCatalogItem( )
{
}

ClanMembership::ClanMembership( )
                : mode( 0, &petition_table ),
                  minLevel( 999 ),
                  removable( false ),
                  reformed( false )
{
}

ClanMembership::~ClanMembership( )
{
}

/*-----------------------------------------------------------------
 * ClanBank
 *----------------------------------------------------------------*/
ClanBank::~ClanBank( )
{
}

