/* The clipboard of an interface: its own text, and the clipboard it was
 * given in place of it, the system's for one. The interface's own is what
 * every Copy is kept in, so that it is there to fall back on when the other
 * cannot be used: a system without a clipboard, or one that another
 * program holds. */
#include "ui_clipboard.h"

#include "badger/assert.h"
#include "badger/memory.h"

#include <string.h>

void tb_ui_clipboard_state_free(tb_ui_clipboard_state *state, const tb_blocks *blocks)
{
    tb_blocks_free(blocks, state->text);
    state->text = NULL;
    state->length = 0;
}

void tb_ui_clipboard_state_set_functions(tb_ui_clipboard_state *state,
                                         const tb_ui_clipboard_functions *functions)
{
    TB_ASSERT_MSG(functions == NULL || (functions->read != NULL && functions->write != NULL),
                  "a clipboard is given both of its functions");
    state->functions = functions != NULL ? *functions : TB_LITERAL(tb_ui_clipboard_functions){0};
    state->own_is_newer = false;
    state->fell_back = false;
}

tb_text tb_ui_clipboard_state_text(tb_ui_clipboard_state *state, const tb_blocks *blocks)
{
    tb_ui_clipboard_read_function *const reader = state->functions.read;
    char *text = NULL;
    size_t length = 0;

    if (reader == NULL)
    {
        return tb_text_make(state->text != NULL ? state->text : "", state->length);
    }
    if (!state->own_is_newer && reader(state->functions.user, &text, &length))
    {
        /* What was read is the heap's (tb_ui_clipboard_read_function): it
         * is kept as a copy in the interface's own memory, and released. */
        tb_blocks_free(blocks, state->text);
        state->text = text != NULL ? tb_blocks_copy_text(blocks, text, length) : NULL;
        state->length = text != NULL ? length : 0;
        state->fell_back = false;
        tb_free(text);
    }
    else
    {
        state->fell_back = true;
    }
    return tb_text_make(state->text != NULL ? state->text : "", state->length);
}

void tb_ui_clipboard_state_set_text(tb_ui_clipboard_state *state, const tb_blocks *blocks,
                                    tb_text text)
{
    /* The text may be the clipboard's own, borrowed from it: copy first. */
    tb_ui_clipboard_write_function *const writer = state->functions.write;
    char *const copy = tb_blocks_copy_text(blocks, text.bytes, text.length);

    tb_blocks_free(blocks, state->text);
    state->text = copy;
    state->length = text.length;
    if (writer == NULL)
    {
        return;
    }
    state->own_is_newer = !writer(state->functions.user, tb_text_make(copy, text.length));
    state->fell_back = state->own_is_newer;
}

size_t tb_ui_clipboard_unix_lines(char *text, size_t length)
{
    size_t written = 0;

    for (size_t index = 0; index < length; index++)
    {
        if (text[index] != '\r')
        {
            text[written] = text[index];
            written++;
            continue;
        }
        text[written] = '\n';
        written++;
        if (index + 1 < length && text[index + 1] == '\n')
        {
            index++;
        }
    }
    if (written < length)
    {
        text[written] = '\0';
    }
    return written;
}

/* ---------------------------------------------------------------------------
 * A window system's clipboard, as an interface's.
 * ------------------------------------------------------------------------- */

static bool tb_ui_system_clipboard_read(void *user, char **text, size_t *length)
{
    void *bytes = NULL;
    size_t read = 0;

    switch (tb_clipboard_read((tb_window_system *)user, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT,
                              &bytes, &read))
    {
    case TB_CLIPBOARD_OK:
        /* Programs of Windows end lines with "\r\n"; the interface's text
         * has "\n" alone. */
        *text = (char *)bytes;
        *length = tb_ui_clipboard_unix_lines((char *)bytes, read);
        return true;
    case TB_CLIPBOARD_EMPTY:
    case TB_CLIPBOARD_NO_FORMAT:
    case TB_CLIPBOARD_INVALID:
        /* The clipboard was read, and holds no text: an image another
         * program copied, or nothing. Paste then pastes nothing, and not
         * something the interface copied before that. */
        *text = NULL;
        *length = 0;
        return true;
    case TB_CLIPBOARD_TOO_LARGE:
    case TB_CLIPBOARD_UNAVAILABLE:
    case TB_CLIPBOARD_BUSY:
    case TB_CLIPBOARD_TIMED_OUT:
    case TB_CLIPBOARD_OS_ERROR:
        break;
    }
    return false;
}

static bool tb_ui_system_clipboard_write(void *user, tb_text text)
{
    const tb_clipboard_item item = {TB_CLIPBOARD_TEXT, text.bytes, text.length};

    return tb_clipboard_write((tb_window_system *)user, TB_CLIPBOARD_SYSTEM, &item, 1) ==
           TB_CLIPBOARD_OK;
}

void tb_ui_clipboard_state_use_system(tb_ui_clipboard_state *state, tb_window_system *system)
{
    const tb_ui_clipboard_functions functions = {
        .read = tb_ui_system_clipboard_read, .write = tb_ui_system_clipboard_write, .user = system};

    tb_ui_clipboard_state_set_functions(state, system != NULL ? &functions : NULL);
}
