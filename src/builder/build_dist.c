/* What ships (build_internal.h): the folder, with the program, its data
 * when it is beside it, LICENSE, NOTICES and README.md; the folder as one
 * archive, .zip on Windows and .tar.gz elsewhere, the program executable
 * in it; the archive's SHA-256, as sha256sum writes it; and the dist
 * manifest, which `badger get` reads to install a release (#499). */
#include "build_internal.h"
#include "build_links.h"

#include "badger/deflate.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/json.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/tar.h"
#include "badger/text.h"
#include "badger/text_builder.h"
#include "badger/version.h"
#include "badger/zip.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The modes of what an archive holds. */
#define TB_BUILD_MODE_PROGRAM 0755u
#define TB_BUILD_MODE_FILE 0644u
#define TB_BUILD_MODE_DIRECTORY 0755u
/* How hard an archive is compressed. */
#define TB_BUILD_ARCHIVE_LEVEL 9
#define TB_BUILD_NANOSECONDS_PER_SECOND 1000000000ll

/* What is beside the archive, by what follows its name. */
static const char *const tb_build_dist_endings[] = {"",        ".zip",           ".zip.sha256",
                                                    ".tar.gz", ".tar.gz.sha256", ".json"};

/* The files a project's license may be in, in the order they are looked for. */
static const char *const tb_build_license_files[] = {"LICENSE", "LICENSE.md", "LICENSE.txt",
                                                     "COPYING"};

/* ---------------------------------------------------------------------------
 * The names of what ships.
 * ------------------------------------------------------------------------- */

/* Removes all that has the session's name in out/dist; false when something
 * stays. */
static bool tb_build_clear_dist(const tb_build_session *session)
{
    bool cleared = true;
    for (size_t index = 0; index < sizeof(tb_build_dist_endings) / sizeof(tb_build_dist_endings[0]);
         index++)
    {
        char *const path = tb_str_cat(NULL, session->dist_folder, tb_build_dist_endings[index]);
        cleared = tb_build_remove_tree(path) && cleared;
        tb_str_free(NULL, path);
    }
    return cleared;
}

bool tb_build_prepare_dist(tb_build_session *session)
{
    const tb_build_project *project = &session->project;
    session->dist_name = tb_fmt_string(NULL, "%s-%s-%s%s", project->binary, project->version,
                                       session->target, session->options->debug ? "-debug" : "");
    char *dist = tb_build_join(session->output, "dist");
    session->dist_folder = tb_build_join(dist, session->dist_name);
    tb_str_free(NULL, dist);
    char *const product = tb_build_product_name(project);
    session->program = tb_build_is_library(project)
                           ? tb_build_join(tb_build_host()->library_directory, product)
                           : tb_str_dup(NULL, product);
    tb_str_free(NULL, product);
    session->zip = tb_build_host()->zip;
    if (!tb_build_clear_dist(session) || !tb_build_make_directories(session->dist_folder) ||
        (!session->native && !tb_build_make_directories(session->work)))
    {
        tb_build_error(session,
                       "badger build: error: %s could not be made afresh: is a program in it "
                       "running? [output]\n",
                       session->dist_folder);
        return false;
    }
    return true;
}

void tb_build_remove_dist(const tb_build_session *session)
{
    if (session->dist_folder != NULL)
    {
        (void)tb_build_clear_dist(session);
    }
}

/* ---------------------------------------------------------------------------
 * The folder's own files.
 * ------------------------------------------------------------------------- */

/* Writes text into the folder; false, said. */
static bool tb_build_dist_write(const tb_build_session *session, const char *name,
                                const void *bytes, size_t size)
{
    char *path = tb_build_join(session->dist_folder, name);
    bool written = tb_build_write_file(path, bytes, size);
    if (!written)
    {
        tb_build_error(session, "badger build: error: %s could not be written [output]\n", path);
    }
    tb_str_free(NULL, path);
    return written;
}

