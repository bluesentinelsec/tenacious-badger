/* A file's bytes made UTF-8: what encoding they are in, and the conversion. */
#include "xml_internal.h"

#include "badger/assert.h"
#include "badger/utf8.h"

#include <string.h>

#define TB_XML_HIGH_FIRST 0xD800u
#define TB_XML_LOW_FIRST 0xDC00u
#define TB_XML_LOW_LAST 0xDFFFu

static bool tb_xml_begins(const unsigned char *bytes, size_t length, const char *with, size_t count)
{
    return length >= count && memcmp(bytes, with, count) == 0;
}

static bool tb_xml_is_utf32(const unsigned char *bytes, size_t length)
{
    return tb_xml_begins(bytes, length, "\xFF\xFE\0\0", 4) ||
           tb_xml_begins(bytes, length, "\0\0\xFE\xFF", 4) ||
           tb_xml_begins(bytes, length, "<\0\0\0", 4) || tb_xml_begins(bytes, length, "\0\0\0<", 4);
}

/* The encoding of a file, and the bytes of its byte order mark. */
static tb_xml_encoding tb_xml_detect(const unsigned char *bytes, size_t length, size_t *mark)
{
    *mark = 0;
    if (tb_xml_begins(bytes, length, "\xFF\xFE", 2))
    {
        *mark = 2;
        return TB_XML_UTF16LE;
    }
    if (tb_xml_begins(bytes, length, "\xFE\xFF", 2))
    {
        *mark = 2;
        return TB_XML_UTF16BE;
    }
    if (tb_xml_begins(bytes, length, "<\0", 2))
    {
        return TB_XML_UTF16LE;
    }
    if (tb_xml_begins(bytes, length, "\0<", 2))
    {
        return TB_XML_UTF16BE;
    }
    if (tb_xml_begins(bytes, length, "\xEF\xBB\xBF", 3))
    {
        *mark = 3;
    }
    return TB_XML_UTF8;
}

static uint32_t tb_xml_unit(const unsigned char *bytes, size_t index, bool big)
{
    const uint32_t first = bytes[index * 2];
    const uint32_t second = bytes[index * 2 + 1];
    return big ? (first << 8 | second) : (second << 8 | first);
}

/* The character at `*index`, moving past it; false for half of a surrogate pair. */
static bool tb_xml_next_scalar(const unsigned char *bytes, size_t units, bool big, size_t *index,
                               uint32_t *scalar)
{
    const uint32_t unit = tb_xml_unit(bytes, *index, big);
    uint32_t low = 0;
    *index += 1;
    *scalar = unit;
    if (unit < TB_XML_HIGH_FIRST || unit > TB_XML_LOW_LAST)
    {
        return true;
    }
    if (unit >= TB_XML_LOW_FIRST || *index >= units)
    {
        return false;
    }
    low = tb_xml_unit(bytes, *index, big);
    if (low < TB_XML_LOW_FIRST || low > TB_XML_LOW_LAST)
    {
        return false;
    }
    *index += 1;
    *scalar = 0x10000u + ((unit - TB_XML_HIGH_FIRST) << 10) + (low - TB_XML_LOW_FIRST);
    return true;
}

/* Write UTF-16 as UTF-8, or only count its bytes when `output` is NULL. False
 * where a character is broken, with what was written before it. */
static bool tb_xml_convert(const unsigned char *bytes, size_t units, bool big, char *output,
                           size_t capacity, size_t *written)
{
    size_t index = 0;
    *written = 0;
    while (index < units)
    {
        uint32_t scalar = 0;
        if (!tb_xml_next_scalar(bytes, units, big, &index, &scalar))
        {
            return false;
        }
        if (output != NULL)
        {
            *written += tb_utf8_encode(scalar, output + *written, capacity - *written);
        }
        else
        {
            *written += tb_utf8_encoded_size(scalar);
        }
    }
    return true;
}

static tb_xml_result tb_xml_refuse(tb_xml_error *error, tb_xml_result result, tb_text text,
                                   size_t offset, const char *reason)
{
    const tb_text nothing = TB_ZERO;
    if (error != NULL)
    {
        tb_xml_describe(error, result, text, offset, reason, nothing);
    }
    return result;
}

/* Room for a text in the arena, or why there is none. */
static tb_xml_result tb_xml_make_room(tb_arena *arena, size_t length, size_t max_length,
                                      char **room, tb_xml_error *error)
{
    const tb_text nothing = TB_ZERO;
    if (length > max_length)
    {
        return tb_xml_refuse(error, TB_XML_TOO_LARGE, nothing, 0,
                             "the text is longer than the limit");
    }
    *room = (char *)tb_arena_try_alloc(arena, length == 0 ? 1 : length, 1);
    if (*room == NULL)
    {
        return tb_xml_refuse(error, TB_XML_NO_MEMORY, nothing, 0, "out of memory");
    }
    return TB_XML_OK;
}

