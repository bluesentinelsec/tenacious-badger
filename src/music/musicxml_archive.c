/* Compressed scores, `.mxl`: a ZIP archive whose META-INF/container.xml names
 * the file that is the score. */
#include "musicxml_internal.h"

#include "badger/stream.h"
#include "badger/zip.h"

#define TB_MX_CONTAINER TB_TEXT("META-INF/container.xml")
#define TB_MX_MEDIA_TYPE TB_TEXT("application/vnd.recordare.musicxml+xml")
/* A container names a few files. */
#define TB_MX_MAX_CONTAINER ((size_t)1 << 20)

bool tb_mx_is_archive(const void *bytes, size_t length)
{
    /* A file's header, or the end of an archive that holds none. */
    const tb_text text = tb_text_make((const char *)bytes, length);
    return tb_text_starts_with(text, TB_TEXT("PK\x03\x04")) ||
           tb_text_starts_with(text, TB_TEXT("PK\x05\x06"));
}

static tb_musicxml_result tb_mx_fail_zip(tb_musicxml_error *error, tb_zip_result result)
{
    switch (result)
    {
    case TB_ZIP_UNSUPPORTED:
        return tb_mx_fail_file(error, TB_MUSICXML_UNSUPPORTED, TB_MUSICXML_FAULT_ARCHIVE,
                               "the archive is encrypted, or compressed in a way that is not read");
    case TB_ZIP_TOO_LARGE:
        return tb_mx_fail_file(error, TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_LIMIT,
                               "the archive has too many files");
    case TB_ZIP_DUPLICATE_NAME:
        return tb_mx_fail_file(error, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_ARCHIVE,
                               "two files of the archive have one name");
    case TB_ZIP_NO_MEMORY:
        return tb_mx_fail_file(error, TB_MUSICXML_NO_MEMORY, TB_MUSICXML_FAULT_MEMORY,
                               "there is no more memory");
    case TB_ZIP_OK:
    case TB_ZIP_INVALID:
    case TB_ZIP_MALFORMED:
    case TB_ZIP_INPUT_FAILED:
    case TB_ZIP_OUTPUT_FAILED:
        break;
    }
    return tb_mx_fail_file(error, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_ARCHIVE,
                           "the archive is damaged");
}

/* Read a file of an archive whole. Its bytes are the allocator's. */
static tb_musicxml_result tb_mx_extract(tb_zip_archive *archive, tb_text name, size_t max_length,
                                        const tb_allocator *allocator, unsigned char **bytes,
                                        size_t *length, tb_musicxml_error *error)
{
    tb_zip_entry entry = TB_ZERO;
    tb_stream stream = TB_ZERO;
    unsigned char *read = NULL;
    size_t index = 0;
    size_t size = 0;
    tb_zip_result opened = TB_ZIP_OK;
    tb_stream_result result = TB_STREAM_OK;
    if (!tb_zip_find(archive, name.bytes, name.length, &index))
    {
        (void)tb_mx_fail_file(error, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CONTAINER,
                              "the archive has no such file");
        tb_mx_copy(error->value, sizeof(error->value), name);
        return error->result;
    }
    tb_zip_entry_at(archive, index, &entry);
    if (entry.size > max_length)
    {
        return tb_mx_fail_file(error, TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_LIMIT,
                               "a file of the archive is longer than the limit");
    }
    opened = tb_zip_open_entry(archive, index, allocator, &stream);
    if (opened != TB_ZIP_OK)
    {
        return tb_mx_fail_zip(error, opened);
    }
    size = (size_t)entry.size;
    /* An empty file is read too, and has a byte to be read into. */
    read = (unsigned char *)tb_allocator_try_alloc(allocator, size + 1, 1);
    if (read == NULL)
    {
        (void)tb_stream_close(&stream);
        return tb_mx_fail_zip(error, TB_ZIP_NO_MEMORY);
    }
    /* The stream checks the sum of the bytes as the last of them is read. */
    result = tb_stream_read_exact(&stream, read, size);
    (void)tb_stream_close(&stream);
    if (result != TB_STREAM_OK)
    {
        tb_allocator_free(allocator, read, size + 1, 1);
        return tb_mx_fail_zip(error, TB_ZIP_MALFORMED);
    }
    *bytes = read;
    *length = size;
    return TB_MUSICXML_OK;
}

