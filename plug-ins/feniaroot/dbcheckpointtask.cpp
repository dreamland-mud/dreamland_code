#include <stdlib.h>
#include <db_cxx.h>

#include "dbcheckpointtask.h"
#include "dlscheduler.h"
#include "feniamanager.h"
#include "txncontext.h"
#include "logstream.h"
#include "profiler.h"

static const long DB_CHECKPOINT_PERIOD = 600;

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

void DbCheckpointTask::run( )
{
    FeniaManager *manager = FeniaManager::getThis( );
    DbEnvContext *ctx = manager ? manager->getDbEnv( ) : NULL;

    if (ctx && ctx->dbEnv) {
        try {
            ProfilerBlock profiler( "Fenia::checkpoint", 100 );
            DbEnv *env = ctx->dbEnv;

            env->txn_checkpoint( 0, 0, 0 );

            int removed = unneeded_logs( env );
            if (removed > 0) {
                env->log_archive( NULL, DB_ARCH_REMOVE );
                LogStream::sendNotice( )
                    << "Fenia DB checkpoint: " << removed << " old log file(s) removed" << endl;
            }
        } catch (const DbException &e) {
            LogStream::sendError( ) << "Fenia DB checkpoint: " << e.what( ) << endl;
        }
    }

    DLScheduler::getThis( )->putTaskInSecond( DB_CHECKPOINT_PERIOD, Pointer( this ) );
}

int DbCheckpointTask::getPriority( ) const
{
    return SCDP_AUTO;
}
