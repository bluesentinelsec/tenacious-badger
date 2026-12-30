/* The library a program is running with: the version this library was
 * built as, and the rule by which a program built with another version may
 * run with it. The numbers are compiled in here, so they are the library's
 * wherever the header that declares them is read. */
#include "badger/runtime.h"

#include "badger/assert.h"
#include "badger/fmt.h"

/* A generator may give a source to the compiler by its ending, and lose without a word that
 * it was asked for in C++. */
#if defined(TB_BUILDING_AS_CPP) && !defined(__cplusplus)
#error "TB_BUILD_AS_CPP is on, and this source is being compiled as C"
#endif

/* What follows the two versions in a message: why they are not compatible,
 * and what to do. */
#define TB_RUNTIME_ADVICE_ABI                                                                      \
    "their binary interfaces differ; build the program again with the library it loads"
#define TB_RUNTIME_ADVICE_MAJOR                                                                    \
    "a major version breaks its callers; build the program again with the library it loads"
#define TB_RUNTIME_ADVICE_MINOR                                                                    \
    "before 1.0.0 a minor version may break its callers; build the program again with the "        \
    "library it loads"
#define TB_RUNTIME_ADVICE_TOO_OLD                                                                  \
    "the library is older than the program and may lack what it calls; install the newer library"

const char *tb_runtime_version_string(void)
{
    return TB_VERSION_STRING;
}

const char *tb_runtime_version_release(void)
{
    return TB_VERSION_RELEASE;
}

uint32_t tb_runtime_version_major(void)
{
    return (uint32_t)TB_VERSION_MAJOR;
}

uint32_t tb_runtime_version_minor(void)
{
    return (uint32_t)TB_VERSION_MINOR;
}

uint32_t tb_runtime_version_patch(void)
{
    return (uint32_t)TB_VERSION_PATCH;
}

uint32_t tb_runtime_abi(void)
{
    return TB_ABI_VERSION;
}

void tb_runtime_version_get(tb_runtime_version *version)
{
    TB_ASSERT(version != NULL);
    version->major = tb_runtime_version_major();
    version->minor = tb_runtime_version_minor();
    version->patch = tb_runtime_version_patch();
    version->abi = tb_runtime_abi();
}

const char *tb_runtime_result_name(tb_runtime_result result)
{
    switch (result)
    {
    case TB_RUNTIME_OK:
        return "ok";
    case TB_RUNTIME_ABI_MISMATCH:
        return "built for another ABI";
    case TB_RUNTIME_MAJOR_MISMATCH:
        return "built for another major version";
    case TB_RUNTIME_MINOR_MISMATCH:
        return "built for another minor version";
    case TB_RUNTIME_TOO_OLD:
        return "library too old";
    }
    return "unknown result";
}

/* The first condition of the rule that two versions do not meet. */
static tb_runtime_result tb_runtime_rule(const tb_runtime_version *built,
                                         const tb_runtime_version *loaded)
{
    if (built->abi != loaded->abi)
    {
        return TB_RUNTIME_ABI_MISMATCH;
    }
    if (built->major != loaded->major)
    {
        return TB_RUNTIME_MAJOR_MISMATCH;
    }
    if (built->major == 0 && built->minor != loaded->minor)
    {
        return TB_RUNTIME_MINOR_MISMATCH;
    }
    if (loaded->minor < built->minor)
    {
        return TB_RUNTIME_TOO_OLD;
    }
    return TB_RUNTIME_OK;
}

/* Why a result is one, and what to do about it. */
static const char *tb_runtime_advice(tb_runtime_result result)
{
    switch (result)
    {
    case TB_RUNTIME_OK:
        return "";
    case TB_RUNTIME_ABI_MISMATCH:
        return TB_RUNTIME_ADVICE_ABI;
    case TB_RUNTIME_MAJOR_MISMATCH:
        return TB_RUNTIME_ADVICE_MAJOR;
    case TB_RUNTIME_MINOR_MISMATCH:
        return TB_RUNTIME_ADVICE_MINOR;
    case TB_RUNTIME_TOO_OLD:
        return TB_RUNTIME_ADVICE_TOO_OLD;
    }
    return "";
}

tb_runtime_result tb_runtime_check_versions(const tb_runtime_version *built,
                                            const tb_runtime_version *loaded, char *message,
                                            size_t capacity)
{
    tb_runtime_result result = TB_RUNTIME_OK;

    TB_ASSERT(built != NULL);
    TB_ASSERT(loaded != NULL);
    TB_ASSERT(message != NULL || capacity == 0);
    result = tb_runtime_rule(built, loaded);
    if (capacity == 0)
    {
        return result;
    }
    message[0] = '\0';
    if (result == TB_RUNTIME_OK)
    {
        return result;
    }
    (void)tb_fmt_buffer(message, capacity,
                        "built with Tenacious Badger %u.%u.%u (ABI %u), and the library loaded "
                        "is %u.%u.%u (ABI %u): %s",
                        (unsigned)built->major, (unsigned)built->minor, (unsigned)built->patch,
                        (unsigned)built->abi, (unsigned)loaded->major, (unsigned)loaded->minor,
                        (unsigned)loaded->patch, (unsigned)loaded->abi, tb_runtime_advice(result));
    return result;
}

tb_runtime_result tb_runtime_check(const tb_runtime_version *built, char *message, size_t capacity)
{
    tb_runtime_version loaded = {0};

    tb_runtime_version_get(&loaded);
    return tb_runtime_check_versions(built, &loaded, message, capacity);
}
