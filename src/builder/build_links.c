/* The import tables of the three systems' programs (build_links.h). A file is
 * whatever a compiler wrote, so each place it names is checked against its size. */
#include "build_links.h"

#include "badger/fmt.h"
#include "badger/str.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* What of Windows a program is linked to, without its extension; Windows has had
 * each since long before Windows 10. Redistributables, such as Visual C++'s
 * runtime, are not among them. */
static const char *const tb_build_windows_libraries[] = {
    "advapi32", "bcrypt",   "cfgmgr32", "combase", "comctl32", "comdlg32", "crypt32",  "d3d11",
    "d3d12",    "dbghelp",  "dinput8",  "dwmapi",  "dxgi",     "gdi32",    "hid",      "imm32",
    "iphlpapi", "kernel32", "mf",       "mfplat",  "ntdll",    "ole32",    "oleaut32", "opengl32",
    "propsys",  "psapi",    "rpcrt4",   "secur32", "setupapi", "shcore",   "shell32",  "shlwapi",
    "user32",   "userenv",  "uxtheme",  "version", "winhttp",  "wininet",  "winmm",    "ws2_32"};
/* The C library's, which glibc before 2.34 kept apart, and its loader. */
static const char *const tb_build_linux_libraries[] = {
    "libc.so.6", "libm.so.6", "libpthread.so.0", "libdl.so.2", "librt.so.1", "ld-linux"};
/* Where macOS keeps its own. */
static const char *const tb_build_macos_directories[] = {"/usr/lib/", "/System/Library/"};

#define TB_BUILD_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* A program's bytes, and whether a place outside of them was asked for. */
typedef struct tb_build_image
{
    const uint8_t *bytes;
    size_t size;
    bool good;
} tb_build_image;

/* A little-endian number of `width` bytes; 0, and the image is not good, where
 * there are none. */
static uint64_t tb_build_number(tb_build_image *image, uint64_t at, size_t width)
{
    uint64_t value = 0;

    if (at > image->size || image->size - at < width)
    {
        image->good = false;
        return 0;
    }
    for (size_t index = 0; index < width; index++)
    {
        value |= (uint64_t)image->bytes[at + index] << (8 * index);
    }
    return value;
}

/* Adds the terminated text at a place. */
static void tb_build_add_name(tb_build_image *image, uint64_t at, tb_build_strings *links)
{
    const uint8_t *const end = (const uint8_t *)(at < image->size ? memchr(image->bytes + at, '\0',
                                                                           image->size - (size_t)at)
                                                                  : NULL);

    if (end == NULL)
    {
        image->good = false;
        return;
    }
    tb_build_strings_push(links, (const char *)image->bytes + at);
}

/* ---------------------------------------------------------------------------
 * Windows: the import and the delay-import tables of a PE32+ file.
 * ------------------------------------------------------------------------- */

typedef struct tb_build_sections
{
    uint64_t at;
    size_t count;
} tb_build_sections;

/* Where in the file what is loaded at an address is. */
static uint64_t tb_build_pe_offset(tb_build_image *image, const tb_build_sections *sections,
                                   uint64_t address)
{
    for (size_t index = 0; index < sections->count; index++)
    {
        const uint64_t section = sections->at + 40 * index;
        const uint64_t loaded = tb_build_number(image, section + 8, 4);
        const uint64_t start = tb_build_number(image, section + 12, 4);
        const uint64_t stored = tb_build_number(image, section + 16, 4);
        if (address >= start && address - start < (loaded > stored ? loaded : stored))
        {
            return tb_build_number(image, section + 20, 4) + (address - start);
        }
    }
    image->good = false;
    return 0;
}

/* Reads where a PE32+ file's optional header is, and its sections. */
static bool tb_build_open_pe(tb_build_image *image, uint64_t *optional, tb_build_sections *sections)
{
    const uint64_t header = tb_build_number(image, 0x3C, 4);

    *optional = header + 24;
    sections->at = *optional + tb_build_number(image, header + 20, 2);
    sections->count = (size_t)tb_build_number(image, header + 6, 2);
    if (tb_build_number(image, header, 4) != 0x4550u ||
        tb_build_number(image, *optional, 2) != 0x20Bu)
    {
        image->good = false;
    }
    return image->good;
}

