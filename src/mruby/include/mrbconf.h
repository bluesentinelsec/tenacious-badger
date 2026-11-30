/*
** mrbconf.h - mruby core configuration
**
** See Copyright Notice in mruby.h
*/

/* The engine builds one configuration of mruby, on every platform, and the
 * code it carries is the code of that configuration (docs/scripting.md).
 * Every source that includes mruby.h, the runtime's and the engine's
 * binding's, sees the choices below, so that both agree on the layout of
 * every structure. */

#ifndef MRUBYCONF_H
#define MRUBYCONF_H

#include <stdint.h>

/* The width of a pointer. */
#if UINT64_MAX == SIZE_MAX
#define MRB_64BIT
#else
#define MRB_32BIT
#endif

/* Values are words: an integer, a symbol, or a pointer to an object, told
 * apart by their low bits. Integers are as wide as a word. */
#define MRB_WORD_BOXING
#ifdef MRB_64BIT
#define MRB_INT64
#else
#define MRB_INT32
#endif

/* Symbols are made as the runtime starts, not ahead of time: tables made
 * ahead of time would need CRuby to build. */
#define MRB_NO_PRESYM

/* The interpreter dispatches instructions with a switch: computed goto is
 * not ISO C. */
#define MRB_USE_VM_SWITCH_DISPATCH

/* Strings are UTF-8, as they are everywhere in the engine: lengths and
 * indexes count characters. */
#define MRB_UTF8_STRING

/* Scripts reach no file or stream: what they print goes through the engine,
 * which decides where it is shown. */
#define MRB_NO_STDIO

/* String literals are always copied: whether a pointer is in read-only data
 * is a question for the platform, which the runtime does not ask. */
#define MRB_NO_DEFAULT_RO_DATA_P

/* The byte order, for the bytecode reader and writer. */
#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) &&                                    \
    __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define MRB_ENDIAN_BIG
#endif

#endif /* MRUBYCONF_H */
