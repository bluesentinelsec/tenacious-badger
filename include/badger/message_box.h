/** @file message_box.h
 * @brief A message in the operating system's own box, with one button: what a
 * program can still show when it has no window.
 *
 * A game that is started from a desktop and cannot start has no console for
 * its error, and perhaps no graphics API to draw one with. This needs neither
 * a window system, a window nor a renderer.
 *
 * It has two layers. The **primitive** is tb_message_box_show(): it shows what
 * it is given and waits. The **productivity layer** is
 * tb_message_box_tell_failure(), which shows a failure only where nothing
 * else the program writes can be read; the application runner
 * (badger/app.h) and tb_host_play() call it, and each can be told not to.
 *
 * The box is `MessageBoxW` on Windows, the system's notification alert on
 * macOS, and on Linux, which has none of its own, the desktop's dialog
 * program: `kdialog` or `zenity`. It is for the few moments the engine cannot
 * draw. A program that runs asks with a dialog of its GUI
 * (badger/gui.h), or tb_window_confirm() where only the system's will do.
 *
 * See docs/platforms.md.
 */
#ifndef TB_MESSAGE_BOX_H
#define TB_MESSAGE_BOX_H

#include "badger/api.h"

#include <stdbool.h>

/** @brief What a message is, which its icon and its sound say. */
typedef enum tb_message_box_kind
{
    TB_MESSAGE_BOX_INFORMATION, /**< Something to know. */
    TB_MESSAGE_BOX_WARNING,     /**< Something that may go wrong. */
    TB_MESSAGE_BOX_ERROR        /**< Something that did. */
} tb_message_box_kind;

/** @brief What to show. */
typedef struct tb_message_box_desc
{
    tb_message_box_kind kind; /**< Its icon. */
    const char *title;        /**< UTF-8, one line: the program's name. Required. */
    const char *message;      /**< UTF-8; lines are parted by "\n". Required. */
} tb_message_box_desc;

/** @brief How showing a box ended. */
typedef enum tb_message_box_result
{
    TB_MESSAGE_BOX_SHOWN,       /**< It was shown, and its user closed it. */
    TB_MESSAGE_BOX_UNAVAILABLE, /**< Nobody is there to see one, or nothing to show it with. */
    TB_MESSAGE_BOX_FAILED       /**< The system refused. */
} tb_message_box_result;

/** @brief Bytes of an error's message, its NUL included. */
#define TB_MESSAGE_BOX_ERROR_CAPACITY 256

/** @brief Why a box was not shown. */
typedef struct tb_message_box_error
{
    tb_message_box_result result; /**< As the function returned. */
    /** What went wrong, in UTF-8: "no kdialog or zenity to show it with"; ""
     * when it was shown. */
    char message[TB_MESSAGE_BOX_ERROR_CAPACITY];
} tb_message_box_error;

/** @brief An error before a call. */
#define TB_MESSAGE_BOX_ERROR_INIT {TB_MESSAGE_BOX_SHOWN, {0}}

/**
 * @brief Show a message in the system's own box, and wait until its user
 * closes it.
 *
 * A primitive: it decides nothing, and may be called with nothing else set
 * up. The thread that calls it stands still meanwhile: a window of that
 * thread's does not answer, so a program that has one closes it first.
 * tb_message_box_tell_failure() is the productivity layer over it.
 *
 * @param desc Required, with its title and message; borrowed for the call.
 * @param[out] error Optional; why it was not shown.
 * @return #TB_MESSAGE_BOX_SHOWN once it was closed;
 * #TB_MESSAGE_BOX_UNAVAILABLE at once for a service, a session with no
 * display, or a Linux desktop with no dialog program;
 * #TB_MESSAGE_BOX_FAILED at once when the system refused.
 * @par Threading Thread-safe: each call shows a box of its own.
 */
TB_API tb_message_box_result tb_message_box_show(const tb_message_box_desc *desc,
                                                 tb_message_box_error *error);

/**
 * @brief Tell a user that a program failed, where nothing else can: with an
 * error's box, when both of its standard streams are discarded
 * (tb_process_is_discarded()), as those of a program started from a desktop
 * are.
 *
 * With a terminal, a pipe or a file to read, it shows nothing and returns at
 * once, so that a test, a script or a service is never held by a box nobody
 * closes. The productivity layer over tb_message_box_show(), which shows one
 * wherever it is called.
 *
 * @param program The program's name, UTF-8: the box's title. Required.
 * @param message What failed, why, and what to do. Required.
 * @return Whether a box was shown.
 * @par Threading Thread-safe; it waits as tb_message_box_show() does.
 */
TB_API bool tb_message_box_tell_failure(const char *program, const char *message);

#endif
