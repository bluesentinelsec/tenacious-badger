/* The names a project is known by: binaries derived from display names as
 * docs/badger-new.md's table shows, and refused where it says; suggestions
 * for a name refused; and identifiers and module paths, made and checked.
 * A user meets these through `badger new`, so the cases are the spec's. */
#include "badger/assert.h"
#include "badger/naming.h"

#include "badger/str.h"

#include "badger/test.h"

typedef struct derivation
{
    const char *display;
    tb_name_result result;
    const char *binary;
} derivation;

TB_TEST(core_naming, binaries_are_derived_as_the_spec_shows)
{
    static const derivation cases[] = {
        {"Weather Report", TB_NAME_OK, "Weather-Report"},
        {"weather_report", TB_NAME_OK, "weather-report"},
        {"  Caf\xc3\xa9   \xc3\x9cn\xc3\xaf"
         "code  ",
         TB_NAME_OK, "Cafe-Unicode"},
        {"My--Tool!!", TB_NAME_OK, "My-Tool"},
        {"My Tool", TB_NAME_OK, "My-Tool"},
        {"MyTool", TB_NAME_OK, "MyTool"},
        {"Today's Forecast", TB_NAME_OK, "Today-s-Forecast"},
        {"Stra\xc3\x9f"
         "e",
         TB_NAME_OK, "Strasse"},
        {"\xc3\x86ther \xc5\x92uvre", TB_NAME_OK, "AEther-OEuvre"},
        {"\xc5\x81\xc3\xb3"
         "d\xc5\xba",
         TB_NAME_OK, "Lodz"},
        {"v2 Tool 3", TB_NAME_OK, "v2-Tool-3"},
        {"3D Viewer", TB_NAME_NOT_LETTER_FIRST, "3D-Viewer"},
        {"-dash", TB_NAME_OK, "dash"},
        {"con", TB_NAME_RESERVED_BY_WINDOWS, "con"},
        {"NUL", TB_NAME_RESERVED_BY_WINDOWS, "NUL"},
        {"Com1", TB_NAME_RESERVED_BY_WINDOWS, "Com1"},
        {"LPT9", TB_NAME_RESERVED_BY_WINDOWS, "LPT9"},
        {"badger", TB_NAME_RESERVED_BY_BADGER, "badger"},
        {"Test", TB_NAME_RESERVED_BY_BADGER, "Test"},
        {"example", TB_NAME_RESERVED_BY_BADGER, "example"},
        {"!!!", TB_NAME_EMPTY, ""},
        {"", TB_NAME_EMPTY, ""},
        {"\xe6\x97\xa5\xe6\x9c\xac", TB_NAME_EMPTY, ""},
        {"Contest", TB_NAME_OK, "Contest"},
        {"console", TB_NAME_OK, "console"},
    };

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        char binary[TB_NAME_CAPACITY] = {0};
        TB_TEST_CONTEXT("'%s'", cases[index].display);
        TB_TEST_EXPECT_UINT(tb_name_binary_from(cases[index].display, binary, sizeof(binary)), ==,
                            cases[index].result);
        TB_TEST_EXPECT_STRING(binary, ==, cases[index].binary);
    }
}

TB_TEST(core_naming, a_long_name_is_cut_at_64_without_a_hyphen_at_the_end)
{
    char binary[TB_NAME_CAPACITY] = {0};
    /* 63 letters, a space, then more: the cut falls where the hyphen would. */
    const char *const display =
        "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijk more words";

    TB_TEST_EXPECT_UINT(tb_name_binary_from(display, binary, sizeof(binary)), ==, TB_NAME_OK);
    TB_TEST_EXPECT_UINT(tb_str_length(binary), ==, 63);
    TB_TEST_EXPECT_UINT(tb_name_check_binary(binary), ==, TB_NAME_OK);

    const char *const longer =
        "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz";
    TB_TEST_EXPECT_UINT(tb_name_binary_from(longer, binary, sizeof(binary)), ==, TB_NAME_OK);
    TB_TEST_EXPECT_UINT(tb_str_length(binary), ==, TB_NAME_BINARY_LIMIT);
}

