/* What a program is linked to (src/builder/build_links.c): the tables of the three
 * systems' programs, each in a small program made here, so that all three are read on
 * every system; and files that are damaged, which are refused and never read past. */
#include "badger/test.h"

#include "builder/build_links.h"

#include "badger/memory.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define IMAGE_SIZE 1024u

static void put(uint8_t *image, size_t at, uint64_t value, size_t width)
{
    for (size_t index = 0; index < width; index++)
    {
        image[at + index] = (uint8_t)(value >> (8 * index));
    }
}

static void put_text(uint8_t *image, size_t at, const char *text)
{
    memcpy(image + at, text, tb_str_length(text) + 1);
}

/* One section, whose bytes from 512 are loaded at 0x2000, with an import table of
 * two libraries and a delay-import table of one. */
static void make_windows(uint8_t *image)
{
    put(image, 0, 0x5A4D, 2);
    put(image, 0x3C, 64, 4);
    put(image, 64, 0x4550, 4);
    put(image, 64 + 6, 1, 2);
    put(image, 64 + 20, 240, 2);
    put(image, 88, 0x20B, 2);
    put(image, 88 + 112 + 8, 0x2000, 4);
    put(image, 88 + 112 + 8 * 13, 0x2080, 4);
    put(image, 88 + 240 + 8, 512, 4);
    put(image, 88 + 240 + 12, 0x2000, 4);
    put(image, 88 + 240 + 16, 512, 4);
    put(image, 88 + 240 + 20, 512, 4);
    put(image, 512 + 12, 0x2100, 4);
    put(image, 512 + 20 + 12, 0x2120, 4);
    put(image, 512 + 128 + 4, 0x2140, 4);
    put_text(image, 512 + 256, "KERNEL32.dll");
    put_text(image, 512 + 288, "zlib1.dll");
    put_text(image, 512 + 320, "d3d12.dll");
}

/* A loaded segment of bytes from 512 at 0x4000, whose dynamic section names its
 * strings after the libraries. */
static void make_linux(uint8_t *image)
{
    static const uint64_t entries[][2] = {{1, 1}, {1, 11}, {5, 0x4100}, {0, 0}};

    memcpy(image, "\177ELF\2\1", 6);
    put(image, 32, 64, 8);
    put(image, 56, 2, 2);
    put(image, 64, 1, 4);
    put(image, 64 + 8, 512, 8);
    put(image, 64 + 16, 0x4000, 8);
    put(image, 64 + 32, 512, 8);
    put(image, 120, 2, 4);
    put(image, 120 + 8, 512, 8);
    put(image, 120 + 32, 64, 8);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(entries); index++)
    {
        put(image, 512 + 16 * index, entries[index][0], 8);
        put(image, 512 + 16 * index + 8, entries[index][1], 8);
    }
    put_text(image, 512 + 256 + 1, "libc.so.6");
    put_text(image, 512 + 256 + 11, "libz.so.1");
}

/* Three commands: a segment, which is none of a library, and two libraries. */
static void make_macos(uint8_t *image)
{
    put(image, 0, 0xFEEDFACF, 4);
    put(image, 16, 3, 4);
    put(image, 32, 0x19, 4);
    put(image, 36, 72, 4);
    put(image, 104, 0xC, 4);
    put(image, 108, 56, 4);
    put(image, 112, 24, 4);
    put_text(image, 128, "/usr/lib/libSystem.B.dylib");
    put(image, 160, 0x80000018, 4);
    put(image, 164, 56, 4);
    put(image, 168, 24, 4);
    put_text(image, 184, "@rpath/libz.1.dylib");
}

typedef void image_maker(uint8_t *image);

/* The libraries of a program, and that none cut short is read past its end. */
static void expect_links(image_maker *make, const char *const *names, size_t count)
{
    uint8_t image[IMAGE_SIZE] = {0};
    tb_build_strings links = {0};

    make(image);
    TB_TEST_EXPECT(tb_build_read_links(image, sizeof(image), &links));
    TB_TEST_REQUIRE_UINT(links.count, ==, count);
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_EXPECT_STRING(links.items[index], ==, names[index]);
    }
    tb_build_strings_release(&links);
    for (size_t size = 0; size < sizeof(image); size += 7)
    {
        /* A block of exactly this size, past which a sanitizer sees a read. */
        uint8_t *const cut = (uint8_t *)tb_malloc(size + 1);
        memcpy(cut + 1, image, size);
        tb_build_strings some = {0};
        if (size < 512)
        {
            TB_TEST_EXPECT(make == make_macos || !tb_build_read_links(cut + 1, size, &some));
        }
        else
        {
            (void)tb_build_read_links(cut + 1, size, &some);
        }
        tb_build_strings_release(&some);
        tb_free(cut);
    }
}

