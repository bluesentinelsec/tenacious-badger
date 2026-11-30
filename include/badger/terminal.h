/** @file terminal.h
 * @brief Terminals: the console a command-line program runs in, read as
 * decoded keys, text, pastes, mouse reports, resizes and focus changes, and
 * written as UTF-8 with VT sequences.
 *
 * A terminal is opened on the process's standard input and standard output,
 * when both are terminals: a Windows console, Windows Terminal, macOS
 * Terminal, or any terminal emulator on Linux. A program whose input is a
 * pipe or a file asks first with tb_terminal_stream_is_terminal(), and reads
 * plain lines instead.
 *
 * @code
 * tb_terminal *terminal = NULL;
 * tb_terminal_error error = TB_TERMINAL_ERROR_INIT;
 *
 * if (tb_terminal_open(NULL, &terminal, &error) != TB_TERMINAL_OK ||
 *     tb_terminal_enter_raw(terminal, &error) != TB_TERMINAL_OK)
 * {
 *     report(error.message);
 * }
 * tb_terminal_event event = {0};
 * while (tb_terminal_read(terminal, TB_TERMINAL_WAIT_FOREVER, &event, &error) ==
 *        TB_TERMINAL_OK)
 * {
 *     if (event.type == TB_TERMINAL_EVENT_KEY && event.key == TB_TERMINAL_KEY_ESCAPE)
 *     {
 *         break;
 *     }
 *     ...
 * }
 * tb_terminal_close(terminal);
 * @endcode
 *
 * **Cooked and raw.** A terminal opens cooked, as the system left it: the
 * system edits a line and echoes it, and Ctrl+C interrupts the program. In
 * raw mode every key comes to the program at once, nothing is echoed, Ctrl+C
 * is a key like any other, and output is written as it is: a line ends in
 * "\r\n", since "\n" alone only moves down. The mode the terminal had is put
 * back by tb_terminal_leave_raw() and tb_terminal_close(), and also when the
 * process exits without them, through `exit` or a return from `main`, and,
 * where the system lets a handler run, when it is ended: by SIGTERM,
 * SIGHUP, SIGINT, SIGQUIT or a crash signal on Linux and macOS, by abort()
 * everywhere, and by the console being closed or the user logging off on
 * Windows. A crash on Windows, which the crash handler owns, does not put
 * the mode back.
 *
 * **Events.** The bytes a terminal sends are decoded by one decoder, the
 * same on every platform: UTF-8 text, control keys, the VT sequences of
 * cursor and function keys with their modifiers (xterm's, the Linux
 * console's, and the `CSI u` form), bracketed paste, SGR mouse reports and
 * focus reports. Windows reads its console's input records, and gives the
 * decoder the characters of its keys, enabling VT input where the console
 * has it; its resize, focus and mouse records become events directly.
 * Escape alone and the start of a sequence share a byte: an Escape followed
 * by nothing for #TB_TERMINAL_ESCAPE_DELAY_NANOSECONDS is the Escape key.
 *
 * **Output.** tb_terminal_write() writes UTF-8 as it is, VT sequences
 * included, with nothing buffered. On Windows the console's VT processing is
 * enabled while the terminal is open, and the text goes to the console as
 * UTF-16, so it shows whatever the console's code page. A program that
 * writes much builds its output first and writes it once.
 *
 * **Virtual terminals.** tb_terminal_open_virtual() makes a terminal with no
 * system behind it: its input is what tb_terminal_feed() gives it, its output
 * is kept for tb_terminal_output(), and its size is set by the caller. It
 * decodes as a real terminal does, so a program's terminal code is tested
 * byte for byte, and recorded input is played back through it.
 *
 * @par Threading
 * Externally synchronized: the caller serializes every call that names the
 * same terminal. A process opens one terminal of the system at a time;
 * virtual terminals are independent. tb_terminal_stream_is_terminal() is
 * thread-safe.
 */
#ifndef TB_TERMINAL_H
#define TB_TERMINAL_H

#include "badger/allocator.h"
#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief A terminal. Opened by tb_terminal_open() or
 * tb_terminal_open_virtual(); owned by the caller; closed by
 * tb_terminal_close(). */
typedef struct tb_terminal tb_terminal;