static void tb_build_read_pe(tb_build_image *image, tb_build_strings *links)
{
    /* Each table: its place among the directories, the size of an entry, and where
     * in an entry the address of the library's name is. */
    static const struct
    {
        uint32_t directory;
        uint32_t entry;
        uint32_t name;
    } tables[] = {{1, 20, 12}, {13, 32, 4}};
    uint64_t optional = 0;
    tb_build_sections sections = {0};

    if (!tb_build_open_pe(image, &optional, &sections))
    {
        return;
    }
    for (size_t index = 0; index < TB_BUILD_COUNT_OF(tables); index++)
    {
        const uint64_t table =
            tb_build_number(image, optional + 112 + 8 * (uint64_t)tables[index].directory, 4);
        if (table == 0)
        {
            continue;
        }
        uint64_t entry = tb_build_pe_offset(image, &sections, table);
        uint64_t name = tb_build_number(image, entry + tables[index].name, 4);
        while (image->good && name != 0)
        {
            tb_build_add_name(image, tb_build_pe_offset(image, &sections, name), links);
            entry += tables[index].entry;
            name = tb_build_number(image, entry + tables[index].name, 4);
        }
    }
}

/* An entry of the debug directory that names a file of symbols; the others say how the
 * program was made. */
static bool tb_build_pe_symbols(tb_build_image *image)
{
    uint64_t optional = 0;
    tb_build_sections sections = {0};

    if (!tb_build_open_pe(image, &optional, &sections))
    {
        return false;
    }
    const uint64_t directory = optional + 112 + 8 * 6;
    const uint64_t table = tb_build_number(image, directory, 4);
    const uint64_t count = tb_build_number(image, directory + 4, 4) / 28;
    if (table == 0)
    {
        return false;
    }
    const uint64_t entries = tb_build_pe_offset(image, &sections, table);
    for (uint64_t index = 0; image->good && index < count; index++)
    {
        /* IMAGE_DEBUG_TYPE_CODEVIEW. */
        if (tb_build_number(image, entries + 28 * index + 12, 4) == 2)
        {
            return true;
        }
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * Linux: the needed libraries of a 64-bit ELF file.
 * ------------------------------------------------------------------------- */

/* Where in the file what is loaded at an address is. */
static uint64_t tb_build_elf_offset(tb_build_image *image, uint64_t headers, uint64_t count,
                                    uint64_t address)
{
    for (uint64_t index = 0; index < count; index++)
    {
        const uint64_t segment = headers + 56 * index;
        const uint64_t start = tb_build_number(image, segment + 16, 8);
        const bool loaded = tb_build_number(image, segment, 4) == 1;
        if (loaded && address >= start && address - start < tb_build_number(image, segment + 32, 8))
        {
            return tb_build_number(image, segment + 8, 8) + (address - start);
        }
    }
    image->good = false;
    return 0;
}

static void tb_build_read_elf(tb_build_image *image, tb_build_strings *links)
{
    const uint64_t headers = tb_build_number(image, 32, 8);
    const uint64_t count = tb_build_number(image, 56, 2);
    uint64_t dynamic = 0;
    uint64_t entries = 0;
    uint64_t names = 0;

    /* 64-bit, and little-endian. */
    if (tb_build_number(image, 4, 2) != 0x0102u)
    {
        image->good = false;
        return;
    }
    for (uint64_t index = 0; image->good && index < count; index++)
    {
        if (tb_build_number(image, headers + 56 * index, 4) == 2)
        {
            dynamic = tb_build_number(image, headers + 56 * index + 8, 8);
            entries = tb_build_number(image, headers + 56 * index + 32, 8) / 16;
        }
    }
    /* The table of names is one of the entries, and may follow what names use it. */
    for (uint64_t index = 0; image->good && index < entries; index++)
    {
        if (tb_build_number(image, dynamic + 16 * index, 8) == 5)
        {
            names = tb_build_elf_offset(image, headers, count,
                                        tb_build_number(image, dynamic + 16 * index + 8, 8));
        }
    }
    for (uint64_t index = 0; image->good && index < entries; index++)
    {
        const uint64_t kind = tb_build_number(image, dynamic + 16 * index, 8);
        if (kind == 0)
        {
            break;
        }
        if (kind == 1)
        {
            const uint64_t name = tb_build_number(image, dynamic + 16 * index + 8, 8);
            tb_build_add_name(image, names + name, links);
        }
    }
}

/* A section that is a symbol table, which strip removes with all else of a debugger's. */
static bool tb_build_elf_symbols(tb_build_image *image)
{
    const uint64_t sections = tb_build_number(image, 40, 8);
    const uint64_t count = tb_build_number(image, 60, 2);

    if (tb_build_number(image, 4, 2) != 0x0102u)
    {
        image->good = false;
    }
    for (uint64_t index = 0; image->good && index < count; index++)
    {
        /* SHT_SYMTAB. */
        if (tb_build_number(image, sections + 64 * index + 4, 4) == 2)
        {
            return true;
        }
    }
    return false;
}

/* The number of "GLIBC_2.34" after its "GLIBC_2.", at a place; 0 for another name. */
static uint32_t tb_build_glibc_minor(tb_build_image *image, uint64_t at)
{
    static const char prefix[] = "GLIBC_2.";
    uint32_t minor = 0;

    for (size_t index = 0; index < sizeof(prefix) - 1; index++)
    {
        if (tb_build_number(image, at + index, 1) != (uint64_t)prefix[index])
        {
            return 0;
        }
    }
    at += sizeof(prefix) - 1;
    for (uint64_t digit = tb_build_number(image, at, 1);
         digit >= '0' && digit <= '9' && minor < 1000; digit = tb_build_number(image, at, 1))
    {
        minor = 10 * minor + (uint32_t)(digit - '0');
        at++;
    }
    return minor;
}

/* The newest version among those a section of needed versions names, whose names are at
 * `names`. Each library has an entry, and each of its versions one after that. */
static uint32_t tb_build_elf_newest(tb_build_image *image, uint64_t section, uint64_t names)
{
    const uint64_t libraries = tb_build_number(image, section + 44, 4);
    uint64_t library = tb_build_number(image, section + 24, 8);
    uint32_t newest = 0;

    for (uint64_t index = 0; image->good && index < libraries; index++)
    {
        const uint64_t count = tb_build_number(image, library + 2, 2);
        uint64_t version = library + tb_build_number(image, library + 8, 4);
        for (uint64_t each = 0; image->good && each < count; each++)
        {
            const uint32_t minor =
                tb_build_glibc_minor(image, names + tb_build_number(image, version + 8, 4));
            newest = minor > newest ? minor : newest;
            version += tb_build_number(image, version + 12, 4);
        }
        library += tb_build_number(image, library + 12, 4);
    }
    return newest;
}

bool tb_build_read_glibc(const uint8_t *bytes, size_t size, uint32_t *minor)
{
    tb_build_image image = {bytes, size, true};
    uint32_t newest = 0;

    *minor = 0;
    if (tb_build_number(&image, 0, 4) != 0x464C457Fu)
    {
        return image.good;
    }
    const uint64_t sections = tb_build_number(&image, 40, 8);
    const uint64_t count = tb_build_number(&image, 60, 2);
    if (tb_build_number(&image, 4, 2) != 0x0102u)
    {
        image.good = false;
    }
    for (uint64_t index = 0; image.good && index < count; index++)
    {
        const uint64_t section = sections + 64 * index;
        /* SHT_GNU_verneed, which says which section has its names. */
        if (tb_build_number(&image, section + 4, 4) == 0x6FFFFFFEu)
        {
            const uint64_t strings = sections + 64 * tb_build_number(&image, section + 40, 4);
            newest = tb_build_elf_newest(&image, section, tb_build_number(&image, strings + 24, 8));
        }
    }
    *minor = image.good ? newest : 0;
    return image.good;
}

/* ---------------------------------------------------------------------------
 * macOS: the library commands of a 64-bit Mach-O file.
 * ------------------------------------------------------------------------- */

static void tb_build_read_mach_o(tb_build_image *image, tb_build_strings *links)
{
    const uint64_t count = tb_build_number(image, 16, 4);
    uint64_t command = 32;

    for (uint64_t index = 0; image->good && index < count; index++)
    {
        const uint64_t kind = tb_build_number(image, command, 4);
        const uint64_t size = tb_build_number(image, command + 4, 4);
        /* LC_LOAD_DYLIB, _WEAK_DYLIB, _REEXPORT_DYLIB, LAZY_LOAD_DYLIB and
         * _UPWARD_DYLIB. */
        if (kind == 0xCu || kind == 0x80000018u || kind == 0x8000001Fu || kind == 0x20u ||
            kind == 0x80000023u)
        {
            tb_build_add_name(image, command + tb_build_number(image, command + 8, 4), links);
        }
        if (size < 8)
        {
            image->good = false;
        }
        command += size;
    }
}

/* A symbol that is a debugger's, among those of one symbol table command. */
static bool tb_build_mach_o_table_symbols(tb_build_image *image, uint64_t command)
{
    const uint64_t symbols = tb_build_number(image, command + 8, 4);
    const uint64_t count = tb_build_number(image, command + 12, 4);

    for (uint64_t index = 0; image->good && index < count; index++)
    {
        /* N_STAB. */
        if ((tb_build_number(image, symbols + 16 * index + 4, 1) & 0xE0u) != 0)
        {
            return true;
        }
    }
    return false;
}

static bool tb_build_mach_o_symbols(tb_build_image *image)
{
    const uint64_t count = tb_build_number(image, 16, 4);
    uint64_t command = 32;

    for (uint64_t index = 0; image->good && index < count; index++)
    {
        const uint64_t size = tb_build_number(image, command + 4, 4);
        /* LC_SYMTAB. */
        if (tb_build_number(image, command, 4) == 2)
        {
            return tb_build_mach_o_table_symbols(image, command);
        }
        if (size < 8)
        {
            image->good = false;
        }
        command += size;
    }
    return false;
}

bool tb_build_read_symbols(const uint8_t *bytes, size_t size, bool *symbols)
{
    tb_build_image image = {bytes, size, true};
    const uint64_t magic = tb_build_number(&image, 0, 4);
    bool found = false;

    if ((magic & 0xFFFFu) == 0x5A4Du)
    {
        found = tb_build_pe_symbols(&image);
    }
    else if (magic == 0x464C457Fu)
    {
        found = tb_build_elf_symbols(&image);
    }
    else if (magic == 0xFEEDFACFu)
    {
        found = tb_build_mach_o_symbols(&image);
    }
    else
    {
        image.good = false;
    }
    *symbols = image.good && found;
    return image.good;
}

bool tb_build_read_links(const uint8_t *bytes, size_t size, tb_build_strings *links)
{
    tb_build_image image = {bytes, size, true};
    const uint64_t magic = tb_build_number(&image, 0, 4);

    if ((magic & 0xFFFFu) == 0x5A4Du)
    {
        tb_build_read_pe(&image, links);
    }
    else if (magic == 0x464C457Fu)
    {
        tb_build_read_elf(&image, links);
    }
    else if (magic == 0xFEEDFACFu)
    {
        tb_build_read_mach_o(&image, links);
    }
    else
    {
        image.good = false;
    }
    return image.good;
}

bool tb_build_link_is_system(const char *name)
{
    for (size_t index = 0; index < TB_BUILD_COUNT_OF(tb_build_macos_directories); index++)
    {
        if (tb_str_starts_with(name, tb_build_macos_directories[index]))
        {
            return true;
        }
    }
    for (size_t index = 0; index < TB_BUILD_COUNT_OF(tb_build_linux_libraries); index++)
    {
        if (tb_str_starts_with(name, tb_build_linux_libraries[index]))
        {
            return true;
        }
    }
    /* Windows' names are without case. */
    const tb_text lower = tb_text_lower(NULL, tb_text_from_cstr(name));
    /* The API sets, which Windows maps to its own libraries. */
    bool found = tb_text_starts_with(lower, TB_TEXT("api-ms-win-core-")) ||
                 tb_text_starts_with(lower, TB_TEXT("ext-ms-win-"));
    for (size_t index = 0; !found && index < TB_BUILD_COUNT_OF(tb_build_windows_libraries); index++)
    {
        char *const library = tb_fmt_string(NULL, "%s.dll", tb_build_windows_libraries[index]);
        found = tb_text_equal(lower, tb_text_from_cstr(library));
        tb_str_free(NULL, library);
    }
    tb_text_free(NULL, lower);
    return found;
}
