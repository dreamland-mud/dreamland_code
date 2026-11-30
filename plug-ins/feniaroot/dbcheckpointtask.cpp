#include <stdlib.h>
#include <db_cxx.h>

#include "dbcheckpointtask.h"
#include "dlscheduler.h"
#include "feniamanager.h"
#include "txncontext.h"
#include "messengers.h"
#include "logstream.h"
#include "profiler.h"

static const long DB_CHECKPOINT_PERIOD = 600;

/* True while the current failure streak has already alerted, so a broken trim
 * mails once, not every DB_CHECKPOINT_PERIOD. */
static bool alerted = false;

/* Count of log files no longer needed for normal recovery. */
static int unneeded_logs( DbEnv *env )
{
    char **list = NULL;
    int count = 0;

    env->log_archive( &list, 0 );
    if (list) {
        for (char **p = list; *p; p++)
            count++;
        free( list );
    }
    return count;
}

static void report_failure( const DLString &what )
{
    LogStream::sendError( ) << "Fenia DB checkpoint: " << what << endl;

    if (!alerted) {
        alerted = true;
        send_admin_alert( "Fenia DB checkpoint failing",
            "The in-game Fenia DB checkpoint task (feniaroot DbCheckpointTask) failed: "
            + what + ". Until it works again the BDB logs in var/db/fenia pile up "
            "and fill the disk. Details in the game log, lines starting with "
            "'Fenia DB checkpoint'." );
    }
}

void DbCheckpointTask::run( )
{
    FeniaManager *manager = FeniaManager::getThis( );
    DbEnvContext *ctx = manager ? manager->getDbEnv( ) : NULL;

    if (ctx && ctx->dbEnv) {
        try {
            ProfilerBlock profiler( "Fenia::checkpoint", 100 );
            DbEnv *env = ctx->dbEnv;

            env->txn_checkpoint( 0, 0, 0 );

            int before = unneeded_logs( env );
            int left = 0;

            if (before > 0) {
                // DB_ARCH_REMOVE never reports a failed unlink, so count again.
                env->log_archive( NULL, DB_ARCH_REMOVE );
                left = unneeded_logs( env );

                if (before > left)
                    LogStream::sendNotice( )
                        << "Fenia DB checkpoint: " << (before - left)
                        << " old log file(s) removed" << endl;
            }

            if (left > 0)
                report_failure( DLString( left ) + " unneeded log file(s) could not be removed" );
            else
                alerted = false;

        } catch (const DbException &e) {
            report_failure( e.what( ) );
        }
    }

    DLScheduler::getThis( )->putTaskInSecond( DB_CHECKPOINT_PERIOD, Pointer( this ) );
}

int DbCheckpointTask::getPriority( ) const
{
    return SCDP_AUTO;
}