/** @brief What a terminal function came to. */
typedef enum tb_terminal_result
{
    TB_TERMINAL_OK,          /**< Done. */
    TB_TERMINAL_UNAVAILABLE, /**< There is no terminal: a stream is a pipe, a file, or none.
                                A capability, not a fault. */
    TB_TERMINAL_TIMEOUT,     /**< Nothing came before the time given. */
    TB_TERMINAL_CLOSED,      /**< The input has ended: the terminal hung up, or a virtual
                                terminal's input was ended. */
    TB_TERMINAL_SYSTEM_ERROR /**< The system refused; the message says how. */
} tb_terminal_result;

/** @brief Bytes of an error's message, its NUL included. */
#define TB_TERMINAL_MESSAGE_CAPACITY 256

/** @brief Why a terminal function did not succeed. */
typedef struct tb_terminal_error
{
    tb_terminal_result result; /**< As the function returned. */
    /** What went wrong, in UTF-8: "standard input is not a terminal". */
    char message[TB_TERMINAL_MESSAGE_CAPACITY];
} tb_terminal_error;

/** @brief An error before a call. */
#define TB_TERMINAL_ERROR_INIT {TB_TERMINAL_OK, {0}}

/** @brief A standard stream of the process. */
typedef enum tb_terminal_stream
{
    TB_TERMINAL_STANDARD_INPUT,  /**< Standard input. */
    TB_TERMINAL_STANDARD_OUTPUT, /**< Standard output. */
    TB_TERMINAL_STANDARD_ERROR   /**< Standard error. */
} tb_terminal_stream;

/** @brief As a timeout of tb_terminal_read(): wait until something comes. */
#define TB_TERMINAL_WAIT_FOREVER UINT64_MAX

/** @brief How long an Escape waits for the rest of a sequence before it is
 * the Escape key: 50 milliseconds, as most terminal libraries wait. */
#define TB_TERMINAL_ESCAPE_DELAY_NANOSECONDS ((uint64_t)50000000)

/** @brief How to open a terminal. Zero-initialize with
 * #TB_TERMINAL_OPTIONS_INIT; every member's zero is a sound choice. */
typedef struct tb_terminal_options
{
    /** Where the terminal gets its memory; NULL for the heap. Copied. */
    const tb_allocator *allocator;
    /** In raw mode, report the mouse's buttons, wheel and motion while a
     * button is held, as #TB_TERMINAL_EVENT_MOUSE. The terminal then keeps
     * the mouse from selecting text. */
    bool mouse;
    /** In raw mode, give pasted text as one #TB_TERMINAL_EVENT_PASTE rather
     * than as keys, where the terminal supports bracketed paste. */
    bool bracketed_paste;
    /** In raw mode, report the terminal gaining and losing focus, as
     * #TB_TERMINAL_EVENT_FOCUS, where the terminal supports it. */
    bool focus;
} tb_terminal_options;

/** @brief Options before they are set: no mouse, paste or focus reports. */
#define TB_TERMINAL_OPTIONS_INIT {NULL, false, false, false}

/** @brief How to make a virtual terminal. */
typedef struct tb_terminal_virtual_options
{
    tb_terminal_options terminal; /**< As for tb_terminal_open(). */
    uint32_t columns;             /**< Its width in cells; at least 1. */
    uint32_t rows;                /**< Its height in cells; at least 1. */
} tb_terminal_virtual_options;

/** @brief A size, in character cells. */
typedef struct tb_terminal_size
{
    uint32_t columns; /**< Cells across. */
    uint32_t rows;    /**< Cells down. */
} tb_terminal_size;

/** @brief What happened at a terminal. */
typedef enum tb_terminal_event_type
{
    /** A key was pressed: a character, which may carry text, or a named key. */
    TB_TERMINAL_EVENT_KEY,
    /** Text was pasted, where bracketed paste is on: the event's `paste`. */
    TB_TERMINAL_EVENT_PASTE,
    TB_TERMINAL_EVENT_MOUSE,  /**< A mouse button, the wheel, or the mouse moved. */
    TB_TERMINAL_EVENT_RESIZE, /**< The terminal's size changed; the event has the new one. */
    TB_TERMINAL_EVENT_FOCUS   /**< The terminal gained or lost focus. */
} tb_terminal_event_type;

