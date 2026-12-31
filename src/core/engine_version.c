/* Which engine a project names (badger/engine_version.h). */
#include "badger/engine_version.h"

#include "badger/assert.h"
#include "badger/semver.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>

/* The digits of a commit, in full: fewer may come to name two. */
#define TB_ENGINE_VERSION_COMMIT_DIGITS 40

static bool tb_engine_version_is_commit(const char *text)
{
    size_t length = 0;

    while (text[length] != '\0' &&
           tb_str_find_char("0123456789abcdef", 0, TB_STR_END, text[length]) != TB_STR_NOT_FOUND)
    {
        length++;
    }
    return length == TB_ENGINE_VERSION_COMMIT_DIGITS && text[length] == '\0';
}

tb_engine_version tb_engine_version_read(const char *text)
{
    tb_semver version = TB_SEMVER_INIT;

    TB_ASSERT(text != NULL);
    if (tb_str_equal(text, TB_ENGINE_VERSION_NEWEST))
    {
        return TB_ENGINE_VERSION_LATEST;
    }
    if (tb_semver_parse(text, &version, NULL) == TB_SEMVER_OK && version.build_length == 0)
    {
        return TB_ENGINE_VERSION_RELEASE;
    }
    if (tb_str_starts_with(text, "./") || tb_str_starts_with(text, "../"))
    {
        return TB_ENGINE_VERSION_DIRECTORY;
    }
    return tb_engine_version_is_commit(text) ? TB_ENGINE_VERSION_COMMIT : TB_ENGINE_VERSION_NONE;
}
