/** @file text_builder.h
 * @brief A text builder: an owned string that grows as text is appended to it.
 *
 * A tb_text (text.h) never changes. A builder is the string that does: a
 * length, a capacity, and bytes of its own from an allocator, to which text
 * is appended, formatted, and replaced in place. A text of what it holds is
 * taken at any time, and the builder is finished into a text or a C string
 * that the caller owns.
 *
 * @code
 * tb_text_builder line = {0};
 *
 * tb_text_builder_append(&line, TB_TEXT("loaded "));
 * tb_text_builder_append_format(&line, "%zu of %zu", loaded, total);
 * tb_text_builder_append(&line, TB_TEXT(" assets"));
 * log_line(tb_text_builder_cstr(&line)); // borrowed, terminated
 * tb_text_builder_release(&line);
 * @endcode
 *
 * **The zero value is an empty builder on the engine's heap.**
 * `tb_text_builder line = {0};`, or #TB_TEXT_BUILDER_INIT, is ready to use.
 * tb_text_builder_init() gives one another allocator, such as an arena's.
 *
 * **Growth is geometric.** When an append does not fit, the capacity at least
 * doubles, so appending `n` bytes a few at a time costs O(n) copying and
 * O(log n) calls to the allocator. tb_text_builder_reserve() makes room in
 * advance, and nothing shrinks the capacity but finishing or releasing.
 *
 * **Ownership.** The builder owns its bytes, and releases them with
 * tb_text_builder_release(), or hands them to the caller with
 * tb_text_builder_finish() or tb_text_builder_finish_cstr(). A builder whose
 * allocator is an arena's may also be dropped with its arena. The texts and
 * C strings that tb_text_builder_text() and tb_text_builder_cstr() return
 * borrow the builder's bytes: they are valid until the builder is next
 * changed, finished, or released, since growing may move the bytes.
 *
 * **The bytes are always terminated.** One byte past the length is kept for a
 * zero byte, so tb_text_builder_cstr() costs nothing and the bytes are a C
 * string whenever the text holds no zero byte of its own.
 *
 * **Failing fast.** Every function that grows the builder ends the process
 * through the memory failure handler when the allocator cannot supply the
 * memory or the length overflows `size_t`, as everywhere in the engine,
 * except tb_text_builder_try_reserve(), which reports it instead.
 *
 * **Layers.** This is the productivity layer of building text. Its primitive
 * layer is text.h, whose functions each make one text of exactly its length
 * (tb_text_cat(), tb_text_join(), tb_text_replace()), and fmt.h's
 * tb_fmt_buffer() into a buffer of the caller's.
 *
 * @par Threading
 * Externally synchronized: a builder is used by one thread at a time, and
 * the borrowed texts it gives are read only while no thread changes it. Its
 * allocator is called from the thread that uses it.
 */
#ifndef TB_TEXT_BUILDER_H
#define TB_TEXT_BUILDER_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/text.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief A text that grows. Read the members freely; change them only through
 * the functions of this header.
 */
typedef struct tb_text_builder
{
    char *bytes;     /**< `length` bytes and a zero byte; NULL while nothing is allocated. */
    size_t length;   /**< Bytes of text held, not counting the zero byte. */
    size_t capacity; /**< Bytes of text that fit before growing, not counting the zero byte. */
    tb_allocator allocator; /**< Where the bytes come from; a zero function is the engine's heap. */
} tb_text_builder;

/** @brief An empty builder on the engine's heap, as an initializer. */
#define TB_TEXT_BUILDER_INIT {0}

/**
 * @brief Make an empty builder that takes its bytes from an allocator.
 * @param[out] builder Required non-null; overwritten, so it must hold no bytes.
 * @param allocator Where the bytes come from, or NULL for the heap. It is
 * copied; what its context points to must outlive the builder's bytes.
 */
TB_API void tb_text_builder_init(tb_text_builder *builder, const tb_allocator *allocator);

/**
 * @brief Release a builder's bytes and leave it empty, with the same allocator.
 * @param builder Required non-null. Every text and C string it gave is
 * stale afterwards. A builder that holds no bytes is left as it is.
 */
TB_API void tb_text_builder_release(tb_text_builder *builder);

/**
 * @brief Make room for at least `additional` more bytes, so that appending
 * them does not grow the builder.
 * @param builder Required non-null.
 * @param additional Bytes beyond the length.
 * @par Errors Exhaustion, or a capacity that overflows `size_t`, calls the
 * memory failure handler and ends the process; tb_text_builder_try_reserve()
 * reports it instead.
 */
TB_API void tb_text_builder_reserve(tb_text_builder *builder, size_t additional);

/**
 * @brief Make room for at least `additional` more bytes, or say why not.
 *
 * The form of tb_text_builder_reserve() for a caller that can do without:
 * one that reads input of a size it does not control, for example.
 *
 * @param builder Required non-null.
 * @param additional Bytes beyond the length.
 * @return true when the room is there; false when the capacity would overflow
 * `size_t` or the allocator refused, leaving the builder as it was.
 */
TB_API bool tb_text_builder_try_reserve(tb_text_builder *builder, size_t additional);