/** @brief Which key, for #TB_TERMINAL_EVENT_KEY. */
typedef enum tb_terminal_key
{
    /** A character: the event's `scalar`, with Ctrl+A as 'a' and
     * #TB_TERMINAL_MODIFIER_CONTROL. */
    TB_TERMINAL_KEY_CHARACTER,
    TB_TERMINAL_KEY_ENTER,     /**< Enter or Return: a carriage return or a line feed. */
    TB_TERMINAL_KEY_TAB,       /**< Tab; Shift+Tab has #TB_TERMINAL_MODIFIER_SHIFT. */
    TB_TERMINAL_KEY_BACKSPACE, /**< Backspace, which terminals send as DEL or Ctrl+H. */
    TB_TERMINAL_KEY_ESCAPE,    /**< Escape. */
    TB_TERMINAL_KEY_UP,        /**< The up arrow. */
    TB_TERMINAL_KEY_DOWN,      /**< The down arrow. */
    TB_TERMINAL_KEY_LEFT,      /**< The left arrow. */
    TB_TERMINAL_KEY_RIGHT,     /**< The right arrow. */
    TB_TERMINAL_KEY_HOME,      /**< Home. */
    TB_TERMINAL_KEY_END,       /**< End. */
    TB_TERMINAL_KEY_PAGE_UP,   /**< Page Up. */
    TB_TERMINAL_KEY_PAGE_DOWN, /**< Page Down. */
    TB_TERMINAL_KEY_INSERT,    /**< Insert. */
    TB_TERMINAL_KEY_DELETE,    /**< Delete, forward. */
    TB_TERMINAL_KEY_F1,        /**< F1; F2 to F12 follow in order. */
    TB_TERMINAL_KEY_F2,        /**< F2. */
    TB_TERMINAL_KEY_F3,        /**< F3. */
    TB_TERMINAL_KEY_F4,        /**< F4. */
    TB_TERMINAL_KEY_F5,        /**< F5. */
    TB_TERMINAL_KEY_F6,        /**< F6. */
    TB_TERMINAL_KEY_F7,        /**< F7. */
    TB_TERMINAL_KEY_F8,        /**< F8. */
    TB_TERMINAL_KEY_F9,        /**< F9. */
    TB_TERMINAL_KEY_F10,       /**< F10. */
    TB_TERMINAL_KEY_F11,       /**< F11. */
    TB_TERMINAL_KEY_F12        /**< F12. */
} tb_terminal_key;

/** @brief Modifier keys held, as bits of an event's `modifiers`. A terminal
 * reports Shift only with keys that have no character of their own: Shift+A
 * is 'A'. */
typedef enum tb_terminal_modifier
{
    TB_TERMINAL_MODIFIER_SHIFT = 1u << 0,  /**< Shift. */
    TB_TERMINAL_MODIFIER_ALT = 1u << 1,    /**< Alt, or Option on a Mac set to send Escape. */
    TB_TERMINAL_MODIFIER_CONTROL = 1u << 2 /**< Control. */
} tb_terminal_modifier;

/** @brief A mouse button, for #TB_TERMINAL_EVENT_MOUSE. */
typedef enum tb_terminal_mouse_button
{
    TB_TERMINAL_MOUSE_NONE,      /**< None: the mouse moved with no button held. */
    TB_TERMINAL_MOUSE_LEFT,      /**< The left button. */
    TB_TERMINAL_MOUSE_MIDDLE,    /**< The middle button, or the wheel pressed. */
    TB_TERMINAL_MOUSE_RIGHT,     /**< The right button. */
    TB_TERMINAL_MOUSE_WHEEL_UP,  /**< The wheel turned away from the user: scroll up. */
    TB_TERMINAL_MOUSE_WHEEL_DOWN /**< The wheel turned toward the user: scroll down. */
} tb_terminal_mouse_button;

/** @brief What a mouse did, for #TB_TERMINAL_EVENT_MOUSE. */
typedef enum tb_terminal_mouse_action
{
    TB_TERMINAL_MOUSE_PRESS,   /**< The button went down, or the wheel turned a notch. */
    TB_TERMINAL_MOUSE_RELEASE, /**< The button came up. */
    TB_TERMINAL_MOUSE_MOVE     /**< The mouse moved, with the button held or none. */
} tb_terminal_mouse_action;

/** @brief An event, from tb_terminal_read(). Members that do not belong to
 * its type are zero. */
