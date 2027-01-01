/** @file naming.h
 * @brief The names a project is known by, made sane from a display name:
 * its binary and directory, its reverse-DNS identifier and its module path
 * (decision 0010, `docs/badger-new.md`).
 *
 * A project's display name is free text, such as "Weather Report". From it
 * these are derived, each safe on every platform:
 *
 * | Name | From "Weather Report" | Rules |
 * | --- | --- | --- |
 * | Binary, and directory | `Weather-Report` | ASCII letters keeping their case, digits and single
 * hyphens; begins with a letter; no hyphen at the end; at most #TB_NAME_BINARY_LIMIT bytes; not a
 * Windows device name or a name badger reserves | | Identifier |
 * `io.github.michaellong.weather-report` | Reverse DNS, all lowercase: two or more labels of
 * letters, digits and hyphens | | Module path | `github.com/michaellong/weather-report` | Go's
 * rules for a fetchable path, all lowercase |
 *
 * **Deriving a binary** folds accented Latin letters to plain ones, makes
 * spaces, underscores and every other character a hyphen, collapses runs of
 * hyphens, drops hyphens at either end, and keeps case. A binary given
 * explicitly is checked, never rewritten.
 *
 * **Reserved names** are compared without regard to case, since Windows and
 * macOS treat two names that differ only by case as one: the Windows device
 * names (`con`, `prn`, `aux`, `nul`, `com0` to `com9`, `lpt0` to `lpt9`), and
 * the names badger keeps for itself (`badger`, `test`, `example`), as Go
 * keeps `test` and `example`.
 *
 * @par Threading
 * Thread-safe: every function is pure.
 */
#ifndef TB_NAMING_H
#define TB_NAMING_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief The longest binary name, in bytes, as crates.io limits a crate's. */
#define TB_NAME_BINARY_LIMIT 64

/** @brief Bytes a buffer needs for any name these functions write, its
 * terminator included. */
#define TB_NAME_CAPACITY 256

/** @brief What is wrong with a name, or that nothing is. */
typedef enum tb_name_result
{
    TB_NAME_OK,                  /**< It follows the rules. */
    TB_NAME_EMPTY,               /**< There is nothing, or nothing usable, in it. */
    TB_NAME_INVALID_CHARACTER,   /**< It holds a character its rules do not allow. */
    TB_NAME_NOT_LETTER_FIRST,    /**< It does not begin with a letter. */
    TB_NAME_HYPHEN_AT_END,       /**< It ends with a hyphen. */
    TB_NAME_DOUBLE_HYPHEN,       /**< It holds two hyphens together. */
    TB_NAME_TOO_LONG,            /**< It is longer than its limit. */
    TB_NAME_RESERVED_BY_WINDOWS, /**< It is a Windows device name. */
    TB_NAME_RESERVED_BY_BADGER,  /**< It is a name badger keeps for itself. */
    TB_NAME_NOT_REVERSE_DNS,     /**< An identifier without two labels, or with an empty one. */
    TB_NAME_NOT_FETCHABLE,       /**< A module path whose first element has no dot. */
    TB_NAME_BAD_ELEMENT, /**< A module path with an empty element, or one that begins or ends with a
                            dot. */
    TB_NAME_NOT_LOWERCASE, /**< An identifier or module path with an uppercase letter. */
    TB_NAME_NO_ROOM        /**< The buffer is too small. */
} tb_name_result;

/**
 * @brief Check a binary name: the program's file name, without `.exe`, and
 * the project's directory.
 * @param name Terminated; required.
 * @return OK, or the first rule it breaks, the rules tried in this order: EMPTY; then, reading
 * the name from its start, INVALID_CHARACTER or DOUBLE_HYPHEN, whichever comes first in it; then
 * NOT_LETTER_FIRST, HYPHEN_AT_END, TOO_LONG, RESERVED_BY_WINDOWS and RESERVED_BY_BADGER. So the
 * first is by the order of the rules, not of the name: `1a--b` is DOUBLE_HYPHEN, not
 * NOT_LETTER_FIRST.
 */
TB_API tb_name_result tb_name_check_binary(const char *name);

/**
 * @brief Derive a binary name from a display name: "Weather Report" gives
 * `Weather-Report`, "  Café   Ünïcode  " gives `Cafe-Unicode`.
 *
 * A result longer than #TB_NAME_BINARY_LIMIT is cut there, at the end of a
 * whole character.
 *
 * @param display The display name, UTF-8, terminated; required.
 * @param buffer Receives the name, terminated; required.
 * @param capacity Bytes of `buffer`; #TB_NAME_CAPACITY is enough.
 * @return OK with the name written; or what is wrong with the result, which
 * is still written when it fits: EMPTY, NOT_LETTER_FIRST, or a RESERVED one;
 * or NO_ROOM.
 */
TB_API tb_name_result tb_name_binary_from(const char *display, char *buffer, size_t capacity);

