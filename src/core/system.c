/* What the engine adds to the system interface without the platform's help.
 * The interface itself is implemented by each platform adapter. */
#include "badger/system.h"

const char *tb_system_result_name(tb_system_result result)
{
    switch (result)
    {
    case TB_SYSTEM_OK:
        return "ok";
    case TB_SYSTEM_BUFFER_TOO_SMALL:
        return "buffer too small";
    case TB_SYSTEM_UNAVAILABLE:
        return "unavailable";
    case TB_SYSTEM_ACCESS:
        return "access denied";
    case TB_SYSTEM_NO_MEMORY:
        return "out of memory";
    case TB_SYSTEM_OS_ERROR:
        return "operating system error";
    }
    return "unknown result";
}