TB_TEST(core_naming, a_buffer_too_small_is_said)
{
    char binary[4] = {0};
    TB_TEST_EXPECT_UINT(tb_name_binary_from("Weather", binary, sizeof(binary)), ==,
                        TB_NAME_NO_ROOM);
}

TB_TEST(core_naming, a_binary_given_is_checked_not_rewritten)
{
    static const struct
    {
        const char *name;
        tb_name_result result;
    } cases[] = {
        {"Weather-Report", TB_NAME_OK},
        {"weather-report", TB_NAME_OK},
        {"w", TB_NAME_OK},
        {"tool2", TB_NAME_OK},
        {"", TB_NAME_EMPTY},
        {"Weather Report", TB_NAME_INVALID_CHARACTER},
        {"weather_report", TB_NAME_INVALID_CHARACTER},
        {"caf\xc3\xa9", TB_NAME_INVALID_CHARACTER},
        {"weather.exe", TB_NAME_INVALID_CHARACTER},
        {"3d", TB_NAME_NOT_LETTER_FIRST},
        {"-tool", TB_NAME_NOT_LETTER_FIRST},
        {"tool-", TB_NAME_HYPHEN_AT_END},
        {"my--tool", TB_NAME_DOUBLE_HYPHEN},
        {"aux", TB_NAME_RESERVED_BY_WINDOWS},
        {"Prn", TB_NAME_RESERVED_BY_WINDOWS},
        {"com0", TB_NAME_RESERVED_BY_WINDOWS},
        {"BADGER", TB_NAME_RESERVED_BY_BADGER},
        {"a123456789012345678901234567890123456789012345678901234567890123", TB_NAME_OK},
        {"a1234567890123456789012345678901234567890123456789012345678901234", TB_NAME_TOO_LONG},
    };

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        TB_TEST_CONTEXT("'%s'", cases[index].name);
        TB_TEST_EXPECT_UINT(tb_name_check_binary(cases[index].name), ==, cases[index].result);
    }
}

TB_TEST(core_naming, any_name_at_all_gives_a_binary)
{
    /* A user names a project as they please, and its files, repository and packages are
     * named by this. What it gives is a promise: a change here renames people's programs. */
    static const struct
    {
        const char *display;
        const char *binary;
    } cases[] = {
        {"Star Road", "Star-Road"},
        {"My App!", "My-App"},
        {"Tom's \"Big\" Game", "Tom-s-Big-Game"},
        {"a/b\\c:d*e?f<g>h|i", "a-b-c-d-e-f-g-h-i"},
        {"$(rm -rf ~) `x` %PATH%", "rm-rf-x-PATH"},
        {"${{ github.token }}", "github-token"},
        {"-dash", "dash"},
        {"2048", "App-2048"},
        {"3D Viewer", "App-3D-Viewer"},
        {"con", "App-con"},
        {"LPT1", "App-LPT1"},
        {"Test", "App-Test"},
        {"badger", "App-badger"},
        {"\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e", "App-805f5ce7"},
        {"!!!", "App-2d53a722"},
        {"\xff\xfe", "App-d01ebb10"},
        {"", "App-811c9dc5"},
    };

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        char binary[TB_NAME_CAPACITY] = {0};
        TB_TEST_CONTEXT("'%s'", cases[index].display);
        TB_TEST_EXPECT(tb_name_binary_for(cases[index].display, "app", binary, sizeof(binary)));
        TB_TEST_EXPECT_STRING(binary, ==, cases[index].binary);
        TB_TEST_EXPECT_UINT(tb_name_check_binary(binary), ==, TB_NAME_OK);
    }
}

TB_TEST(core_naming, a_type_before_a_long_name_keeps_it_within_the_limit)
{
    char binary[TB_NAME_CAPACITY] = {0};
    /* With `App-` before it, the cut falls where the hyphen is. */
    const char *const display = "12345678901234567890123456789012345678901234567890123456789 more";

    TB_TEST_EXPECT(tb_name_binary_for(display, "app", binary, sizeof(binary)));
    TB_TEST_EXPECT_STRING(binary, ==,
                          "App-12345678901234567890123456789012345678901234567890123456789");
    TB_TEST_EXPECT(!tb_name_binary_for("Star Road", "app", binary, 9));
}