/* LICENSE: the project's own, or, without one, what its manifest says. */
static bool tb_build_dist_license(const tb_build_session *session)
{
    const tb_build_project *project = &session->project;
    for (size_t index = 0; index < sizeof(tb_build_license_files) / sizeof(char *); index++)
    {
        char *path = tb_build_join(session->directory, tb_build_license_files[index]);
        size_t size = 0;
        uint8_t *bytes = tb_build_read_file(path, &size);
        tb_str_free(NULL, path);
        if (bytes != NULL)
        {
            bool written = tb_build_dist_write(session, "LICENSE", bytes, size);
            tb_free(bytes);
            return written;
        }
    }
    const char *license = project->license == NULL ? "proprietary" : project->license;
    tb_build_error(session,
                   "LICENSE:1:1: warning: the project has no LICENSE file, so the program ships "
                   "one that names %s alone: add LICENSE with the license's text [license]\n",
                   license);
    char *text = NULL;
    if (tb_str_equal(license, "proprietary"))
    {
        text = tb_fmt_string(NULL, "%s\n\nAll rights reserved.\n",
                             project->copyright == NULL ? "" : project->copyright);
    }
    else
    {
        text =
            tb_fmt_string(NULL, "%s\n\nLicensed under %s: https://spdx.org/licenses/%s.html\n",
                          project->copyright == NULL ? "" : project->copyright, license, license);
    }
    bool written = tb_build_dist_write(session, "LICENSE", text, tb_str_length(text));
    tb_str_free(NULL, text);
    return written;
}

/* A file of the runtime's source, read whole, or "" when it cannot be. */
static char *tb_build_source_text(const tb_build_session *session, const char *name)
{
    char *path = tb_build_join(session->source, name);
    size_t size = 0;
    uint8_t *bytes = tb_build_read_file(path, &size);
    tb_str_free(NULL, path);
    char *text = bytes == NULL ? tb_str_dup(NULL, "")
                               : tb_fmt_string(NULL, "%.*s", (int)size, (const char *)bytes);
    tb_free(bytes);
    return text;
}

/* NOTICES: the licenses of what the program carries of badger's: its
 * runtime, Apache-2.0, and mruby, MIT. */
static bool tb_build_dist_notices(const tb_build_session *session)
{
    char *notice = tb_build_source_text(session, "NOTICE");
    char *apache = tb_build_source_text(session, "LICENSE");
    char *mruby = tb_build_source_text(session, "src/mruby/LICENSE");
    char *text = tb_fmt_string(
        NULL,
        "%s carries the runtime of Tenacious Badger %s, and mruby, the Ruby it runs.\n\n"
        "================================================================================\n"
        "Tenacious Badger: NOTICE\n"
        "================================================================================\n\n"
        "%s\n"
        "================================================================================\n"
        "Tenacious Badger: Apache License 2.0\n"
        "================================================================================\n\n"
        "%s\n"
        "================================================================================\n"
        "mruby: MIT License\n"
        "================================================================================\n\n"
        "%s",
        session->project.binary, TB_VERSION_STRING, notice, apache, mruby);
    bool written = tb_build_dist_write(session, "NOTICES", text, tb_str_length(text));
    tb_str_free(NULL, text);
    tb_str_free(NULL, mruby);
    tb_str_free(NULL, apache);
    tb_str_free(NULL, notice);
    return written;
}

/* Adds a file of the engine's to NOTICES, under a heading; false, said,
 * when it is not there. */
static bool tb_build_add_notice(const tb_build_session *session, tb_text_builder *notices,
                                const char *name)
{
    char *const path = tb_build_join(session->sdk, name);
    size_t size = 0;
    uint8_t *const bytes = tb_build_read_file(path, &size);
    if (bytes == NULL)
    {
        tb_build_error(session, "badger package: error: the engine's %s is missing [license]\n",
                       path);
        tb_str_free(NULL, path);
        return false;
    }
    char *const heading =
        tb_fmt_string(NULL,
                      "\n==========================================================="
                      "=====================\n%s\n"
                      "==========================================================="
                      "=====================\n\n",
                      name);
    tb_text_builder_append(notices, tb_text_from_cstr(heading));
    tb_text_builder_append(notices, tb_text_make((const char *)bytes, size));
    tb_str_free(NULL, heading);
    tb_free(bytes);
    tb_str_free(NULL, path);
    return true;
}

/* NOTICES of a project in C: the notice and the license of the engine it is linked
 * to, and every license of what the engine carries of others. */
