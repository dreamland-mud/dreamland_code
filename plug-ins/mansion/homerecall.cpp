/* $Id: homerecall.cpp,v 1.1.2.15.6.4 2008/07/26 19:08:53 rufina Exp $
 *
 * ruffina, 2004
 */

#include "homerecall.h"

#include "fenia/register-impl.h"
#include "idcontainer.h"
#include "regcontainer.h"

/*----------------------------------------------------------------------------
 * XMLAttributeHomeRecall
 *---------------------------------------------------------------------------*/
XMLAttributeHomeRecall::XMLAttributeHomeRecall( ) 
{
}

XMLAttributeHomeRecall::~XMLAttributeHomeRecall( ) 
{
}

Scripting::Register XMLAttributeHomeRecall::toRegister( ) const
{
    Scripting::Register labeledReg = Scripting::Register::handler<RegContainer>( );
    RegContainer *labeledMap = labeledReg.toHandler( ).getDynamicPointer<RegContainer>( );

    for (LabeledPoints::const_iterator l = labeled.begin( ); l != labeled.end( ); l++)
        labeledMap->setField( Scripting::Register( l->first ), Scripting::Register( l->second.getValue( ) ) );

    Scripting::Register result = Scripting::Register::handler<IdContainer>( );
    IdContainer *map = result.toHandler( ).getDynamicPointer<IdContainer>( );
    map->setField( Scripting::IdRef( "point" ), point.getValue( ) );
    map->setField( Scripting::IdRef( "labeled" ), labeledReg );
    return result;
}
