/** @file icon.h
 * @brief A program's icon, in the file its operating system takes one in, made
 * from one picture.
 *
 * Windows takes an `.ico` and macOS an `.icns`, each of which holds the picture
 * at several sizes. A desktop on Linux takes a PNG of one size.
 *
 * @code
 * tb_stream_open_file(path, TB_FILE_WRITE | TB_FILE_CREATE, NULL, &file);
 * result = tb_icon_write(picture, TB_ICON_ICO, &file);
 * @endcode
 *
 * It is a primitive. badger_project(), in CMake, is what gives a project's program
 * the icon its manifest names (docs/projects.md).
 *
 * @par Threading
 * Every function is thread-safe as long as no two calls share a bitmap that one
 * of them changes, or a stream.
 */
#ifndef TB_ICON_H
#define TB_ICON_H

#include "badger/api.h"
#include "badger/bitmap.h"
#include "badger/stream.h"

/** @brief The files an icon is written as. */
typedef enum tb_icon_format
{
    TB_ICON_ICO, /**< Windows': 256, 64, 48, 32 and 16 pixels across. */
    /** macOS's: 32, 64, 128 and 256 pixels across, and 512 and 1024 where the
     * picture is that large. */
    TB_ICON_ICNS,
    TB_ICON_PNG /**< Linux's: a PNG, 256 pixels across, for `hicolor/256x256/apps`. */
} tb_icon_format;

/**
 * @brief Write a picture as an icon of every size its format holds.
 *
 * A size smaller than the picture is averaged from it. A larger one repeats its
 * pixels, so that pixel art stays sharp. A picture of 1024 by 1024 is enough for
 * every size of both formats.
 *
 * @param picture Required; square and not empty; borrowed for the call.
 * @param format The file to write.
 * @param sink Required, writable; receives the file from where it is, and is
 * neither flushed nor closed.
 * @return #TB_BITMAP_OK; #TB_BITMAP_INVALID for a picture that is not square or has
 * no pixels, with nothing written; #TB_BITMAP_OUTPUT_FAILED when `sink` refused a
 * write, which may have written a part.
 * @par Threading Thread-safe for a picture and a stream no other thread changes.
 */
TB_API tb_bitmap_result tb_icon_write(const tb_bitmap *picture, tb_icon_format format,
                                      tb_stream *sink);

#endif
