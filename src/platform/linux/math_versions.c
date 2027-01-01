/* The C library's math functions, at the versions every glibc has.
 *
 * glibc gives a function a new version when it changes how errors are reported, and a
 * program is bound to the newest version its build machine has, so that it starts only
 * where glibc is as new. These are the standard functions whose newest version is later than
 * glibc 2.34, which the engine needs for its threads: each is defined here, hidden, and
 * calls the version that glibc began with on this processor. The linker takes a program's
 * calls to them from here, as the library comes before the C library's, so a project's own
 * calls are bound the same way. What they give is the same; only errno and the reporting
 * before it differ.
 *
 * It is compiled without link-time optimization, which loses what `.symver` says. */
#include "badger/language.h"

#include <features.h>

#if defined(__GLIBC__)

#if defined(__x86_64__)
#define TB_GLIBC_FIRST "GLIBC_2.2.5"
#elif defined(__aarch64__)
#define TB_GLIBC_FIRST "GLIBC_2.17"
#else
#error "Name the first version of glibc on this processor, as its libm.abilist has it"
#endif

/* A function `name` of `parameters`, which calls glibc's first with `arguments`. It is hidden
 * by the assembler, since a compiler may have declared it already, as the system's. */
#define TB_FIRST_VERSION(type, name, parameters, arguments)                                        \
    TB_EXTERN_C type tb_first_##name parameters;                                                   \
    __asm__(".symver tb_first_" #name "," #name "@" TB_GLIBC_FIRST);                               \
    __asm__(".hidden " #name);                                                                     \
    TB_EXTERN_C type name parameters;                                                              \
    type name parameters                                                                           \
    {                                                                                              \
        return tb_first_##name arguments;                                                          \
    }

TB_FIRST_VERSION(float, acosf, (float x), (x))
TB_FIRST_VERSION(float, acoshf, (float x), (x))
TB_FIRST_VERSION(float, asinf, (float x), (x))
TB_FIRST_VERSION(float, atan2f, (float y, float x), (y, x))
TB_FIRST_VERSION(float, atanhf, (float x), (x))
TB_FIRST_VERSION(float, coshf, (float x), (x))
TB_FIRST_VERSION(double, fmod, (double x, double y), (x, y))
TB_FIRST_VERSION(float, fmodf, (float x, float y), (x, y))
TB_FIRST_VERSION(double, hypot, (double x, double y), (x, y))
TB_FIRST_VERSION(float, hypotf, (float x, float y), (x, y))
TB_FIRST_VERSION(float, lgammaf, (float x), (x))
TB_FIRST_VERSION(float, log10f, (float x), (x))
TB_FIRST_VERSION(double, remainder, (double x, double y), (x, y))
TB_FIRST_VERSION(float, remainderf, (float x, float y), (x, y))
TB_FIRST_VERSION(float, sinhf, (float x), (x))
TB_FIRST_VERSION(float, sqrtf, (float x), (x))
TB_FIRST_VERSION(float, tgammaf, (float x), (x))

#endif
