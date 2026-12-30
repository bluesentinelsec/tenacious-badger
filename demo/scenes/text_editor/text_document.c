/* The text editor demo's documents: see text_document.h. */
#include "text_document.h"

#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/gui.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <string.h>

static char text_lower(char letter)
{
    return letter >= 'A' && letter <= 'Z' ? (char)(letter - 'A' + 'a') : letter;
}

/* Whether a path's extension is one given, letters in either case alike. */
static bool text_extension_is(tb_path_view extension, const char *wanted)
{
    const size_t length = tb_str_length(wanted);

    if (extension.length != length)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        if (text_lower(extension.data[index]) != wanted[index])
        {
            return false;
        }
    }
    return true;
}

text_language text_language_of(const char *path)
{
    tb_path_parts parts = TB_ZERO;

    if (path == NULL ||
        tb_path_parse(tb_fs_native_style(), TB_LITERAL(tb_path_view){path, tb_str_length(path)},
                      &parts) != TB_PATH_OK)
    {
        return TEXT_LANGUAGE_PLAIN;
    }
    if (text_extension_is(parts.extension, ".c") || text_extension_is(parts.extension, ".h"))
    {
        return TEXT_LANGUAGE_C;
    }
    if (text_extension_is(parts.extension, ".json"))
    {
        return TEXT_LANGUAGE_JSON;
    }
    return TEXT_LANGUAGE_PLAIN;
}

const char *text_language_name(text_language language)
{
    switch (language)
    {
    case TEXT_LANGUAGE_C:
        return "C";
    case TEXT_LANGUAGE_JSON:
        return "JSON";
    case TEXT_LANGUAGE_PLAIN:
    case TEXT_LANGUAGE_COUNT:
        break;
    }
    return "Plain text";
}

/* Why a file was not read or written, as a person is told. */
static const char *text_fs_reason(tb_fs_result result)
{
    switch (result)
    {
    case TB_FS_NOT_FOUND:
        return "it is not there";
    case TB_FS_ACCESS:
        return "it may not be opened";
    case TB_FS_IS_DIRECTORY:
        return "it is a folder";
    case TB_FS_NO_SPACE:
        return "the disk is full";
    case TB_FS_TOO_LARGE:
        return "it is too large to edit here";
    case TB_FS_OK:
    case TB_FS_EXISTS:
    case TB_FS_NOT_DIRECTORY:
    case TB_FS_NOT_EMPTY:
    case TB_FS_INVALID:
    case TB_FS_BUFFER_TOO_SMALL:
    case TB_FS_NO_MEMORY:
    case TB_FS_OS_ERROR:
    case TB_FS_END:
        break;
    }
    return "the system refused";
}

bool text_file_read(const char *path, text_file *file, char *reason, size_t reason_capacity)
{
    tb_fs_buffer bytes = {0};
    size_t bad = 0;
    size_t kept = 0;
    bool crlf = false;
    const tb_fs_result result = tb_fs_read_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)},
                                                NULL, TEXT_FILE_LIMIT, &bytes);

    *file = TB_LITERAL(text_file){0};
    if (result != TB_FS_OK)
    {
        (void)tb_fmt_buffer(reason, reason_capacity, "The file was not opened: %s.",
                            text_fs_reason(result));
        return false;
    }
    const char *const read = (const char *)bytes.data;
    if (memchr(read, '\0', bytes.length) != NULL || !tb_utf8_validate(read, bytes.length, &bad))
    {
        (void)tb_fmt_buffer(reason, reason_capacity,
                            "The file was not opened: it is not UTF-8 text.");
        tb_fs_buffer_free(&bytes);
        return false;
    }
    /* A "\r" before a "\n" is the line ending's, and is left out. */
    char *const text = (char *)tb_malloc(bytes.length + 1);
    for (size_t index = 0; index < bytes.length; index++)
    {
        if (read[index] == '\r' && index + 1 < bytes.length && read[index + 1] == '\n')
        {
            crlf = true;
            continue;
        }
        text[kept] = read[index];
        kept++;
    }
    text[kept] = '\0';
    tb_fs_buffer_free(&bytes);
    *file = TB_LITERAL(text_file){.text = text, .length = kept, .crlf = crlf};
    return true;
}

