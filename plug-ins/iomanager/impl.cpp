/* $Id$
 *
 * ruffina, 2004
 */
#include "so.h"
#include "mocregistrator.h"
#include "xmlattributeplugin.h"

#include "wrapperhandler.h"
#include "nannyhandler.h"
#include "interprethandler.h"
#include "pagerhandler.h"
#include "serversocket.h"
#include "serversocketcontainer.h"
#include "iomanager.h"
#include "defaultbufferhandler.h"
#include "webprompt.h"
#include "webmanip.h"
#include "backdoorhandler.h"
#include "badnames.h"
#include "lasthost.h"
#include "lastdevice.h"
#include "ban.h"
#include "resume.h"

extern "C" {
    
    SO::PluginList initialize_iomanager( ) 
    {
        SO::PluginList ppl;

        Plugin::registerPlugin<InputHandlerRegistrator<InterpretHandler> >( ppl );
        Plugin::registerPlugin<InputHandlerRegistrator<WrapperHandler> >( ppl );
        Plugin::registerPlugin<InputHandlerRegistrator<NannyHandler> >( ppl );
        Plugin::registerPlugin<InputHandlerRegistrator<PagerHandler> >( ppl );
        Plugin::registerPlugin<InputHandlerRegistrator<BackdoorHandler> >( ppl );
        Plugin::registerPlugin<MocRegistrator<ServerSocket> >( ppl );
        Plugin::registerPlugin<ServerSocketContainer>( ppl );
        Plugin::registerPlugin<DefaultBufferHandlerPlugin>( ppl );
        Plugin::registerPlugin<IOManager>( ppl );
        Plugin::registerPlugin<WebPromptManager>( ppl );
        Plugin::registerPlugin<WebManipManager>( ppl );
        Plugin::registerPlugin<BadNames>( ppl );
        Plugin::registerPlugin<XMLAttributeRegistrator<XMLAttributeLastHost> >(ppl);
        Plugin::registerPlugin<XMLAttributeLastHostListenerPlugin>( ppl );
        Plugin::registerPlugin<XMLAttributeRegistrator<XMLAttributeDevices> >(ppl);
        Plugin::registerPlugin<XMLAttributeDevicesListenerPlugin>( ppl );
        Plugin::registerPlugin<BanManager>( ppl );
        Plugin::registerPlugin<SessionTokenKeeper>( ppl );
        
        return ppl;
    }
}



