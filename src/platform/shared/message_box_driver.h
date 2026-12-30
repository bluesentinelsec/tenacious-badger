/* What each platform's message box shares, beyond badger/message_box.h. */
#ifndef TB_PLATFORM_SHARED_MESSAGE_BOX_DRIVER_H
#define TB_PLATFORM_SHARED_MESSAGE_BOX_DRIVER_H

#include "badger/message_box.h"

/* Write why a box was not shown, where a caller asked, and return `result`. */
tb_message_box_result tb_message_box_fail(tb_message_box_error *error, tb_message_box_result result,
                                          const char *why);

#endif