bool text_file_write(const char *path, const char *text, size_t length, bool crlf, char *reason,
                     size_t reason_capacity)
{
    const tb_path_view target = {path, tb_str_length(path)};
    char *converted = NULL;
    const char *bytes = text;
    size_t count = length;

    if (crlf)
    {
        size_t lines = 0;
        for (size_t index = 0; index < length; index++)
        {
            lines += text[index] == '\n' ? 1u : 0u;
        }
        converted = (char *)tb_malloc(length + lines + 1);
        count = 0;
        for (size_t index = 0; index < length; index++)
        {
            if (text[index] == '\n')
            {
                converted[count] = '\r';
                count++;
            }
            converted[count] = text[index];
            count++;
        }
        bytes = converted;
    }
    const tb_fs_result result = tb_fs_replace_file(target, bytes, count);
    tb_free(converted);
    if (result != TB_FS_OK)
    {
        (void)tb_fmt_buffer(reason, reason_capacity, "The file was not saved: %s.",
                            text_fs_reason(result));
        return false;
    }
    return true;
}

void text_file_free(text_file *file)
{
    tb_free(file->text);
    *file = TB_LITERAL(text_file){0};
}

void text_document_title(const char *path, int32_t number, bool modified, char *title,
                         size_t capacity)
{
    const char *const mark = modified ? "* " : "";
    tb_path_parts parts = TB_ZERO;

    if (path != NULL && path[0] != '\0' &&
        tb_path_parse(tb_fs_native_style(), TB_LITERAL(tb_path_view){path, tb_str_length(path)},
                      &parts) == TB_PATH_OK &&
        parts.name.length > 0)
    {
        (void)tb_fmt_buffer(title, capacity, "%s%.*s", mark, (int)parts.name.length,
                            parts.name.data);
        return;
    }
    (void)tb_fmt_buffer(title, capacity, "%suntitled %d", mark, (int)number);
}

static uint32_t text_search_flags(const text_search *search)
{
    return (search->match_case ? 0u : (uint32_t)TB_GUI_FIND_IGNORE_CASE) |
           (search->whole_word ? (uint32_t)TB_GUI_FIND_WHOLE_WORD : 0u);
}

size_t text_count_matches(const char *text, size_t length, const char *needle,
                          const text_search *search)
{
    const tb_text all = tb_text_make(text, length);
    const tb_text wanted = tb_text_from_cstr(needle);
    const uint32_t flags = text_search_flags(search);
    size_t count = 0;
    size_t from = 0;

    for (;;)
    {
        const size_t found = tb_gui_find_text(all, wanted, from, flags);
        if (found == SIZE_MAX)
        {
            return count;
        }
        count++;
        from = found + wanted.length;
    }
}

char *text_replace_all(const char *text, size_t length, const char *needle, const char *replacement,
                       const text_search *search, size_t *new_length, size_t *replaced)
{
    const tb_text all = tb_text_make(text, length);
    const tb_text wanted = tb_text_from_cstr(needle);
    const size_t put = tb_str_length(replacement);
    const uint32_t flags = text_search_flags(search);
    const size_t count = text_count_matches(text, length, needle, search);
    size_t from = 0;
    size_t written = 0;

    *replaced = count;
    *new_length = 0;
    if (count == 0)
    {
        return NULL;
    }
    /* Every match gives up the needle's bytes and takes the replacement's. */
    char *const result = (char *)tb_malloc(length - count * wanted.length + count * put + 1);
    for (;;)
    {
        const size_t found = tb_gui_find_text(all, wanted, from, flags);
        const size_t until = found == SIZE_MAX ? length : found;
        memcpy(result + written, text + from, until - from);
        written += until - from;
        if (found == SIZE_MAX)
        {
            break;
        }
        memcpy(result + written, replacement, put);
        written += put;
        from = found + wanted.length;
    }
    result[written] = '\0';
    *new_length = written;
    return result;
}
