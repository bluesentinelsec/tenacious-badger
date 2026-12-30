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
 * @def TB_EXTERN
 * @brief Of an object: defined in another file, which defines it with #TB_EXTERN_C. It is
 * `extern` in C, and `extern "C"` in C++, where the two words together are refused.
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
 * @def TB_TEMPORARY_ZERO
 * @brief #TB_TEMPORARY of a value that is all zero, whatever its first member is.
 *
 * @def TB_TEMPORARY_ARRAY
 * @brief A constant array made where it is used, as a function takes one:
 * `TB_TEMPORARY_ARRAY(float, 0.5f, 1.0f)` is `(const float[]){0.5f, 1.0f}`, and as long as
 * its elements. It is for an argument alone, as #TB_TEMPORARY is.
 *
 * @def TB_ENTRY
 * @brief An entry of a table by its index: `TB_ENTRY(TB_KEY_A, "a")` is `[TB_KEY_A] = "a"`.
 * C++ has no such entry, and there the value alone is taken, in the place it is written. So
 * a table for both languages has every index, in order from 0. No compiler says a word of
 * one that has not.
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
 * C++ too but for an enumeration, a structure whose first member is an enumeration, a
 * structure or an array, and an array of such: a number is no enumeration there, and Clang
 * asks for the braces of what begins with another. Those are written with this.
 */
#if defined(__cplusplus)
/* What #TB_TEMPORARY_ARRAY makes: the array it is given, whose length is counted. */
extern "C++"
{
    template <typename type, decltype(sizeof(0)) count>
    constexpr const type (&tb_temporary_array(const type (&&array)[count]))
        [count] { return array; }
}
#define TB_EXTERN_C extern "C"
#define TB_EXTERN extern "C"
#define TB_LITERAL(type) type
#define TB_TEMPORARY(type, ...) (&const_cast<type &>(static_cast<const type &>(type{__VA_ARGS__})))
#define TB_TEMPORARY_ZERO(type) (&const_cast<type &>(static_cast<const type &>(type{})))
#define TB_TEMPORARY_ARRAY(type, ...) (tb_temporary_array<type>({__VA_ARGS__}))
#define TB_ALIGN_OF(type) alignof(type)
#define TB_ALIGN_AS(alignment) alignas(alignment)
#define TB_THREAD_LOCAL thread_local
/* clang-format off */
#define TB_ZERO {}
/* clang-format on */
#else
#define TB_EXTERN_C
#define TB_EXTERN extern
#define TB_LITERAL(type) (type)
#define TB_TEMPORARY(type, ...) (&(type){__VA_ARGS__})
#define TB_TEMPORARY_ZERO(type) (&(type){0})
#define TB_TEMPORARY_ARRAY(type, ...) ((type const[]){__VA_ARGS__})
#define TB_ALIGN_OF(type) _Alignof(type)
#define TB_ALIGN_AS(alignment) _Alignas(alignment)
#define TB_THREAD_LOCAL _Thread_local
#define TB_ZERO {0}
#endif

#if defined(__cplusplus)
#define TB_ENTRY(index, ...) __VA_ARGS__
#else
#define TB_ENTRY(index, ...) [index] = __VA_ARGS__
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
