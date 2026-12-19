#include "badger/window.h"

const char *tb_window_result_name(tb_window_result result)
{
    switch (result)
    {
    case TB_WINDOW_OK:
        return "ok";
    case TB_WINDOW_UNAVAILABLE:
        return "unavailable";
    case TB_WINDOW_SYSTEM_ERROR:
        return "system error";
    }
    return "unknown result";
}

const char *tb_clipboard_result_name(tb_clipboard_result result)
{
    switch (result)
    {
    case TB_CLIPBOARD_OK:
        return "ok";
    case TB_CLIPBOARD_EMPTY:
        return "empty";
    case TB_CLIPBOARD_NO_FORMAT:
        return "no such format";
    case TB_CLIPBOARD_INVALID:
        return "invalid argument";
    case TB_CLIPBOARD_TOO_LARGE:
        return "too large";
    case TB_CLIPBOARD_UNAVAILABLE:
        return "unavailable";
    case TB_CLIPBOARD_BUSY:
        return "busy";
    case TB_CLIPBOARD_TIMED_OUT:
        return "timed out";
    case TB_CLIPBOARD_OS_ERROR:
        return "operating system error";
    }
    return "unknown result";
}
