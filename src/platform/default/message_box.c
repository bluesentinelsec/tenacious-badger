#include "badger/message_box.h"

#include "not_implemented.h"

/* Standard C has nothing to show a message with but its streams. */

tb_message_box_result tb_message_box_show(const tb_message_box_desc *desc,
                                          tb_message_box_error *error)
{
    (void)desc;
    (void)error;
    tb_default_not_implemented("platform.messagebox", "tb_message_box_show");
}
