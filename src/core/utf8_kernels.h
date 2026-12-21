/* The part of UTF-8 validation (badger/utf8.h) that has a SIMD form. The
 * build compiles one file that defines tb_utf8_kernel_valid_prefix(), for the
 * processor it targets: utf8_sse2.c on x64, utf8_neon.c on 64-bit ARM, and
 * utf8_kernel_portable.c anywhere else, as it does the kernels of math.h.
 *
 * A kernel checks 16 bytes at a time, and skips 64 at a time while they are
 * ASCII, against the definition of well-formed UTF-8 (the Unicode Standard,
 * table 3-7). The SSE2 kernel does it with comparisons alone; the NEON
 * kernel looks most of it up in tables of 16 bytes, which SSE2 cannot:
 *
 * - a continuation byte (10xxxxxx) is where, and only where, a lead byte
 *   before it needs one: the byte after any lead, the second after a lead of
 *   three or four bytes, and the third after a lead of four;
 * - C0, C1 and F5 to FF never occur;
 * - the byte after E0 is at least A0, after ED at most 9F, after F0 at least
 *   90, and after F4 at most 8F, which rules out overlong forms, surrogates
 *   and values above U+10FFFF.
 *
 * A kernel does not find where a failure is, or finish the text: it reports
 * how far the text is known to be valid, at a character boundary, and the
 * scalar walk in utf8.c goes on from there. */
#ifndef TB_CORE_UTF8_KERNELS_H
#define TB_CORE_UTF8_KERNELS_H

#include <stddef.h>

/* What the build chose: "sse2", "neon" or "portable". */
extern const char tb_utf8_kernel_name[];

/* Returns an offset at most `length`, at the start of a character, such that
 * the bytes before it are well-formed UTF-8. It is near the end of the text
 * when the text is valid, and before the first ill-formed sequence when it is
 * not; 0 is always a correct answer. `bytes` may be NULL when `length` is 0. */
size_t tb_utf8_kernel_valid_prefix(const char *bytes, size_t length);

/* The start of the last character that begins before `end`, in bytes that
 * are well-formed before `end`: `end` itself when it is 0, otherwise `end -
 * 1` less the continuation bytes before it, at most three. A kernel returns
 * this for the end of the last block it found valid, since a character that
 * begins in that block may need bytes after it. */
size_t tb_utf8_character_start(const unsigned char *bytes, size_t end);

#endif
