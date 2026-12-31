/* What a message box is on every platform: its error, and when a failure is
 * worth one. Each platform's adapter shows it. */
#include "badger/message_box.h"

#include "../platform/shared/message_box_driver.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/process.h"

tb_message_box_result tb_message_box_fail(tb_message_box_error *error, tb_message_box_result result,
                                          const char *why)
{
    if (error != NULL)
    {
        error->result = result;
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s", why);
    }
    return result;
}

bool tb_message_box_tell_failure(const char *program, const char *message)
{
    TB_ASSERT(program != NULL && message != NULL);
    if (!tb_process_is_discarded(TB_PROCESS_OUTPUT) || !tb_process_is_discarded(TB_PROCESS_ERROR))
    {
        return false;
    }
    /* coverage-off: on macOS the box waits for a person to answer it */
    const tb_message_box_desc desc = {
        .kind = TB_MESSAGE_BOX_ERROR, .title = program, .message = message};
    return tb_message_box_show(&desc, NULL) == TB_MESSAGE_BOX_SHOWN;
    /* coverage-on */
}
