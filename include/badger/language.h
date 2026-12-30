/** @file language.h
 * @brief What C and C++ spell differently, spelled once.
 *
 * Tenacious Badger is C17. Its headers are read by a C++ compiler too, from C++17 on,
 * and these macros are where the two languages part: a header or a macro of the engine
 * says what it means with them, and is correct in both.
 *
 * A program needs none of them, though it may use them in a header of its own that
 * both languages read:
 * @code
 * TB_EXTERN_C TB_NORETURN void give_up(const char *reason);
 *
 * static inline tb_vec2 halved(tb_vec2 size)
 * {
 *     return TB_LITERAL(tb_vec2){size.x / 2.0f, size.y / 2.0f};
 * }
 * @endcode
 */
#ifndef TB_LANGUAGE_H
#define TB_LANGUAGE_H

/** @def TB_EXTERN_C
 * @brief Of a function or an object of file scope: named as C names it, so that C and
 * C++ link with each other. Comes first in a declaration. #TB_API has it.
 *
 * @def TB_LITERAL
 * @brief A value of a structure or union type, made where it is used: followed by its
 * members in braces. In C it lives as long as the block around it; in C++, only to the
 * end of the expression, so code for both keeps no pointer to one.
 *
 * @def TB_TEMPORARY
 * @brief The address of a value made where it is used, as a function takes a description:
 * `TB_TEMPORARY(tb_label_desc, .text = "Name")` is `&(tb_label_desc){.text = "Name"}`. It is
 * for an argument alone: in C++ the value is gone at the end of the expression.
 *
 * @def TB_ALIGN_OF
 * @brief The alignment of a type, in bytes: a constant of type `size_t`.
 *
 * @def TB_ALIGN_AS
 * @brief Of a variable: aligned as a type is, or to a number of bytes. Comes first in its
 * declaration, before `static`.
 *
 * @def TB_THREAD_LOCAL
 * @brief Of a variable: each thread has its own. Comes after `static`.
 *
 * @def TB_ZERO
 * @brief What a variable is initialized with to be all zero. `{0}` is that in C, and in
 * C++ too but for an enumeration and a structure whose first member is one, which take
 * no number there: those are written with this.
 */
#if defined(__cplusplus)
#define TB_EXTERN_C extern "C"
#define TB_LITERAL(type) type
#define TB_TEMPORARY(type, ...) (&const_cast<type &>(static_cast<const type &>(type{__VA_ARGS__})))
#define TB_ALIGN_OF(type) alignof(type)
#define TB_ALIGN_AS(alignment) alignas(alignment)
#define TB_THREAD_LOCAL thread_local
/* clang-format off */
#define TB_ZERO {}
/* clang-format on */
#else
#define TB_EXTERN_C
#define TB_LITERAL(type) (type)
#define TB_TEMPORARY(type, ...) (&(type){__VA_ARGS__})
#define TB_ALIGN_OF(type) _Alignof(type)
#define TB_ALIGN_AS(alignment) _Alignas(alignment)
#define TB_THREAD_LOCAL _Thread_local
#define TB_ZERO {0}
#endif

/** @brief Of a function: it never returns. Comes after #TB_API or `static`. */
#if !defined(__cplusplus)
#define TB_NORETURN _Noreturn
#elif defined(_MSC_VER)
#define TB_NORETURN __declspec(noreturn)
#else
#define TB_NORETURN __attribute__((noreturn))
#endif

#endif
