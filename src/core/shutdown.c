/* What the shutdown interface needs nothing of the platform for: the names
 * of its reasons and results. The interface itself is each platform
 * adapter's. */
#include "badger/shutdown.h"

const char *tb_shutdown_reason_name(tb_shutdown_reason reason)
{
    switch (reason)
    {
    case TB_SHUTDOWN_NONE:
        return "not asked";
    case TB_SHUTDOWN_INTERRUPT:
        return "interrupted";
    case TB_SHUTDOWN_TERMINATE:
        return "terminated";
    case TB_SHUTDOWN_HANGUP:
        return "hung up";
    case TB_SHUTDOWN_SESSION_END:
        return "session ended";
    case TB_SHUTDOWN_REQUESTED:
        return "requested";
    }
    return "unknown reason";
}

const char *tb_shutdown_result_name(tb_shutdown_result result)
{
    switch (result)
    {
    case TB_SHUTDOWN_OK:
        return "ok";
    case TB_SHUTDOWN_NO_MEMORY:
        return "out of memory";
    case TB_SHUTDOWN_TOO_MANY:
        return "too many listeners";
    case TB_SHUTDOWN_OS_ERROR:
        return "operating system error";
    }
    return "unknown result";
}