TB_TEST(core_naming, a_directory_gives_a_display_name)
{
    char display[TB_NAME_CAPACITY] = {0};

    TB_TEST_REQUIRE(tb_name_display_from_directory("weather", display, sizeof(display)));
    TB_TEST_EXPECT_STRING(display, ==, "Weather");
    TB_TEST_REQUIRE(tb_name_display_from_directory("weather_report", display, sizeof(display)));
    TB_TEST_EXPECT_STRING(display, ==, "Weather Report");
    TB_TEST_REQUIRE(tb_name_display_from_directory("Weather-Report", display, sizeof(display)));
    TB_TEST_EXPECT_STRING(display, ==, "Weather Report");
    TB_TEST_EXPECT(!tb_name_display_from_directory("--", display, sizeof(display)));
    TB_TEST_EXPECT(!tb_name_display_from_directory("weather", display, 3));
}

TB_TEST(core_naming, a_publisher_gives_a_handle)
{
    char handle[TB_NAME_CAPACITY] = {0};

    TB_TEST_EXPECT_UINT(tb_name_handle_from("Michael Long", handle, sizeof(handle)), ==,
                        TB_NAME_OK);
    TB_TEST_EXPECT_STRING(handle, ==, "michaellong");
    TB_TEST_EXPECT_UINT(tb_name_handle_from("bluesentinelsec", handle, sizeof(handle)), ==,
                        TB_NAME_OK);
    TB_TEST_EXPECT_STRING(handle, ==, "bluesentinelsec");
    TB_TEST_EXPECT_UINT(tb_name_handle_from("Jos\xc3\xa9 O'Brien-Smith", handle, sizeof(handle)),
                        ==, TB_NAME_OK);
    TB_TEST_EXPECT_STRING(handle, ==, "joseobrien-smith");
    TB_TEST_EXPECT_UINT(tb_name_handle_from("!!", handle, sizeof(handle)), ==, TB_NAME_EMPTY);
    TB_TEST_EXPECT_UINT(tb_name_handle_from("Michael", handle, 3), ==, TB_NAME_NO_ROOM);
}

TB_TEST(core_naming, identifiers_and_modules_are_made_lowercase)
{
    char identifier[TB_NAME_CAPACITY] = {0};
    char module[TB_NAME_CAPACITY] = {0};

    TB_TEST_EXPECT_UINT(
        tb_name_identifier("michaellong", "Weather-Report", identifier, sizeof(identifier)), ==,
        TB_NAME_OK);
    TB_TEST_EXPECT_STRING(identifier, ==, "io.github.michaellong.weather-report");
    TB_TEST_EXPECT_UINT(tb_name_module("michaellong", "Weather-Report", module, sizeof(module)), ==,
                        TB_NAME_OK);
    TB_TEST_EXPECT_STRING(module, ==, "github.com/michaellong/weather-report");
    TB_TEST_EXPECT_UINT(tb_name_module("michaellong", "Weather-Report", module, 8), ==,
                        TB_NAME_NO_ROOM);
}

TB_TEST(core_naming, identifiers_are_checked)
{
    static const struct
    {
        const char *identifier;
        tb_name_result result;
    } cases[] = {
        {"io.github.michaellong.weather-report", TB_NAME_OK},
        {"com.example", TB_NAME_OK},
        {"io.github.x2.tool-3", TB_NAME_OK},
        {"", TB_NAME_EMPTY},
        {"tool", TB_NAME_NOT_REVERSE_DNS},
        {"io..tool", TB_NAME_NOT_REVERSE_DNS},
        {".io.tool", TB_NAME_NOT_REVERSE_DNS},
        {"io.tool.", TB_NAME_NOT_REVERSE_DNS},
        {"io.github.Michael.tool", TB_NAME_NOT_LOWERCASE},
        {"io.github.my_tool", TB_NAME_INVALID_CHARACTER},
    };

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        TB_TEST_CONTEXT("'%s'", cases[index].identifier);
        TB_TEST_EXPECT_UINT(tb_name_check_identifier(cases[index].identifier), ==,
                            cases[index].result);
    }
}

