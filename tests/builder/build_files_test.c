/* Which directory lies in which (src/builder/build_files.c), as a build asks it to know
 * whether MSBuild sees a header change: its answer on Windows, checked on every system. */
#include "badger/test.h"

#include "builder/build_internal.h"

#include "badger/memory.h"

TB_TEST(build_files, a_directory_lies_in_itself_and_in_those_above_it)
{
    TB_TEST_EXPECT(tb_build_is_within("C:/Users/a/AppData/Local", "C:/Users/a/AppData/Local"));
    TB_TEST_EXPECT(tb_build_is_within("C:/Users/a/AppData/Local/x", "C:/Users/a/AppData/Local"));
    TB_TEST_EXPECT(tb_build_is_within("C:/Users/a/AppData/Local/x", "C:/Users/a/AppData/Local/"));
    TB_TEST_EXPECT(!tb_build_is_within("C:/Users/a/AppData", "C:/Users/a/AppData/Local"));
    TB_TEST_EXPECT(!tb_build_is_within("D:/projects/x", "C:/Users/a/AppData/Local"));
}

/* A name that begins as another does is not in it. */
TB_TEST(build_files, a_longer_name_is_another_directory)
{
    TB_TEST_EXPECT(!tb_build_is_within("C:/Users/a/AppData/LocalLow", "C:/Users/a/AppData/Local"));
}

TB_TEST(build_files, case_and_separators_do_not_matter)
{
    TB_TEST_EXPECT(
        tb_build_is_within("c:\\users\\A\\appdata\\local\\x", "C:/Users/a/AppData/Local"));
}

TB_TEST(build_files, no_directory_holds_nothing)
{
    TB_TEST_EXPECT(!tb_build_is_within("C:/x", ""));
    TB_TEST_EXPECT(!tb_build_is_within("/x", "/"));
}

/* Only Visual Studio's builds miss a header, and only where MSBuild does not look. */
TB_TEST(build_files, headers_are_missed_in_the_temporary_directory_by_msbuild)
{
    tb_build_session session = TB_ZERO;
    char visual_studio[] = "Visual Studio 18 2026";
    char ninja[] = "Ninja";
    char *const temporary = tb_build_location(TB_FS_TEMP);

    TB_TEST_REQUIRE(temporary != NULL);
    TB_TEST_EXPECT(!tb_build_misses_headers(&session, temporary));
    session.toolchain.generator = ninja;
    TB_TEST_EXPECT(!tb_build_misses_headers(&session, temporary));
    session.toolchain.generator = visual_studio;
    TB_TEST_EXPECT(tb_build_misses_headers(&session, temporary));
    TB_TEST_EXPECT(!tb_build_misses_headers(&session, "Q:/projects/game"));
    tb_free(temporary);
}