/**
 * @brief Derive a binary name from any display name whatever, by one rule that anyone
 * can work out: what tb_name_binary_from() makes, where that follows the rules of a
 * binary; and otherwise a word before it, and a hyphen.
 *
 * | Display name | For an `app` | Because |
 * | --- | --- | --- |
 * | "Star Road" | `Star-Road` | It follows the rules |
 * | "2048", "3D Viewer" | `App-2048`, `App-3D-Viewer` | A binary begins with a letter |
 * | "con", "Test" | `App-con`, `App-Test` | Windows, or badger, keeps the name |
 * | "日本" | `App-` and eight hexadecimal digits | None of it is a Latin
 * letter or a digit |
 *
 * The digits are the 32-bit FNV-1a hash of the display name's bytes, so that the same
 * name always gives the same binary, and two names two. A result longer than
 * #TB_NAME_BINARY_LIMIT is cut there.
 *
 * This is the productivity layer; tb_name_binary_from(), under it, says which rule a name
 * breaks.
 *
 * @param display The display name, terminated; required. It may be empty, and need not be
 * UTF-8.
 * @param type What the name is of, such as a project's type, `app`: the word, its first
 * letter made a capital, put before a name that cannot stand alone. A binary's name itself,
 * of 32 bytes at most; required.
 * @param buffer Receives the name, terminated; required.
 * @param capacity Bytes of `buffer`; #TB_NAME_CAPACITY is enough.
 * @return Whether it was written: false only when `buffer` is too small. What is written
 * always passes tb_name_check_binary().
 */
TB_API bool tb_name_binary_for(const char *display, const char *type, char *buffer,
                               size_t capacity);

/**
 * @brief Derive a display name from a directory's name: `weather` gives
 * "Weather", `weather_report` and `weather-report` give "Weather Report".
 * @param directory The directory's last component, UTF-8, terminated; required.
 * @param buffer Receives the name, terminated; required.
 * @param capacity Bytes of `buffer`.
 * @return Whether it was written: false when nothing usable remains or it does not fit.
 */
TB_API bool tb_name_display_from_directory(const char *directory, char *buffer, size_t capacity);

/**
 * @brief Derive a handle, for an identifier or a module path, from a
 * publisher's name: "Michael Long" gives `michaellong`; letters folded and
 * lowercased, digits and hyphens kept, everything else dropped.
 * @param publisher UTF-8, terminated; required.
 * @param buffer Receives the handle, terminated; required.
 * @param capacity Bytes of `buffer`.
 * @return OK; EMPTY when nothing usable remains; or NO_ROOM.
 */
TB_API tb_name_result tb_name_handle_from(const char *publisher, char *buffer, size_t capacity);

/**
 * @brief Make an identifier, `io.github.<handle>.<binary, lowercase>`.
 * @param handle A handle, as tb_name_handle_from() makes; required.
 * @param binary A binary name; required.
 * @param buffer Receives it, terminated; required. @param capacity Bytes of `buffer`.
 * @return OK, NO_ROOM, or what tb_name_check_identifier() says of it.
 */
TB_API tb_name_result tb_name_identifier(const char *handle, const char *binary, char *buffer,
                                         size_t capacity);

/**
 * @brief Make a module path, `github.com/<handle>/<binary, lowercase>`.
 * @param handle Required. @param binary Required.
 * @param buffer Receives it, terminated; required. @param capacity Bytes of `buffer`.
 * @return OK, NO_ROOM, or what tb_name_check_module() says of it.
 */
TB_API tb_name_result tb_name_module(const char *handle, const char *binary, char *buffer,
                                     size_t capacity);

/**
 * @brief Make the project's Ruby namespace, the constant every class of it
 * lives under (decision 0011), from its binary name: each part between
 * hyphens begins with a capital, and the hyphens go. `Weather-Report` gives
 * `WeatherReport`, and `my-tool` gives `MyTool`.
 * @param binary A binary name that follows tb_name_check_binary()'s rules;
 * required.
 * @param buffer Receives the constant, terminated; required.
 * @param capacity Bytes of `buffer`.
 * @return OK, NO_ROOM, or the rule `binary` breaks.
 */
TB_API tb_name_result tb_name_namespace(const char *binary, char *buffer, size_t capacity);

/**
 * @brief Check an identifier: reverse DNS, all lowercase, two or more labels
 * of letters, digits and hyphens, none empty.
 * @param identifier Terminated; required.
 * @return OK, or the first rule it breaks: EMPTY, NOT_REVERSE_DNS, NOT_LOWERCASE or
 * INVALID_CHARACTER.
 */
TB_API tb_name_result tb_name_check_identifier(const char *identifier);

/**
 * @brief Check a module path, by Go's rules for a fetchable path, all
 * lowercase: elements separated by `/`, of letters, digits and `-` `.` `_`
 * `~`, none empty or beginning or ending with a dot, the first with a dot,
 * and none a Windows device name. Unlike Go's, it never needs a `/vN`
 * suffix.
 * @param module Terminated; required.
 * @return OK, or the first rule it breaks: EMPTY, BAD_ELEMENT, NOT_LOWERCASE, INVALID_CHARACTER,
 * NOT_FETCHABLE or RESERVED_BY_WINDOWS.
 */
TB_API tb_name_result tb_name_check_module(const char *module);

/**
 * @brief Say what a result means, for a message: "must start with a letter".
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for a value that is no result.
 * Never NULL.
 */
TB_API const char *tb_name_result_name(tb_name_result result);

#endif
