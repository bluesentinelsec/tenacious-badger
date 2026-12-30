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

#if defined(__cplusplus)
/** @brief Of a function or an object of file scope: named as C names it, so that C and
 * C++ link with each other. Comes first in a declaration. #TB_API has it. */
#define TB_EXTERN_C extern "C"
/** @brief A value of a structure or union type, made where it is used: followed by its
 * members in braces. In C it lives as long as the block around it; in C++, only to the
 * end of the expression, so code for both keeps no pointer to one. */
#define TB_LITERAL(type) type
/** @brief The alignment of a type, in bytes: a constant of type `size_t`. */
#define TB_ALIGN_OF(type) alignof(type)
#else
/** @brief Of a function or an object of file scope: named as C names it, so that C and
 * C++ link with each other. Comes first in a declaration. #TB_API has it. */
#define TB_EXTERN_C
/** @brief A value of a structure or union type, made where it is used: followed by its
 * members in braces. In C it lives as long as the block around it; in C++, only to the
 * end of the expression, so code for both keeps no pointer to one. */
#define TB_LITERAL(type) (type)
/** @brief The alignment of a type, in bytes: a constant of type `size_t`. */
#define TB_ALIGN_OF(type) _Alignof(type)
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
