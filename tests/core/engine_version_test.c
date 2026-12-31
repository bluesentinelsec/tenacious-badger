/* What names an engine: a manifest and a command line are both held to it. */
#include "badger/engine_version.h"

#include "badger/test.h"

#define COMMIT "0123456789abcdef0123456789abcdef01234567"

TB_TEST(engine_version, reads_what_names_an_engine)
{
    TB_TEST_EXPECT_INT(tb_engine_version_read("latest"), ==, TB_ENGINE_VERSION_LATEST);
    TB_TEST_EXPECT_INT(tb_engine_version_read("0.14.0"), ==, TB_ENGINE_VERSION_RELEASE);
    TB_TEST_EXPECT_INT(tb_engine_version_read("1.0.0-rc.1"), ==, TB_ENGINE_VERSION_RELEASE);
    TB_TEST_EXPECT_INT(tb_engine_version_read(COMMIT), ==, TB_ENGINE_VERSION_COMMIT);
    TB_TEST_EXPECT_INT(tb_engine_version_read("../engine"), ==, TB_ENGINE_VERSION_DIRECTORY);
    TB_TEST_EXPECT_INT(tb_engine_version_read("./engine"), ==, TB_ENGINE_VERSION_DIRECTORY);
}

TB_TEST(engine_version, refuses_what_names_none)
{
    /* The release of a tag, not the tag; a release is not a build of it; a commit cut
     * short may come to name two. */
    static const char *const others[] = {"",        "Latest",   "v0.14.0", "0.14", "0.14.0+abc",
                                         "0123456", COMMIT "8", "engine",  "main"};

    for (size_t index = 0; index < sizeof(others) / sizeof(others[0]); index++)
    {
        TB_TEST_EXPECT_INT(tb_engine_version_read(others[index]), ==, TB_ENGINE_VERSION_NONE);
    }
}