TB_TEST(build_links, a_windows_program_names_its_imports_and_delayed_ones)
{
    static const char *const names[] = {"KERNEL32.dll", "zlib1.dll", "d3d12.dll"};
    expect_links(make_windows, names, TB_TEST_COUNT_OF(names));
}

TB_TEST(build_links, a_linux_program_names_what_it_needs)
{
    static const char *const names[] = {"libc.so.6", "libz.so.1"};
    expect_links(make_linux, names, TB_TEST_COUNT_OF(names));
}

TB_TEST(build_links, a_macos_program_names_its_libraries)
{
    static const char *const names[] = {"/usr/lib/libSystem.B.dylib", "@rpath/libz.1.dylib"};
    expect_links(make_macos, names, TB_TEST_COUNT_OF(names));
}

/* A section of needed versions, and the names of its versions: one library with two of
 * glibc's, and one with a version of its own. */
static void put_versions(uint8_t *image, const char *older, const char *newer)
{
    put(image, 40, 832, 8);
    put(image, 60, 2, 2);
    put(image, 832 + 4, 0x6FFFFFFE, 4);
    put(image, 832 + 24, 640, 8);
    put(image, 832 + 40, 1, 4);
    put(image, 832 + 44, 2, 4);
    put(image, 832 + 64 + 4, 3, 4);
    put(image, 832 + 64 + 24, 768, 8);
    put(image, 640 + 2, 2, 2);
    put(image, 640 + 8, 16, 4);
    put(image, 640 + 12, 48, 4);
    put(image, 656 + 8, 1, 4);
    put(image, 656 + 12, 16, 4);
    put(image, 672 + 8, 20, 4);
    put(image, 688 + 2, 1, 2);
    put(image, 688 + 8, 16, 4);
    put(image, 704 + 8, 40, 4);
    put_text(image, 768 + 1, newer);
    put_text(image, 768 + 20, older);
    put_text(image, 768 + 40, "GCC_3.0");
}

TB_TEST(build_links, a_linux_program_needs_the_newest_glibc_of_its_functions)
{
    uint8_t image[IMAGE_SIZE] = {0};
    uint32_t minor = 1;

    make_linux(image);
    TB_TEST_EXPECT(tb_build_read_glibc(image, sizeof(image), &minor));
    TB_TEST_EXPECT_UINT(minor, ==, 0);
    put_versions(image, "GLIBC_2.2.5", "GLIBC_2.34");
    TB_TEST_EXPECT(tb_build_read_glibc(image, sizeof(image), &minor));
    TB_TEST_EXPECT_UINT(minor, ==, 34);
    put_versions(image, "GLIBC_2.35", "GLIBC_2.4");
    TB_TEST_EXPECT(tb_build_read_glibc(image, sizeof(image), &minor));
    TB_TEST_EXPECT_UINT(minor, ==, 35);
    /* The last of what is read is where the names are, 32 bytes into the second section. */
    for (size_t size = 1; size < 832 + 64 + 32; size += 7)
    {
        /* A block of exactly this size, past which a sanitizer sees a read. */
        uint8_t *const cut = (uint8_t *)tb_malloc(size);
        memcpy(cut, image, size);
        TB_TEST_EXPECT(!tb_build_read_glibc(cut, size, &minor));
        TB_TEST_EXPECT_UINT(minor, ==, 0);
        tb_free(cut);
    }
}

TB_TEST(build_links, another_systems_program_needs_no_glibc)
{
    uint8_t image[IMAGE_SIZE] = {0};
    uint32_t minor = 1;

    make_windows(image);
    TB_TEST_EXPECT(tb_build_read_glibc(image, sizeof(image), &minor));
    TB_TEST_EXPECT_UINT(minor, ==, 0);
}

/* Whether a program is seen to have symbols. */
static bool has_symbols(const uint8_t *image)
{
    bool symbols = false;

    TB_TEST_EXPECT(tb_build_read_symbols(image, IMAGE_SIZE, &symbols));
    return symbols;
}

TB_TEST(build_links, a_windows_program_with_symbols_names_their_file)
{
    uint8_t image[IMAGE_SIZE] = {0};

    make_windows(image);
    TB_TEST_EXPECT(!has_symbols(image));
    /* Two entries: how it was optimized, and the file. */
    put(image, 88 + 112 + 8 * 6, 0x2180, 4);
    put(image, 88 + 112 + 8 * 6 + 4, 56, 4);
    put(image, 512 + 384 + 12, 13, 4);
    TB_TEST_EXPECT(!has_symbols(image));
    put(image, 512 + 384 + 28 + 12, 2, 4);
    TB_TEST_EXPECT(has_symbols(image));
}

