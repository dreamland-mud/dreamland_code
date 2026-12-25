/* $Id$
 *
 * ruffina, 2004
 */
/***************************************************************************
                          impl.cpp  -  description
                             -------------------
    begin                : Fri Apr 13 2001
    copyright            : (C) 2001 by Igor S. Petrenko
    email                : nofate@europe.com
 ***************************************************************************/

#include "xmlattributeplugin.h"
#include "objectbehaviorplugin.h"
#include "roombehaviorplugin.h"
#include "commandtemplate.h"

#include "groupchannel.h"
#include "corder.h"
#include "configs.h"
#include "configweb.h"
#include "chatweb.h"
#include "run.h"
#include "autotrack.h"
#include "writing.h"
#include "pcname.h"
#include "sandboxservlet.h"
#include "so.h"

extern "C"
{
        SO::PluginList initialize_comm( )
        {
                SO::PluginList ppl;
            
                Plugin::registerPlugin<ConfigCommand>( ppl );
                // Listeners run in this order. The account config goes onto the
                // character first, so config_state reports what the player has.
                Plugin::registerPlugin<AccountConfigLoginListener>( ppl );
                Plugin::registerPlugin<ConfigWebStateListener>( ppl );
                Plugin::registerPlugin<ChatWebStateListener>( ppl );
                Plugin::registerPlugin<AccountConfigWebNotifier>( ppl );

                Plugin::registerPlugin<SpeedWalkUpdateTask>( ppl );
                Plugin::registerPlugin<AutotrackPlugin>( ppl );
                Plugin::registerPlugin<SandboxReaper>( ppl );
                Plugin::registerPlugin<SandboxReloadListener>( ppl );
                Plugin::registerPlugin<XMLAttributeRegistrator<XMLAttributeSpeedWalk> >( ppl );

                Plugin::registerPlugin<COrder>( ppl );
                Plugin::registerPlugin<CWrite>( ppl );
                
                Plugin::registerPlugin<XMLAttributeRegistrator<XMLAttributeNameForm> >( ppl );
                Plugin::registerPlugin<NameFormLoginListener>( ppl );

        	Plugin::registerPlugin<GroupChannel>( ppl );
                return ppl;
        }
}