/* Whether what comes before the bytes that are wrong says that the file is in
 * an encoding that is not read, which is then the error to report. */
static bool tb_xml_names_another_encoding(tb_text sound, tb_xml_error *error)
{
    tb_xml_reader *reader = NULL;
    tb_xml_token token = TB_ZERO;
    bool named = false;
    if (tb_xml_reader_create(sound, NULL, NULL, &reader) != TB_XML_OK)
    {
        return false;
    }
    named = tb_xml_reader_next(reader, &token) == TB_XML_UNSUPPORTED;
    if (named && error != NULL)
    {
        tb_xml_reader_error(reader, error);
    }
    tb_xml_reader_destroy(reader);
    return named;
}

static tb_xml_result tb_xml_decode_utf8(const unsigned char *bytes, size_t length,
                                        size_t max_length, tb_arena *arena, tb_text *text,
                                        tb_xml_error *error)
{
    const tb_text source = tb_text_make((const char *)bytes, length);
    size_t wrong = 0;
    char *copy = NULL;
    tb_xml_result result = TB_XML_OK;
    if (length <= max_length && !tb_utf8_validate(source.bytes, length, &wrong))
    {
        if (tb_xml_names_another_encoding(tb_text_sub(source, 0, wrong), error))
        {
            return TB_XML_UNSUPPORTED;
        }
        return tb_xml_refuse(error, TB_XML_BAD_ENCODING, source, wrong, "bytes that are not utf-8");
    }
    result = tb_xml_make_room(arena, length, max_length, &copy, error);
    if (result == TB_XML_OK && length > 0)
    {
        memcpy(copy, bytes, length);
        *text = tb_text_make(copy, length);
    }
    return result;
}

static tb_xml_result tb_xml_decode_utf16(const unsigned char *bytes, size_t length, bool big,
                                         size_t max_length, tb_arena *arena, tb_text *text,
                                         tb_xml_error *error)
{
    const size_t units = length / 2;
    size_t size = 0;
    size_t written = 0;
    char *copy = NULL;
    tb_xml_result result = TB_XML_OK;
    const bool whole = tb_xml_convert(bytes, units, big, NULL, 0, &size) && length % 2 == 0;
    /* A broken text is converted as far as it is sound, to say at which line it breaks. */
    result = tb_xml_make_room(arena, size, max_length, &copy, error);
    if (result != TB_XML_OK)
    {
        return result;
    }
    (void)tb_xml_convert(bytes, units, big, copy, size, &written);
    TB_ASSERT(written == size);
    if (!whole)
    {
        return tb_xml_refuse(error, TB_XML_BAD_ENCODING, tb_text_make(copy, size), size,
                             "bytes that are not utf-16");
    }
    *text = tb_text_make(copy, size);
    return TB_XML_OK;
}

tb_xml_result tb_xml_decode(const void *bytes, size_t length, size_t max_length, tb_arena *arena,
                            tb_text *text, tb_xml_encoding *encoding, tb_xml_error *error)
{
    const unsigned char *const source = (const unsigned char *)bytes;
    const size_t limit = max_length == 0 ? TB_XML_DEFAULT_MAX_LENGTH : max_length;
    const tb_text nothing = TB_ZERO;
    size_t mark = 0;
    tb_xml_encoding found = TB_XML_UTF8;
    TB_ASSERT((bytes != NULL || length == 0) && arena != NULL && text != NULL);
    *text = nothing;
    if (error != NULL)
    {
        memset(error, 0, sizeof(*error));
        error->reason = "";
    }
    if (length == 0)
    {
        if (encoding != NULL)
        {
            *encoding = found;
        }
        return TB_XML_OK;
    }
    if (tb_xml_is_utf32(source, length))
    {
        return tb_xml_refuse(error, TB_XML_UNSUPPORTED, nothing, 0, "utf-32 is not read");
    }
    found = tb_xml_detect(source, length, &mark);
    if (encoding != NULL)
    {
        *encoding = found;
    }
    if (found == TB_XML_UTF8)
    {
        return tb_xml_decode_utf8(source + mark, length - mark, limit, arena, text, error);
    }
    return tb_xml_decode_utf16(source + mark, length - mark, found == TB_XML_UTF16BE, limit, arena,
                               text, error);
}