TB_TEST(build_links, a_linux_program_with_symbols_has_a_table_of_them)
{
    uint8_t image[IMAGE_SIZE] = {0};

    make_linux(image);
    TB_TEST_EXPECT(!has_symbols(image));
    /* The dynamic symbols, which a stripped program keeps, and the others. */
    put(image, 40, 832, 8);
    put(image, 60, 2, 2);
    put(image, 832 + 4, 11, 4);
    TB_TEST_EXPECT(!has_symbols(image));
    put(image, 832 + 64 + 4, 2, 4);
    TB_TEST_EXPECT(has_symbols(image));
}

TB_TEST(build_links, a_macos_program_with_symbols_has_a_debuggers)
{
    uint8_t image[IMAGE_SIZE] = {0};

    make_macos(image);
    TB_TEST_EXPECT(!has_symbols(image));
    /* A symbol another program may ask for, and one that says where a source is. */
    put(image, 16, 4, 4);
    put(image, 216, 2, 4);
    put(image, 220, 24, 4);
    put(image, 224, 512, 4);
    put(image, 228, 2, 4);
    put(image, 512 + 4, 0x0F, 1);
    TB_TEST_EXPECT(!has_symbols(image));
    put(image, 512 + 16 + 4, 0x64, 1);
    TB_TEST_EXPECT(has_symbols(image));
}

TB_TEST(build_links, symbols_are_not_read_past_the_end)
{
    static image_maker *const makers[] = {make_windows, make_linux, make_macos};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(makers); index++)
    {
        uint8_t image[IMAGE_SIZE] = {0};
        bool symbols = true;

        makers[index](image);
        /* Each table's place, set to the last bytes of the file. */
        put(image, 88 + 112 + 8 * 6, 0x21F8, index == 0 ? 4 : 0);
        put(image, 88 + 112 + 8 * 6 + 4, 280, index == 0 ? 4 : 0);
        put(image, 40, IMAGE_SIZE - 8, index == 1 ? 8 : 0);
        put(image, 60, 3, index == 1 ? 2 : 0);
        put(image, 16, 9, index == 2 ? 4 : 0);
        TB_TEST_CONTEXT("program %zu", index);
        TB_TEST_EXPECT(!tb_build_read_symbols(image, sizeof(image), &symbols));
        TB_TEST_EXPECT(!symbols);
    }
}

TB_TEST(build_links, what_is_not_a_program_is_refused)
{
    uint8_t image[IMAGE_SIZE] = {0};
    tb_build_strings links = {0};

    TB_TEST_EXPECT(!tb_build_read_links(image, sizeof(image), &links));
    TB_TEST_EXPECT(!tb_build_read_links(NULL, 0, &links));
    bool symbols = true;
    TB_TEST_EXPECT(!tb_build_read_symbols(image, sizeof(image), &symbols));
    TB_TEST_EXPECT(!symbols);
    /* A program for 32 bits, and commands that have no size and so never end. */
    make_windows(image);
    put(image, 88, 0x10B, 2);
    TB_TEST_EXPECT(!tb_build_read_links(image, sizeof(image), &links));
    memset(image, 0, sizeof(image));
    make_macos(image);
    put(image, 16, UINT32_MAX, 4);
    put(image, 36, 0, 4);
    TB_TEST_EXPECT(!tb_build_read_links(image, sizeof(image), &links));
    TB_TEST_EXPECT_UINT(links.count, ==, 0u);
    tb_build_strings_release(&links);
}

TB_TEST(build_links, a_systems_own_libraries_are_told_from_the_rest)
{
    static const char *const own[] = {"KERNEL32.dll", "api-ms-win-core-synch-l1-2-0.dll",
                                      "libc.so.6", "ld-linux-x86-64.so.2",
                                      "/System/Library/Frameworks/Metal.framework/Metal"};
    /* Visual C++'s runtime comes with a redistributable, not with Windows. */
    static const char *const others[] = {
        "VCRUNTIME140.dll", "api-ms-win-crt-runtime-l1-1-0.dll", "libz.so.1",
        "libgcc_s.so.1",    "/opt/homebrew/lib/libz.dylib",      "@rpath/libz.dylib"};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(own); index++)
    {
        if (!tb_build_link_is_system(own[index]))
        {
            TB_TEST_FAIL("%s is a system's own", own[index]);
        }
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(others); index++)
    {
        if (tb_build_link_is_system(others[index]))
        {
            TB_TEST_FAIL("%s is no system's own", others[index]);
        }
    }
}