typedef struct tb_terminal_event
{
    tb_terminal_event_type type;
    tb_terminal_key key; /**< For keys: which. */
    /** For keys and the mouse: the #tb_terminal_modifier bits held. */
    uint32_t modifiers;
    /** For #TB_TERMINAL_KEY_CHARACTER: the Unicode scalar, lowercase for a
     * letter with Control. U+FFFD stands for bytes that are not UTF-8. */
    uint32_t scalar;
    /** For #TB_TERMINAL_KEY_CHARACTER: the scalar in UTF-8, terminated:
     * what the key types, when `modifiers` holds neither Control nor Alt. */
    char text[5];
    tb_terminal_mouse_button button; /**< For the mouse: which button. */
    tb_terminal_mouse_action action; /**< For the mouse: what it did. */
    uint32_t column;                 /**< For the mouse: the cell, from 0 at the left. */
    uint32_t row;                    /**< For the mouse: the cell, from 0 at the top. */
    tb_terminal_size size;           /**< For a resize: the terminal's new size. */
    bool focused;                    /**< For focus: whether the terminal has it now. */
    /** For a paste: the text, UTF-8 as the terminal sent it, with each line
     * ending as "\n". Owned by the terminal; valid until its next read or
     * its close. Not terminated. */
    const char *paste;
    size_t paste_length; /**< For a paste: bytes of `paste`. */
} tb_terminal_event;

/**
 * @brief Whether a standard stream of the process is a terminal.
 * @param stream Which.
 * @return true for a terminal or a console; false for a pipe, a file, a
 * device that is not a terminal, or a stream the process does not have.
 * @par Threading Thread-safe.
 */
TB_API bool tb_terminal_stream_is_terminal(tb_terminal_stream stream);

/**
 * @brief Open the terminal of the process's standard input and output.
 *
 * The terminal is left cooked. On Windows the console's output gets VT
 * processing, which is put back on close.
 *
 * @param options NULL for #TB_TERMINAL_OPTIONS_INIT. Copied.
 * @param[out] terminal Required; the terminal on success, NULL otherwise.
 * @param[out] error Optional; says why on failure.
 * @return TB_TERMINAL_OK; TB_TERMINAL_UNAVAILABLE when standard input or
 * standard output is not a terminal; TB_TERMINAL_SYSTEM_ERROR when the
 * process has a terminal of the system open already, or the system refused.
 * @par Threading Externally synchronized: one thread opens and closes the
 * process's terminal.
 */
TB_API tb_terminal_result tb_terminal_open(const tb_terminal_options *options,
                                           tb_terminal **terminal, tb_terminal_error *error);

/**
 * @brief Make a virtual terminal: input from tb_terminal_feed(), output kept
 * for tb_terminal_output(), and a size the caller sets.
 * @param options Required; its size at least 1 by 1.
 * @param[out] terminal Required; the terminal.
 * @par Threading Thread-safe; each call makes its own terminal.
 */
TB_API void tb_terminal_open_virtual(const tb_terminal_virtual_options *options,
                                     tb_terminal **terminal);

/**
 * @brief Close a terminal: leave raw mode if it is in it, give back what
 * opening changed, and release it.
 * @param terminal NULL is accepted and does nothing.
 */
TB_API void tb_terminal_close(tb_terminal *terminal);

/**
 * @brief Whether a terminal is virtual.
 * @param terminal Required.
 * @return true for one from tb_terminal_open_virtual().
 */
TB_API bool tb_terminal_is_virtual(const tb_terminal *terminal);

/**
 * @brief Put a terminal in raw mode, and turn on the reports its options ask
 * for.
 *
 * Raw mode is described in the file's comment. The mode it replaces is kept,
 * and put back by tb_terminal_leave_raw(), by tb_terminal_close(), and when
 * the process ends as the file's comment says. Entering raw mode twice does
 * nothing the second time.
 *
 * @param terminal Required.
 * @param[out] error Optional; says why on failure.
 * @return TB_TERMINAL_OK, or TB_TERMINAL_SYSTEM_ERROR with the terminal left
 * as it was.
 */
TB_API tb_terminal_result tb_terminal_enter_raw(tb_terminal *terminal, tb_terminal_error *error);

