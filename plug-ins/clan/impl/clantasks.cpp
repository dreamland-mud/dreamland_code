#include "clantasks.h"
#include "clanrecords.h"
#include "dlscheduler.h"
#include "descriptor.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "dreamland.h"
#include "logstream.h"
#include "date.h"
#include "object.h"
#include "merc.h"
#include "clanreference.h"
#include "clantypes.h"

CLAN(artificer);

/** How often online clan members get their tenure banked and ranks checked. */
static const int TENURE_PERIOD = 5 * 60;

void ClanTenureTask::run( )
{
    for (Descriptor *d = descriptor_list; d; d = d->next) {
        if (d->connected != CON_PLAYING || !d->character)
            continue;

        PCharacter *pc = d->character->getPC( );
        if (!pc)
            continue;

        clan_bank_tenure( pc );
        clan_promote_tenure( pc );
    }
}

int ClanTenureTask::getPriority( ) const
{
    return SCDP_AUTO + 20;
}

void ClanTenureTask::after( )
{
    DLScheduler::getThis( )->putTaskInSecond( TENURE_PERIOD, Pointer( this ) );
}

void ClanDecayTask::run( )
{
    time_t now = dreamland->getCurrentTime( );
    int count = 0;

    for (auto &p: PCharacterManager::getPCM( ))
        if (clan_decay( p.second, now )) {
            PCharacterManager::saveMemory( p.second );
            count++;
        }

    if (count > 0)
        LogStream::sendNotice( ) << "Clan decay: " << count << " long-offline players lost tenure ranks." << endl;
}

int ClanDecayTask::getPriority( ) const
{
    // After PlayerLoadTask (SCDP_BOOT + 10) has filled the player list at boot.
    return SCDP_AUTO + 21;
}

void ClanDecayTask::after( )
{
    DLScheduler::getThis( )->putTaskInSecond( Date::SECOND_IN_DAY, Pointer( this ) );
}

/** What a minute without the relic takes off a crafted item's timer: an hour. */
static const int RELIC_DECAY_TICKS = 60;

void ArtificerRelicDecayTask::run( )
{
    ClanData *data = clan_artificer->getData( );
    if (!data || data->hasItem( ))
        return;

    for (Object *obj = object_list; obj; obj = obj->next) {
        // At 1 the next object update crumbles it the usual way.
        if (obj->timer <= 1)
            continue;

        Character *ch = obj->getCarrier( );
        if (!ch || ch->is_npc( ) || ch->is_immortal( ) || ch->getClan( ) != clan_artificer)
            continue;

        if (obj->getProperty( "craft_made" ).empty( ))
            continue;

        obj->timer = max( 1, obj->timer - RELIC_DECAY_TICKS );
    }
}

int ArtificerRelicDecayTask::getPriority( ) const
{
    return SCDP_ROUND + 91;
}

void ArtificerRelicDecayTask::after( )
{
    DLScheduler::getThis( )->putTaskInSecond( Date::SECOND_IN_MINUTE, Pointer( this ) );
}

void ClanLoginListener::run( int oldState, int newState, Descriptor *d )
{
    if (newState != CON_PLAYING || !d->character)
        return;

    if (PCharacter *pc = d->character->getPC( ))
        clan_login( pc );
}