static bool tb_build_dist_engine_notices(const tb_build_session *session)
{
    tb_text_builder notices = {0};
    tb_build_strings licenses = {0};
    char *const version = tb_build_engine_version(session);
    char *const first =
        tb_fmt_string(NULL, "%s is made with Tenacious Badger %s, and carries what these name.\n",
                      session->project.binary, version);

    tb_text_builder_init(&notices, NULL);
    tb_text_builder_append(&notices, tb_text_from_cstr(first));
    bool good = tb_build_add_notice(session, &notices, "NOTICE") &&
                tb_build_add_notice(session, &notices, "LICENSE") &&
                tb_build_engine_licenses(session, &licenses);
    for (size_t index = 0; good && index < licenses.count; index++)
    {
        good = tb_build_add_notice(session, &notices, licenses.items[index]);
    }
    size_t length = 0;
    char *const text = tb_text_builder_finish_cstr(&notices, &length);
    good = good && tb_build_dist_write(session, "NOTICES", text, length);
    tb_str_free(NULL, text);
    tb_str_free(NULL, first);
    tb_str_free(NULL, version);
    tb_build_strings_release(&licenses);
    return good;
}

/* What README.txt says of the systems a Linux program starts on, or nothing of another
 * system's. The caller frees. */
static char *tb_build_dist_glibc(const tb_build_session *session)
{
    char *const path = tb_build_join(session->dist_folder, session->program);
    size_t size = 0;
    uint8_t *const bytes = tb_build_read_file(path, &size);
    uint32_t minor = 0;

    if (bytes != NULL)
    {
        (void)tb_build_read_glibc(bytes, size, &minor);
    }
    tb_free(bytes);
    tb_str_free(NULL, path);
    return minor == 0 ? tb_str_dup(NULL, "")
                      : tb_fmt_string(NULL,
                                      "It needs a Linux whose C library is glibc 2.%u or newer: "
                                      "ldd --version says which one has.\n\n",
                                      minor);
}

/* README.txt of a project in C, for who downloads its program; the project's own
 * README is for who builds it. */
static bool tb_build_dist_readme_txt(const tb_build_session *session)
{
    const tb_build_project *const project = &session->project;
    const char *const name = project->name != NULL ? project->name : project->binary;
    const bool tool = tb_str_equal(project->type, "tool");
    const tb_build_desktop desktop = tb_build_host()->desktop;
    char *start = NULL;

    if (tb_build_is_library(project))
    {
        start = tb_fmt_string(NULL,
                              "A program built with CMake names this folder in CMAKE_PREFIX_PATH, "
                              "then: find_package(%s REQUIRED CONFIG) and "
                              "target_link_libraries(my_program PRIVATE %s::%s). Its headers are "
                              "in include/. Ship %s with the program.",
                              project->binary, project->binary, project->binary, session->program);
    }
    else if (tool)
    {
        start = tb_fmt_string(NULL, "Run it in a terminal: %s --help", session->program);
    }
    else if (desktop == TB_BUILD_DESKTOP_ENTRY)
    {
        start = tb_fmt_string(NULL,
                              "Run ./%s. share/ holds a desktop entry, metadata and an icon, for "
                              "a desktop that takes them.",
                              session->program);
    }
    else
    {
        start = tb_fmt_string(NULL, "Open %s.",
                              desktop == TB_BUILD_DESKTOP_BUNDLE ? "the application in this folder"
                                                                 : session->program);
    }
    const char *const signing =
        desktop == TB_BUILD_DESKTOP_RESOURCES
            ? "Windows may ask before it first runs, where it does not know who signed it.\n\n"
        : desktop == TB_BUILD_DESKTOP_BUNDLE
            ? "macOS asks before it first runs: allow it in System Settings, under Privacy & "
              "Security.\n\n"
            : "";
    char *const glibc = tb_build_dist_glibc(session);
    char *const text = tb_fmt_string(
        NULL,
        "%s %s\n\n%s\n\n%s\n\n%s%s"
        "Its license is in LICENSE, and what it carries of others is in NOTICES.\n",
        name, project->version, project->description != NULL ? project->description : "", start,
        signing, glibc);
    const bool written = tb_build_dist_write(session, "README.txt", text, tb_str_length(text));
    tb_str_free(NULL, text);
    tb_str_free(NULL, glibc);
    tb_str_free(NULL, start);
    return written;
}

/* README.md: the project's, or a short one of what the manifest says. */
static bool tb_build_dist_readme(const tb_build_session *session)
{
    const tb_build_project *project = &session->project;
    char *path = tb_build_join(session->directory, "README.md");
    size_t size = 0;
    uint8_t *bytes = tb_build_read_file(path, &size);
    tb_str_free(NULL, path);
    if (bytes != NULL)
    {
        bool written = tb_build_dist_write(session, "README.md", bytes, size);
        tb_free(bytes);
        return written;
    }
    char *text =
        tb_fmt_string(NULL, "# %s\n\n%s\n\nRun it:\n\n```\n./%s --help\n```\n",
                      project->name == NULL ? project->binary : project->name,
                      project->description == NULL ? "" : project->description, session->program);
    bool written = tb_build_dist_write(session, "README.md", text, tb_str_length(text));
    tb_str_free(NULL, text);
    return written;
}