/* The name of the score's file, which the container's first `rootfile` has. */
static tb_musicxml_result tb_mx_find_score(const tb_xml_document *container, tb_text *name,
                                           tb_musicxml_error *error)
{
    const tb_xml_node root = tb_xml_root(container);
    const tb_xml_node files = tb_xml_child(container, root, TB_TEXT("rootfiles"));
    const tb_xml_node file = tb_xml_child(container, files, TB_TEXT("rootfile"));
    tb_text type = TB_ZERO;
    if (!tb_text_equal(tb_xml_name(container, root), TB_TEXT("container")) ||
        file == TB_XML_NO_NODE ||
        !tb_xml_find_attribute(container, file, TB_TEXT("full-path"), name))
    {
        return tb_mx_fail_at(error, container, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CONTAINER,
                             file == TB_XML_NO_NODE ? root : file,
                             "the archive's container names no file");
    }
    if (tb_xml_find_attribute(container, file, TB_TEXT("media-type"), &type) &&
        !tb_text_equal(tb_mx_trim(type), TB_MX_MEDIA_TYPE))
    {
        tb_mx_copy(error->attribute, sizeof(error->attribute), TB_TEXT("media-type"));
        tb_mx_copy(error->value, sizeof(error->value), type);
        tb_mx_copy(error->expected, sizeof(error->expected), TB_MX_MEDIA_TYPE);
        return tb_mx_fail_at(error, container, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_CONTAINER,
                             file, "the first file of the container is not MusicXML");
    }
    *name = tb_mx_trim(*name);
    return TB_MUSICXML_OK;
}

/* Read the container and then the file it names. The arena holds the container meanwhile. */
static tb_musicxml_result tb_mx_unpack_with(tb_zip_archive *archive, size_t max_length,
                                            const tb_allocator *allocator, tb_arena *arena,
                                            unsigned char **bytes, size_t *length,
                                            tb_musicxml_error *error)
{
    const tb_xml_document *container = NULL;
    unsigned char *text = NULL;
    size_t text_length = 0;
    tb_text name = TB_ZERO;
    tb_musicxml_result result = tb_mx_extract(archive, TB_MX_CONTAINER, TB_MX_MAX_CONTAINER,
                                              allocator, &text, &text_length, error);
    if (result != TB_MUSICXML_OK)
    {
        return result;
    }
    result = tb_mx_parse(text, text_length, TB_MX_MAX_CONTAINER, arena, &container, error);
    tb_allocator_free(allocator, text, text_length + 1, 1);
    if (result == TB_MUSICXML_OK)
    {
        result = tb_mx_find_score(container, &name, error);
    }
    if (result == TB_MUSICXML_OK)
    {
        result = tb_mx_extract(archive, name, max_length, allocator, bytes, length, error);
    }
    return result;
}

tb_musicxml_result tb_mx_unpack(const void *archive, size_t archive_length, size_t max_length,
                                const tb_allocator *allocator, unsigned char **bytes,
                                size_t *length, tb_musicxml_error *error)
{
    tb_stream source = TB_ZERO;
    tb_zip_archive *opened = NULL;
    tb_arena *arena = NULL;
    tb_musicxml_result result = TB_MUSICXML_OK;
    tb_zip_result zip = TB_ZIP_OK;
    if (!tb_stream_try_open_memory(archive, archive_length, allocator, &source))
    {
        return tb_mx_fail_zip(error, TB_ZIP_NO_MEMORY);
    }
    zip = tb_zip_open(&source, NULL, allocator, &opened);
    if (zip != TB_ZIP_OK)
    {
        result = tb_mx_fail_zip(error, zip);
        goto cleanup;
    }
    arena = tb_arena_try_create(0);
    if (arena == NULL)
    {
        result = tb_mx_fail_zip(error, TB_ZIP_NO_MEMORY);
        goto cleanup;
    }
    result = tb_mx_unpack_with(opened, max_length, allocator, arena, bytes, length, error);
cleanup:
    tb_arena_destroy(arena);
    tb_zip_close(opened);
    (void)tb_stream_close(&source);
    return result;
}
