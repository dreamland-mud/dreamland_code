#ifndef DBCHECKPOINTTASK_H
#define DBCHECKPOINTTASK_H

#include "schedulertaskroundplugin.h"

/* Checkpoints the Fenia BDB environment every DB_CHECKPOINT_PERIOD seconds and
 * removes the log files the checkpoint frees. The engine opens the env with
 * DB_RECOVER and never checkpoints it otherwise, and a clean exit skips the env
 * close, so without this task the logs only shrink when an outside db_archive
 * runs with the game stopped, and a long uptime fills the disk.
 *
 * Runs in the game loop on the handle the game already holds, so it needs no
 * outside tool. A failure or a log file left behind alerts the immortals once
 * per failure streak. First run on plugin load. */
class DbCheckpointTask : public SchedulerTaskRoundPlugin {
public:
    typedef ::Pointer<DbCheckpointTask> Pointer;

    virtual void run( );
    virtual int getPriority( ) const;
};

#endif
