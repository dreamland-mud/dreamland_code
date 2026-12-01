/* $Id: impl.cpp,v 1.1.4.6.6.3 2008/03/26 10:57:27 rufina Exp $
 *
 * ruffina, 2004
 */
#include "commandtemplate.h"
#include "wrappermanager.h"
#include "wrappersplugin.h"
#include "feniacroaker.h"
#include "xmlattributecodesource.h"
#include "xmlvariableregistrator.h"
#include "commandtableloader.h"
#include "behaviorloader.h"
#include "setbehavior.h"
#include "mocregistrator.h"
#include "itemeconomy.h"
#include "dbcheckpointtask.h"
#include "plugin.h"
#include "so.h"

// Gear-sage scorer of a prototype (characterwrapper.cpp).
double ga_proto_points( obj_index_data *pObj, bool caster );

/** Hands the prototype scorer to the item price model (fight_core); cleared on
 *  unload so fight_core never calls into an unloaded plugin. */
class ItemProtoPointsHook : public Plugin {
public:
    virtual void initialization( ) { item_set_proto_points_fn( &ga_proto_points ); }
    virtual void destruction( )    { item_set_proto_points_fn( 0 ); }
};

extern "C"
{
    SO::PluginList initialize_feniaroot( )
    {
        SO::PluginList ppl;
        
        Plugin::registerPlugin<WrapperManager>( ppl );
        Plugin::registerPlugin<WrappersPlugin>( ppl );
        Plugin::registerPlugin<FeniaCroaker>(ppl);
        Plugin::registerPlugin<XMLAttributeRegistrator<XMLAttributeCodeSource> >( ppl );
        Plugin::registerPlugin<CommandTableLoader>(ppl);
        Plugin::registerPlugin<FeniaCommandBindingCheck>(ppl);
        Plugin::registerPlugin<XMLVariableRegistrator<BehaviorHelp> >( ppl );
        Plugin::registerPlugin<MocRegistrator<DefaultBehavior> >(ppl);
        Plugin::registerPlugin<MocRegistrator<SetBehavior> >(ppl);
        Plugin::registerPlugin<BehaviorLoader>(ppl);
        Plugin::registerPlugin<ItemProtoPointsHook>(ppl);
        Plugin::registerPlugin<DbCheckpointTask>(ppl);
        
        return ppl;
    }
}


