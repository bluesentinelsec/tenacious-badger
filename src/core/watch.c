/* What the directory-watching interface does the same on every platform,
 * and so needs nothing of one: names. */
#include "badger/watch.h"

const char *tb_watch_result_name(tb_watch_result result)
{
    switch (result)
    {
    case TB_WATCH_OK:
        return "ok";
    case TB_WATCH_TIMEOUT:
        return "timeout";
    case TB_WATCH_NOT_FOUND:
        return "not found";
    case TB_WATCH_NOT_DIRECTORY:
        return "not a directory";
    case TB_WATCH_ACCESS:
        return "access denied";
    case TB_WATCH_INVALID:
        return "invalid argument";
    case TB_WATCH_NO_MEMORY:
        return "out of memory";
    case TB_WATCH_UNAVAILABLE:
        return "unavailable";
    case TB_WATCH_OS_ERROR:
        return "operating system error";
    }
    return "unknown result";
}

const char *tb_watch_event_kind_name(tb_watch_event_kind kind)
{
    switch (kind)
    {
    case TB_WATCH_CREATED:
        return "created";
    case TB_WATCH_MODIFIED:
        return "modified";
    case TB_WATCH_REMOVED:
        return "removed";
    case TB_WATCH_RENAMED:
        return "renamed";
    case TB_WATCH_OVERFLOW:
        return "overflow";
    }
    return "unknown event";
}
