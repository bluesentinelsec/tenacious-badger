/* The engine's ui actions and context: the definitions of ui.json, which
 * the build carries in the library, for every menu and tool to navigate by
 * keyboard, mouse wheel and gamepad alike (docs/input.md#the-ui-context). */
#include "input_internal.h"

#include "badger/assert.h"

#include <stddef.h>

/* Written by the build from src/input/ui.json (cmake/EmbedText.cmake). */
extern const char tb_input_ui_text[];
extern const size_t tb_input_ui_text_length;

const char *tb_input_ui_definitions(size_t *length)
{
    TB_ASSERT(length != NULL);
    *length = tb_input_ui_text_length;
    return tb_input_ui_text;
}

tb_input_file_result tb_input_load_ui(tb_input *input, tb_input_file_error *error)
{
    TB_ASSERT(input != NULL);
    return tb_input_load(input, tb_input_ui_text, tb_input_ui_text_length, "ui.json", error);
}
