/* macOS's message box, beyond badger/message_box.h: a test's closes itself. */
#ifndef TB_PLATFORM_MACOS_MESSAGE_BOX_H
#define TB_PLATFORM_MACOS_MESSAGE_BOX_H

#include "badger/message_box.h"

/* tb_message_box_show(), closed by the system after `seconds`; 0 for never. */
tb_message_box_result tb_macos_message_box(const tb_message_box_desc *desc, double seconds,
                                           tb_message_box_error *error);

#endif