/* ---------------------------------------------------------------------------
 * The archive.
 * ------------------------------------------------------------------------- */

/* What an archive writes, a writer for each kind. */
typedef struct tb_build_archive
{
    tb_zip_writer *zip;
    tb_tar_writer *tar;
    int64_t modified;
} tb_build_archive;

static uint32_t tb_build_mode_of(const tb_build_session *session, const char *name)
{
    return tb_str_equal(name, session->program) ? TB_BUILD_MODE_PROGRAM : TB_BUILD_MODE_FILE;
}

/* Adds the folder's root directory; false when the sink refused it. */
static bool tb_build_archive_root(const tb_build_session *session, tb_build_archive *archive)
{
    const char *name = session->dist_name;
    if (archive->zip != NULL)
    {
        tb_zip_entry entry = {0};
        entry.name = name;
        entry.name_length = tb_str_length(name);
        entry.type = TB_ZIP_DIRECTORY;
        entry.method = TB_ZIP_STORED;
        entry.mode = TB_BUILD_MODE_DIRECTORY;
        entry.modified = archive->modified;
        return tb_zip_write_entry(archive->zip, &entry, TB_BUILD_ARCHIVE_LEVEL) == TB_ZIP_OK;
    }
    tb_tar_entry entry = {0};
    entry.name = name;
    entry.name_length = tb_str_length(name);
    entry.link = "";
    entry.type = TB_TAR_DIRECTORY;
    entry.mode = TB_BUILD_MODE_DIRECTORY;
    entry.modified = archive->modified;
    return tb_tar_write_entry(archive->tar, &entry) == TB_TAR_OK;
}

/* Adds one file of the folder; false when it could not be read or written. */
static bool tb_build_archive_file(const tb_build_session *session, tb_build_archive *archive,
                                  const char *relative)
{
    char *path = tb_build_join(session->dist_folder, relative);
    size_t size = 0;
    uint8_t *bytes = tb_build_read_file(path, &size);
    tb_str_free(NULL, path);
    if (bytes == NULL)
    {
        return false;
    }
    char *name = tb_fmt_string(NULL, "%s/%s", session->dist_name, relative);
    const uint32_t mode = tb_build_mode_of(session, relative);
    bool added = false;
    if (archive->zip != NULL)
    {
        tb_zip_entry entry = {0};
        entry.name = name;
        entry.name_length = tb_str_length(name);
        entry.type = TB_ZIP_FILE;
        entry.method = TB_ZIP_DEFLATED;
        entry.size = size;
        entry.mode = mode;
        entry.modified = archive->modified;
        added = tb_zip_write_entry(archive->zip, &entry, TB_BUILD_ARCHIVE_LEVEL) == TB_ZIP_OK &&
                tb_zip_write_data(archive->zip, bytes, size) == TB_ZIP_OK;
    }
    else
    {
        tb_tar_entry entry = {0};
        entry.name = name;
        entry.name_length = tb_str_length(name);
        entry.link = "";
        entry.type = TB_TAR_FILE;
        entry.size = size;
        entry.mode = mode;
        entry.modified = archive->modified;
        added = tb_tar_write_entry(archive->tar, &entry) == TB_TAR_OK &&
                tb_tar_write_data(archive->tar, bytes, size) == TB_TAR_OK;
    }
    tb_str_free(NULL, name);
    tb_free(bytes);
    return added;
}

/* Writes every file of the folder through the archive's writer. */
static bool tb_build_archive_entries(const tb_build_session *session, tb_build_archive *archive,
                                     const tb_build_strings *files)
{
    bool good = tb_build_archive_root(session, archive);
    for (size_t index = 0; good && index < files->count; index++)
    {
        good = tb_build_archive_file(session, archive, files->items[index]);
    }
    if (archive->zip != NULL)
    {
        return tb_zip_writer_finish(archive->zip) == TB_ZIP_OK && good;
    }
    return tb_tar_writer_finish(archive->tar) == TB_TAR_OK && good;
}

