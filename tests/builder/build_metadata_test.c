/* What a desktop reads of a packaged program (src/builder/build_metadata.c), on every
 * system: the text is the same wherever it is written. A project's words are data,
 * so that none of them ends an element or a line. */
#include "badger/test.h"

#include "builder/build_metadata.h"

#include "badger/str.h"

#include <stddef.h>

static char name[] = "Salt & \"Star\"";
static char binary[] = "Salt-Star";
static char version[] = "1.2.0";
static char description[] = "Sail <far>.\nCome \\ back.";
static char id[] = "io.github.someone.salt-star";
static char publisher[] = "someone";

static tb_build_project a_project(void)
{
    return TB_LITERAL(tb_build_project){.name = name,
                                        .binary = binary,
                                        .version = version,
                                        .description = description,
                                        .publisher = publisher,
                                        .id = id};
}

static void expect_holds(const char *text, const char *part)
{
    if (tb_str_find(text, 0, TB_STR_END, part) == TB_STR_NOT_FOUND)
    {
        TB_TEST_FAIL("%s is not in:\n%s", part, text);
    }
}

TB_TEST(build_metadata, an_info_plist_escapes_what_a_project_says)
{
    tb_build_project project = a_project();
    char bundle[] = "com.example.other";
    char *text = tb_build_info_plist(&project, "13.0");

    expect_holds(text, "<key>CFBundleName</key><string>Salt &amp; &quot;Star&quot;</string>");
    expect_holds(text, "<key>CFBundleExecutable</key><string>Salt-Star</string>");
    expect_holds(text, "<key>CFBundleIdentifier</key><string>io.github.someone.salt-star<");
    expect_holds(text, "<key>LSMinimumSystemVersion</key><string>13.0</string>");
    tb_str_free(NULL, text);
    project.macos_bundle_id = bundle;
    text = tb_build_info_plist(&project, "13.0");
    expect_holds(text, "<key>CFBundleIdentifier</key><string>com.example.other</string>");
    tb_str_free(NULL, text);
}

TB_TEST(build_metadata, a_desktop_entry_keeps_each_value_on_its_line)
{
    tb_build_project project = a_project();

    tb_build_strings_push(&project.linux_categories, "Game");
    tb_build_strings_push(&project.linux_categories, "ActionGame");
    char *const text = tb_build_desktop_entry(&project);
    expect_holds(text, "\nName=Salt & \"Star\"\n");
    expect_holds(text, "\nComment=Sail <far>. Come \\\\ back.\n");
    expect_holds(text, "\nExec=Salt-Star\n");
    expect_holds(text, "\nCategories=Game;ActionGame;\n");
    tb_str_free(NULL, text);
    tb_build_strings_release(&project.linux_categories);
}

TB_TEST(build_metadata, appstream_names_a_license_and_a_homepage_only_where_there_is_one)
{
    tb_build_project project = a_project();
    char license[] = "MIT";
    char homepage[] = "https://example.com/?a=1&b=2";
    char *text = tb_build_appstream(&project);

    expect_holds(text, "<project_license>LicenseRef-proprietary</project_license>");
    expect_holds(text, "<summary>Sail &lt;far&gt;.");
    TB_TEST_EXPECT(tb_str_find(text, 0, TB_STR_END, "homepage") == TB_STR_NOT_FOUND);
    tb_str_free(NULL, text);
    project.license = license;
    project.homepage = homepage;
    text = tb_build_appstream(&project);
    expect_holds(text, "<project_license>MIT</project_license>");
    expect_holds(text, "<url type=\"homepage\">https://example.com/?a=1&amp;b=2</url>");
    expect_holds(text, "<release version=\"1.2.0\"/>");
    tb_str_free(NULL, text);
}