TB_TEST(core_naming, module_paths_follow_go_s_rules_in_lowercase)
{
    static const struct
    {
        const char *module;
        tb_name_result result;
    } cases[] = {
        {"github.com/michaellong/weather-report", TB_NAME_OK},
        {"github.com/bluesentinelsec/weather", TB_NAME_OK},
        {"example.org/a_b/c~d/e.f", TB_NAME_OK},
        {"gitlab.example.com/group/sub/tool", TB_NAME_OK},
        {"github.com/user/tool/v2", TB_NAME_OK},
        {"", TB_NAME_EMPTY},
        {"github/user/tool", TB_NAME_NOT_FETCHABLE},
        {"github.com//tool", TB_NAME_BAD_ELEMENT},
        {"github.com/user/", TB_NAME_BAD_ELEMENT},
        {"github.com/.hidden", TB_NAME_BAD_ELEMENT},
        {"github.com/tool.", TB_NAME_BAD_ELEMENT},
        {".github.com/tool", TB_NAME_BAD_ELEMENT},
        {"GitHub.com/user/tool", TB_NAME_NOT_LOWERCASE},
        {"github.com/User/tool", TB_NAME_NOT_LOWERCASE},
        {"github.com/user/my tool", TB_NAME_INVALID_CHARACTER},
        {"github.com/user/con", TB_NAME_RESERVED_BY_WINDOWS},
        {"github.com/aux.go/tool", TB_NAME_RESERVED_BY_WINDOWS},
        {"github.com/user/console", TB_NAME_OK},
    };

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        TB_TEST_CONTEXT("'%s'", cases[index].module);
        TB_TEST_EXPECT_UINT(tb_name_check_module(cases[index].module), ==, cases[index].result);
    }
}

TB_TEST(core_naming, a_binary_gives_the_ruby_namespace)
{
    static const struct
    {
        const char *binary;
        const char *expected;
    } cases[] = {
        {"Weather-Report", "WeatherReport"}, {"my-tool", "MyTool"},    {"weather", "Weather"},
        {"HTTPServer", "HTTPServer"},        {"v2-tool-3", "V2Tool3"},
    };
    char constant[TB_NAME_CAPACITY] = {0};

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        TB_TEST_CONTEXT("%s", cases[index].binary);
        TB_TEST_EXPECT_UINT(tb_name_namespace(cases[index].binary, constant, sizeof(constant)), ==,
                            TB_NAME_OK);
        TB_TEST_EXPECT_STRING(constant, ==, cases[index].expected);
    }
    TB_TEST_EXPECT_UINT(tb_name_namespace("3d", constant, sizeof(constant)), ==,
                        TB_NAME_NOT_LETTER_FIRST);
    TB_TEST_EXPECT_UINT(tb_name_namespace("Weather-Report", constant, 4), ==, TB_NAME_NO_ROOM);
}

TB_TEST(core_naming, results_have_reasons)
{
    TB_TEST_EXPECT_STRING(tb_name_result_name(TB_NAME_NOT_LETTER_FIRST), ==,
                          "must start with a letter");
    for (int result = TB_NAME_OK; result <= TB_NAME_NO_ROOM; result++)
    {
        TB_TEST_EXPECT(tb_str_length(tb_name_result_name((tb_name_result)result)) > 0);
    }
    TB_TEST_EXPECT_STRING(tb_name_result_name((tb_name_result)99), ==, "unknown result");
}

static void check_no_module(void *context)
{
    (void)tb_name_check_module((const char *)context);
}

/* NULL is no module path: the function's own assertion says so, before the
 * text is read. */
TB_TEST(core_naming, a_null_module_path_violates_the_contract)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("the engine was built without assertions");
    }
    TB_TEST_EXPECT_TRAP(check_no_module, NULL, "module != NULL");
}