/* Writes the archive of the folder's files; false, said. */
static bool tb_build_write_archive(tb_build_session *session, const tb_build_strings *files)
{
    const bool zip = session->zip;
    char *dist = tb_build_join(session->output, "dist");
    char *name = tb_fmt_string(NULL, "%s%s", session->dist_name, zip ? ".zip" : ".tar.gz");
    session->archive = tb_build_join(dist, name);
    tb_str_free(NULL, name);
    tb_str_free(NULL, dist);
    tb_stream file = {0};
    tb_stream gzip = {0};
    tb_build_archive archive = {0};
    archive.modified = tb_platform_utc_nanoseconds() / TB_BUILD_NANOSECONDS_PER_SECOND;
    bool good = tb_stream_open_file(
                    TB_LITERAL(tb_path_view){session->archive, tb_str_length(session->archive)},
                    TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL, &file) == TB_FS_OK;
    if (good && zip)
    {
        archive.zip = tb_zip_writer_create(&file, NULL);
    }
    else if (good)
    {
        good = tb_deflate_open_stream(&file, TB_DEFLATE_GZIP, TB_BUILD_ARCHIVE_LEVEL, NULL,
                                      &gzip) == TB_STREAM_OK;
        archive.tar = good ? tb_tar_writer_create(&gzip, NULL) : NULL;
    }
    good = good && tb_build_archive_entries(session, &archive, files);
    tb_zip_writer_destroy(archive.zip);
    tb_tar_writer_destroy(archive.tar);
    if (!zip && gzip.functions != NULL)
    {
        good = tb_stream_close(&gzip) == TB_STREAM_OK && good;
    }
    if (file.functions != NULL)
    {
        good = tb_stream_close(&file) == TB_STREAM_OK && good;
    }
    if (!good)
    {
        tb_build_error(session, "badger build: error: %s could not be written [output]\n",
                       session->archive);
    }
    return good;
}

/* ---------------------------------------------------------------------------
 * Checksums and the dist manifest.
 * ------------------------------------------------------------------------- */

/* The SHA-256 of a file, as hexadecimal; false when it cannot be read. */
static bool tb_build_file_sha256(const char *path, char hex[65], uint64_t *size)
{
    size_t length = 0;
    uint8_t *bytes = tb_build_read_file(path, &length);
    if (bytes == NULL)
    {
        return false;
    }
    tb_build_sha256_hex(bytes, length, hex);
    *size = length;
    tb_free(bytes);
    return true;
}

static void tb_build_json_pair(tb_json_writer *writer, const char *key, const char *value)
{
    (void)tb_json_write_key(writer, key, tb_str_length(key));
    if (value == NULL)
    {
        (void)tb_json_write_null(writer);
        return;
    }
    (void)tb_json_write_string(writer, value, tb_str_length(value));
}

/* Each file of the folder: its path, size, SHA-256, and whether it runs. */
static bool tb_build_json_files(const tb_build_session *session, tb_json_writer *writer,
                                const tb_build_strings *files)
{
    (void)tb_json_write_key(writer, "files", 5);
    (void)tb_json_write_begin_array(writer);
    bool good = true;
    for (size_t index = 0; good && index < files->count; index++)
    {
        const char *relative = files->items[index];
        char *path = tb_build_join(session->dist_folder, relative);
        char hex[65] = {0};
        uint64_t size = 0;
        good = tb_build_file_sha256(path, hex, &size);
        tb_str_free(NULL, path);
        (void)tb_json_write_begin_object(writer);
        tb_build_json_pair(writer, "path", relative);
        (void)tb_json_write_key(writer, "size", 4);
        (void)tb_json_write_uint64(writer, size);
        tb_build_json_pair(writer, "sha256", hex);
        (void)tb_json_write_key(writer, "executable", 10);
        (void)tb_json_write_bool(writer, tb_str_equal(relative, session->program));
        (void)tb_json_write_end_object(writer);
    }
    (void)tb_json_write_end_array(writer);
    return good;
}

