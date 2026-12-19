/* Private to the platform adapters, and shared by them: the text and the
 * arithmetic of badger/system.h that need nothing from a system. Each system
 * names its processes in bytes of its own and counts time in units of its
 * own; what the engine gives is UTF-8 and nanoseconds. Standard C, so it is
 * tested on every platform. */
#ifndef TB_PLATFORM_SYSTEM_TEXT_H
#define TB_PLATFORM_SYSTEM_TEXT_H

#include <stddef.h>
#include <stdint.h>

/* How many numbers a version has here: major, minor and patch. */
#define TB_NATIVE_SYSTEM_VERSION_NUMBERS ((size_t)3)

/* Copies up to `length` bytes at `bytes`, stopping before a NUL among them,
 * into `destination`, of `capacity` bytes, as UTF-8 text, and terminates it.
 * A byte that is not part of a well-formed UTF-8 character, and a control
 * character, is written as '?': a system's name for a process is bytes, and
 * need not be text. Text that does not fit is cut at the last character
 * that does, never inside one. Returns the bytes written, without the
 * terminator. `destination` is required non-null and `capacity` at least
 * one; `bytes` is required non-null unless `length` is 0. */
size_t tb_native_system_copy_text(char *destination, size_t capacity, const char *bytes,
                                  size_t length);

/* `value` times `numerator` over `denominator`, rounded down, with no
 * overflow on the way: UINT64_MAX when the answer itself is too large.
 * `denominator` is not zero, and its product with `numerator` fits 64 bits,
 * which holds for every pair of units an adapter converts between. */
uint64_t tb_native_system_scale(uint64_t value, uint64_t numerator, uint64_t denominator);

/* Reads the numbers that a version begins with, as "6.8.0-45-generic" begins
 * with 6, 8 and 0: decimal numbers separated by dots, up to
 * TB_NATIVE_SYSTEM_VERSION_NUMBERS of them. A number the text does not have
 * is 0, and one too large for 32 bits is UINT32_MAX. `text` is
 * NUL-terminated; both pointers are required non-null. */
void tb_native_system_parse_version(const char *text,
                                    uint32_t numbers[TB_NATIVE_SYSTEM_VERSION_NUMBERS]);

/* Writes `count` numbers in decimal with dots between them, as "10.0.26100",
 * into `destination`, of `capacity` bytes, and terminates it. Numbers that
 * do not fit are left out whole, with the dot before them. Returns the
 * bytes written, without the terminator. `destination` is required non-null
 * and `capacity` at least one; `numbers` is required non-null unless `count`
 * is 0. */
size_t tb_native_system_format_numbers(char *destination, size_t capacity, const uint64_t *numbers,
                                       size_t count);

#endif
