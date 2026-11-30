/* What every adapter's run of another program shares: releasing its
 * outcome, whose captured text the adapter allocates with malloc, and the
 * names of its statuses. */
#include "badger/process.h"

#include <stdlib.h>

void tb_process_outcome_release(tb_process_outcome *outcome)
{
    const tb_process_outcome empty = TB_PROCESS_OUTCOME_INIT;

    if (outcome == NULL)
    {
        return;
    }
    free(outcome->output);
    free(outcome->error);
    *outcome = empty;
}

const char *tb_process_status_name(tb_process_status status)
{
    switch (status)
    {
    case TB_PROCESS_EXITED:
        return "the program ran and exited";
    case TB_PROCESS_NOT_FOUND:
        return "the program was not found";
    case TB_PROCESS_START_FAILED:
        return "the program could not be started";
    case TB_PROCESS_TIMED_OUT:
        return "the program ran past its time and was ended";
    case TB_PROCESS_WAIT_FAILED:
        return "waiting for the program failed";
    }
    return "unknown status";
}