/* The dist manifest, beside the archive; false, said. */
static bool tb_build_write_manifest(const tb_build_session *session, const tb_build_strings *files,
                                    const char *archive_hex, uint64_t archive_size)
{
    const tb_build_project *project = &session->project;
    tb_stream sink = {0};
    tb_stream_open_buffer(NULL, &sink);
    tb_json_writer *writer = tb_json_writer_create(&sink, TB_JSON_INDENTED, NULL);
    (void)tb_json_write_begin_object(writer);
    tb_build_json_pair(writer, "format", "badger-dist");
    (void)tb_json_write_key(writer, "version", 7);
    (void)tb_json_write_int64(writer, 1);
    tb_build_json_pair(writer, "name", project->name);
    tb_build_json_pair(writer, "binary", project->binary);
    tb_build_json_pair(writer, "project_version", project->version);
    tb_build_json_pair(writer, "type", project->type);
    tb_build_json_pair(writer, "id", project->id);
    tb_build_json_pair(writer, "module", project->module);
    tb_build_json_pair(writer, "target", session->target);
    tb_build_json_pair(writer, "configuration", session->options->debug ? "debug" : "release");
    tb_build_json_pair(writer, "badger_version", TB_VERSION_STRING);
    tb_build_json_pair(writer, "entry", session->program);
    tb_build_json_pair(writer, "data",
                       project->data == TB_BUILD_DATA_ARCHIVE ? "archive" : "embed");
    (void)tb_json_write_key(writer, "obfuscated", 10);
    (void)tb_json_write_bool(writer, session->obfuscate);
    (void)tb_json_write_key(writer, "archive", 7);
    (void)tb_json_write_begin_object(writer);
    tb_build_json_pair(writer, "file", tb_build_leaf(session->archive));
    (void)tb_json_write_key(writer, "size", 4);
    (void)tb_json_write_uint64(writer, archive_size);
    tb_build_json_pair(writer, "sha256", archive_hex);
    (void)tb_json_write_end_object(writer);
    bool good = tb_build_json_files(session, writer, files);
    (void)tb_json_write_end_object(writer);
    good = tb_json_writer_finish(writer) == TB_JSON_OK && good;
    tb_json_writer_destroy(writer);
    size_t size = 0;
    const unsigned char *bytes = tb_stream_buffer_bytes(&sink, &size);
    char *dist = tb_build_join(session->output, "dist");
    char *name = tb_fmt_string(NULL, "%s.json", session->dist_name);
    char *path = tb_build_join(dist, name);
    good = good && tb_build_write_file(path, bytes, size);
    if (!good)
    {
        tb_build_error(session, "badger build: error: %s could not be written [output]\n", path);
    }
    tb_str_free(NULL, path);
    tb_str_free(NULL, name);
    tb_str_free(NULL, dist);
    (void)tb_stream_close(&sink);
    return good;
}

/* The archive's checksum, as sha256sum writes it, then the manifest. */
static bool tb_build_write_checksums(tb_build_session *session, const tb_build_strings *files)
{
    char hex[65] = {0};
    uint64_t size = 0;
    if (!tb_build_file_sha256(session->archive, hex, &size))
    {
        tb_build_error(session, "badger build: error: %s could not be read back [output]\n",
                       session->archive);
        return false;
    }
    char *line = tb_fmt_string(NULL, "%s  %s\n", hex, tb_build_leaf(session->archive));
    char *path = tb_fmt_string(NULL, "%s.sha256", session->archive);
    bool good = tb_build_write_file(path, line, tb_str_length(line));
    if (!good)
    {
        tb_build_error(session, "badger build: error: %s could not be written [output]\n", path);
    }
    tb_str_free(NULL, path);
    tb_str_free(NULL, line);
    return good && tb_build_write_manifest(session, files, hex, size);
}

bool tb_build_write_documents(const tb_build_session *session)
{
    if (!tb_build_dist_license(session))
    {
        return false;
    }
    return session->native
               ? tb_build_dist_engine_notices(session) && tb_build_dist_readme_txt(session)
               : tb_build_dist_notices(session) && tb_build_dist_readme(session);
}

bool tb_build_write_dist(tb_build_session *session)
{
    tb_build_strings files = {0};
    size_t links = 0;
    const bool good = tb_build_list_files(session->dist_folder, NULL, &files, &links) &&
                      tb_build_write_archive(session, &files) &&
                      tb_build_write_checksums(session, &files);
    tb_build_strings_release(&files);
    return good;
}

bool tb_build_finish_dist(tb_build_session *session)
{
    if (!tb_build_write_documents(session) || !tb_build_write_dist(session))
    {
        return false;
    }
    tb_build_say(session, "Built %s %s for %s:\n  %s\n  %s\n", session->project.binary,
                 session->project.version, session->target, session->dist_folder, session->archive);
    return true;
}
