/* $Id: homerecall.h,v 1.1.2.3.6.1 2007/06/26 07:17:35 rufina Exp $
 *
 * ruffina, 2004
 */

#ifndef HOMERECALL_H
#define HOMERECALL_H

#include "xmlvariablecontainer.h"
#include "xmlinteger.h"
#include "xmlmap.h"
#include "xmlattribute.h"

#include "playerattributes.h"

/*
 * The home recall points the gods gave a player by hand: a main room and
 * rooms under labels. Data only: the 'homerecall' command is Fenia
 * (dreamland_fenia command/homerecall, utils/homes), which reads this
 * through ch.attribute("homerecall").
 */
class XMLAttributeHomeRecall : public RemortAttribute, public XMLVariableContainer
{
XML_OBJECT
public:
        typedef ::Pointer<XMLAttributeHomeRecall> Pointer;
        typedef XMLMapBase<XMLInteger> LabeledPoints;

        XMLAttributeHomeRecall( );
        virtual ~XMLAttributeHomeRecall( );

        /** A Map: point (the main room vnum, 0 for none) and labeled (an
         *  Array of label -> room vnum). */
        virtual Scripting::Register toRegister( ) const;

private:
        XML_VARIABLE XMLInteger point;
        XML_VARIABLE LabeledPoints labeled;
};

#endif