/**
 * @brief Append the bytes of a text.
 * @param builder Required non-null.
 * @param text The bytes to append; it may be a part of the builder's own
 * text, which is copied before the builder grows.
 * @par Errors Exhaustion ends the process, as for tb_text_builder_reserve().
 */
TB_API void tb_text_builder_append(tb_text_builder *builder, tb_text text);

/**
 * @brief Append one byte.
 * @param builder Required non-null.
 * @param byte The byte; a zero byte is appended as any other is.
 * @par Errors Exhaustion ends the process, as for tb_text_builder_reserve().
 */
TB_API void tb_text_builder_append_byte(tb_text_builder *builder, char byte);

/**
 * @brief Append the UTF-8 encoding of a Unicode scalar.
 * @param builder Required non-null.
 * @param scalar The scalar.
 * @return true when it was appended; false, appending nothing, for a value
 * that is not a scalar: a surrogate or a value above U+10FFFF.
 * @par Errors Exhaustion ends the process, as for tb_text_builder_reserve().
 */
TB_API bool tb_text_builder_append_scalar(tb_text_builder *builder, uint32_t scalar);

/**
 * @brief Append formatted text, as tb_fmt_string() formats it (fmt.h).
 * @param builder Required non-null.
 * @param format Required non-null printf-style format, part of the program.
 * @param ... The arguments of the format.
 * @return The number of bytes appended.
 * @par Errors Exhaustion ends the process, as for tb_text_builder_reserve().
 * An invalid format is a contract violation, as for tb_fmt_write().
 */
TB_API size_t tb_text_builder_append_format(tb_text_builder *builder, const char *format, ...);

/**
 * @brief Append formatted text, with the arguments in a `va_list`.
 * @param builder Required non-null.
 * @param format Required non-null printf-style format, part of the program.
 * @param arguments The arguments of the format; consumed.
 * @return The number of bytes appended.
 * @par Errors As for tb_text_builder_append_format().
 */
TB_API size_t tb_text_builder_append_vformat(tb_text_builder *builder, const char *format,
                                             va_list arguments);

/**
 * @brief Replace occurrences of a pattern, in place.
 *
 * Occurrences are found as tb_text_replace() finds them. A replacement no
 * longer than its pattern never grows the builder; a longer one grows it at
 * most once, and the bytes are moved within it rather than copied to new
 * ones.
 *
 * @param builder Required non-null.
 * @param pattern What to replace; must not be empty, and must not point into
 * the builder's own bytes.
 * @param replacement What to put in its place; must not point into the
 * builder's own bytes.
 * @param limit The most occurrences to replace: 1 for the first,
 * #TB_TEXT_ALL for every one.
 * @return The number of occurrences replaced.
 * @par Errors Exhaustion ends the process, as for tb_text_builder_reserve().
 */
TB_API size_t tb_text_builder_replace(tb_text_builder *builder, tb_text pattern,
                                      tb_text replacement, size_t limit);

/**
 * @brief Shorten the text to a length, keeping the capacity.
 *
 * `tb_text_builder_truncate(builder, 0)` empties a builder to fill it again
 * without allocating.
 *
 * @param builder Required non-null.
 * @param length The new length; at most the length it has.
 */
TB_API void tb_text_builder_truncate(tb_text_builder *builder, size_t length);

/**
 * @brief The text a builder holds.
 * @param builder Required non-null.
 * @return A text that borrows the builder's bytes, valid until the builder is
 * next changed, finished, or released; the empty text while it holds none.
 */
TB_API tb_text tb_text_builder_text(const tb_text_builder *builder);

/**
 * @brief The text a builder holds, as a C string.
 * @param builder Required non-null.
 * @return The builder's bytes and their zero byte, borrowed: valid until the
 * builder is next changed, finished, or released. Never NULL: an empty
 * builder gives a static empty string. A zero byte inside the text ends the
 * C string early.
 */
TB_API const char *tb_text_builder_cstr(const tb_text_builder *builder);

/**
 * @brief Hand the text to the caller as a tb_text, and leave the builder empty.
 *
 * The bytes are shrunk to exactly the length, so the text is released like
 * any text the allocator made.
 *
 * @param builder Required non-null; empty afterwards, with the same allocator.
 * @return A text with bytes of its own, the caller's to release with tb_text_free() and the
 * builder's allocator; the empty text, which has none, when the builder held none.
 * @par Errors Exhaustion while shrinking ends the process, as for
 * tb_text_builder_reserve().
 */
TB_API tb_text tb_text_builder_finish(tb_text_builder *builder);

/**
 * @brief Hand the text to the caller as a C string, and leave the builder empty.
 * @param builder Required non-null; empty afterwards, with the same allocator.
 * @param[out] length Receives the length of the text, which a zero byte inside
 * it hides from tb_str_length(); NULL when the caller does not need it.
 * @return The bytes and a zero byte, never NULL, the caller's to release with
 * tb_allocator_free(), the builder's allocator, a size of the length plus one
 * and an alignment of 1; or with tb_str_free() when the text holds no zero byte.
 * @par Errors Exhaustion ends the process, as for tb_text_builder_reserve().
 */
TB_API char *tb_text_builder_finish_cstr(tb_text_builder *builder, size_t *length);

#endif
