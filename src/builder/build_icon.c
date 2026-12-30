/* A Windows icon from a project's PNG (build_internal.h), by badger/icon.h. */
#include "build_internal.h"

#include "badger/bitmap.h"
#include "badger/icon.h"
#include "badger/memory.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool tb_build_write_icon(const char *png_path, const char *ico_path)
{
    size_t size = 0;
    uint8_t *const bytes = tb_build_read_file(png_path, &size);
    tb_bitmap *picture = NULL;
    tb_stream icon = {0};
    bool good =
        bytes != NULL && tb_bitmap_decode(bytes, size, NULL, NULL, &picture, NULL) == TB_BITMAP_OK;

    tb_free(bytes);
    tb_stream_open_buffer(NULL, &icon);
    if (good && tb_icon_write(picture, TB_ICON_ICO, &icon) == TB_BITMAP_OK)
    {
        size_t length = 0;
        const unsigned char *const written = tb_stream_buffer_bytes(&icon, &length);
        good = tb_build_write_file(ico_path, written, length);
    }
    else
    {
        good = false;
    }
    (void)tb_stream_close(&icon);
    tb_bitmap_destroy(picture);
    return good;
}