/**
 * @brief Put back the mode a terminal had before tb_terminal_enter_raw(), and
 * turn off the reports it turned on. Does nothing for a terminal that is not
 * raw.
 * @param terminal Required.
 */
TB_API void tb_terminal_leave_raw(tb_terminal *terminal);

/**
 * @brief Whether a terminal is in raw mode.
 * @param terminal Required.
 */
TB_API bool tb_terminal_is_raw(const tb_terminal *terminal);

/**
 * @brief A terminal's size now.
 * @param terminal Required.
 * @param[out] size Required; the size, or 80 by 24 when the system does not
 * say, as a serial line does not.
 */
TB_API void tb_terminal_size_of(tb_terminal *terminal, tb_terminal_size *size);

/**
 * @brief Read the next event, waiting up to a time for one.
 *
 * Bytes that start a sequence and stop are held for
 * #TB_TERMINAL_ESCAPE_DELAY_NANOSECONDS, and then given as keys, so a wait of
 * 0 may give an Escape only on a later call. A virtual terminal never waits:
 * what was fed has come, a sequence cut short is keys at once, and with
 * nothing left the read times out whatever the time given.
 *
 * @param terminal Required.
 * @param nanoseconds How long to wait: 0 to take only what has come, or
 * #TB_TERMINAL_WAIT_FOREVER.
 * @param[out] event Required; the event on TB_TERMINAL_OK, zeroed otherwise.
 * @param[out] error Optional; says why on TB_TERMINAL_SYSTEM_ERROR.
 * @return TB_TERMINAL_OK with an event; TB_TERMINAL_TIMEOUT when none came in
 * time; TB_TERMINAL_CLOSED when the input has ended and every event before
 * its end has been read; TB_TERMINAL_SYSTEM_ERROR.
 */
TB_API tb_terminal_result tb_terminal_read(tb_terminal *terminal, uint64_t nanoseconds,
                                           tb_terminal_event *event, tb_terminal_error *error);

/**
 * @brief Write bytes to a terminal, at once: UTF-8 text and VT sequences.
 * @param terminal Required.
 * @param bytes Required unless `length` is 0. A character may be split
 * across calls.
 * @param length Bytes to write.
 * @param[out] error Optional; says why on failure.
 * @return TB_TERMINAL_OK when every byte was written; TB_TERMINAL_CLOSED when
 * the terminal is gone; TB_TERMINAL_SYSTEM_ERROR.
 */
TB_API tb_terminal_result tb_terminal_write(tb_terminal *terminal, const void *bytes, size_t length,
                                            tb_terminal_error *error);

/**
 * @brief Give a virtual terminal input, as a terminal would send it. Events
 * are decoded from it as tb_terminal_read() asks for them.
 * @param terminal Required; virtual, with its input not ended.
 * @param bytes Required unless `length` is 0.
 * @param length Bytes.
 */
TB_API void tb_terminal_feed(tb_terminal *terminal, const void *bytes, size_t length);

/**
 * @brief End a virtual terminal's input. Once what was fed is read,
 * tb_terminal_read() returns TB_TERMINAL_CLOSED.
 * @param terminal Required; virtual.
 */
TB_API void tb_terminal_end_input(tb_terminal *terminal);

/**
 * @brief Set a virtual terminal's size, and queue a resize event for it when
 * it changed.
 * @param terminal Required; virtual.
 * @param size Required; at least 1 by 1.
 */
TB_API void tb_terminal_resize_virtual(tb_terminal *terminal, const tb_terminal_size *size);

/**
 * @brief What has been written to a virtual terminal since it was made, or
 * since tb_terminal_clear_output().
 * @param terminal Required; virtual.
 * @param[out] length Required; bytes of the output.
 * @return The output, owned by the terminal and valid until it is next
 * written, cleared or closed; not terminated. NULL when it is empty.
 */
TB_API const char *tb_terminal_output(const tb_terminal *terminal, size_t *length);

/**
 * @brief Forget what has been written to a virtual terminal.
 * @param terminal Required; virtual.
 */
TB_API void tb_terminal_clear_output(tb_terminal *terminal);

/** @brief Name a result, for a log: "timeout".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_terminal_result_name(tb_terminal_result result);

/** @brief Name a key, for a log or a binding: "page_up", "f5", "character".
 * @param key Any value; one that is no key is named "unknown key".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_terminal_key_name(tb_terminal_key key);

#endif
