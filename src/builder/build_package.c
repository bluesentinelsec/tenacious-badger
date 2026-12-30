/* What a program carries (build_internal.h): the bytecode of main.rb, lib/
 * and internal/, no *_test.rb among them, and every file under data/, in one
 * package; and the C source that hands it, with the program's name and
 * features, to the generic tool runner (src/tool/runner). */
#include "build_internal.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/package.h"
#include "badger/str.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* How hard each entry is deflated. */
#define TB_BUILD_PACKAGE_LEVEL 9
/* Bytes of the package written to a line of the generated C. */
#define TB_BUILD_BYTES_PER_LINE 20
/* The suffix of a Ruby file, and of a test. */
#define TB_BUILD_RUBY_SUFFIX ".rb"
#define TB_BUILD_TEST_SUFFIX "_test.rb"
/* The suffix of a program's data file beside it (decision 0022). */
#define TB_BUILD_DATA_SUFFIX ".bpk"

/* The directories of Ruby that ship, as decision 0011 lays them out. */
static const char *const tb_build_ruby_directories[] = {"lib", "internal"};

/* Hidden directories, and those badger's own tools pass over, are not code. */
static bool tb_build_skip_ruby(const char *name, bool is_directory)
{
    if (is_directory)
    {
        return name[0] == '.' || name[0] == '_';
    }
    return !tb_str_ends_with(name, TB_BUILD_RUBY_SUFFIX) ||
           tb_str_ends_with(name, TB_BUILD_TEST_SUFFIX);
}

/* Compiles one file and adds its bytecode beside its name; false, said. */
static bool tb_build_add_script(tb_build_session *session, tb_package_writer *writer,
                                const char *name)
{
    char *path = tb_build_join(session->directory, name);
    size_t size = 0;
    uint8_t *source = tb_build_read_file(path, &size);
    tb_str_free(NULL, path);
    if (source == NULL)
    {
        tb_build_error(session, "%s:1:1: error: it could not be read [input]\n", name);
        return false;
    }
    uint8_t *bytecode = NULL;
    size_t bytecode_size = 0;
    tb_script_syntax syntax = {0};
    tb_script_result compiled =
        tb_script_compile(name, (const char *)source, size, &bytecode, &bytecode_size, &syntax);
    tb_free(source);
    if (compiled == TB_SCRIPT_SYNTAX_ERROR)
    {
        tb_build_error(session, "%s:%d:%d: error: %s [syntax]\n", name,
                       syntax.line == 0 ? 1 : (int)syntax.line,
                       syntax.column <= 0 ? 1 : (int)syntax.column, syntax.message);
        return false;
    }
    if (compiled != TB_SCRIPT_OK)
    {
        tb_build_error(session, "%s:1:1: error: it could not be compiled: %s [syntax]\n", name,
                       tb_script_result_name(compiled));
        return false;
    }
    size_t stem = tb_str_length(name) - (sizeof(TB_BUILD_RUBY_SUFFIX) - 1);
    char *base = tb_str_sub(NULL, name, 0, stem);
    char *entry = tb_str_cat(NULL, base, TB_SCRIPT_BYTECODE_SUFFIX);
    tb_package_result added = tb_package_add(writer, entry, tb_str_length(entry), bytecode,
                                             bytecode_size, TB_BUILD_PACKAGE_LEVEL);
    tb_str_free(NULL, entry);
    tb_str_free(NULL, base);
    tb_free(bytecode);
    if (added != TB_PACKAGE_OK)
    {
        tb_build_error(session, "%s:1:1: error: its bytecode could not be packaged: %s [package]\n",
                       name, tb_package_result_name(added));
        return false;
    }
    return true;
}

/* Every Ruby file that ships, by its name in the project; false, said. */
static bool tb_build_list_ruby(tb_build_session *session, tb_build_strings *names)
{
    char *main_path = tb_build_join(session->directory, "main.rb");
    bool has_main = tb_build_is_file(main_path);
    tb_str_free(NULL, main_path);
    if (!has_main)
    {
        tb_build_error(session,
                       "main.rb:1:1: error: a tool's entrypoint is main.rb, which is missing: add "
                       "it, defining main(args) [tool-main]\n");
        return false;
    }
    tb_build_strings_push(names, "main.rb");
    for (size_t index = 0; index < sizeof(tb_build_ruby_directories) / sizeof(char *); index++)
    {
        const char *directory = tb_build_ruby_directories[index];
        char *path = tb_build_join(session->directory, directory);
        tb_build_strings found = {0};
        size_t links = 0;
        bool listed = !tb_build_is_directory(path) ||
                      tb_build_list_files(path, tb_build_skip_ruby, &found, &links);
        for (size_t file = 0; listed && file < found.count; file++)
        {
            tb_build_strings_push_owned(names,
                                        tb_fmt_string(NULL, "%s/%s", directory, found.items[file]));
        }
        tb_build_strings_release(&found);
        tb_str_free(NULL, path);
        if (!listed)
        {
            tb_build_error(session, "%s:1:1: error: the directory could not be read [input]\n",
                           directory);
            return false;
        }
    }
    return true;
}

/* Adds every file under data/ as it is; false, said. */
static bool tb_build_add_data(tb_build_session *session, tb_package_writer *writer, size_t *count)
{
    char *data = tb_build_join(session->directory, "data");
    *count = 0;
    if (!tb_build_is_directory(data))
    {
        tb_str_free(NULL, data);
        return true;
    }
    tb_build_strings files = {0};
    size_t links = 0;
    bool good = tb_build_list_files(data, NULL, &files, &links);
    if (!good)
    {
        tb_build_error(session, "data:1:1: error: the directory could not be read [input]\n");
    }
    if (links > 0)
    {
        tb_build_error(session,
                       "data:1:1: warning: %zu links or special files under data/ are left out, "
                       "as badger run leaves them out [data]\n",
                       links);
    }
    for (size_t index = 0; good && index < files.count; index++)
    {
        char *path = tb_build_join(data, files.items[index]);
        size_t size = 0;
        uint8_t *bytes = tb_build_read_file(path, &size);
        tb_str_free(NULL, path);
        char *name = tb_fmt_string(NULL, "data/%s", files.items[index]);
        tb_package_result added = TB_PACKAGE_INPUT_FAILED;
        if (bytes != NULL)
        {
            added = tb_package_add(writer, name, tb_str_length(name), bytes, size,
                                   TB_BUILD_PACKAGE_LEVEL);
        }
        if (added != TB_PACKAGE_OK)
        {
            tb_build_error(session, "%s:1:1: error: it could not be packaged: %s [data]\n", name,
                           bytes == NULL ? "it could not be read" : tb_package_result_name(added));
            good = false;
        }
        tb_free(bytes);
        tb_str_free(NULL, name);
    }
    *count = files.count;
    tb_build_strings_release(&files);
    tb_str_free(NULL, data);
    return good;
}

/* Writes the package into a buffer stream; false, said. */
static bool tb_build_write_package(tb_build_session *session, tb_stream *sink)
{
    tb_build_strings scripts = {0};
    tb_package_writer *writer = NULL;
    const uint8_t *key = session->obfuscate ? session->key : NULL;
    bool good = tb_build_list_ruby(session, &scripts);
    if (good && tb_package_writer_create(sink, key, NULL, &writer) != TB_PACKAGE_OK)
    {
        tb_build_error(session, "badger build: error: the package could not be begun [package]\n");
        good = false;
    }
    for (size_t index = 0; good && index < scripts.count; index++)
    {
        good = tb_build_add_script(session, writer, scripts.items[index]);
    }
    size_t data_count = 0;
    good = good && tb_build_add_data(session, writer, &data_count);
    if (good && tb_package_writer_finish(writer) != TB_PACKAGE_OK)
    {
        tb_build_error(session,
                       "badger build: error: the package could not be finished [package]\n");
        good = false;
    }
    if (good)
    {
        tb_build_say(session, "Compiled %zu Ruby files and packed %zu data files%s\n",
                     scripts.count, data_count, session->obfuscate ? ", obfuscated" : "");
    }
    tb_package_writer_destroy(writer);
    tb_build_strings_release(&scripts);
    return good;
}

/* A C string literal of a name the manifest's checks allow: ASCII letters,
 * digits and hyphens, so nothing needs escaping. */
static char *tb_build_c_features(const tb_build_project *project)
{
    char *list = tb_str_dup(NULL, "");
    for (size_t index = 0; index < project->features.count; index++)
    {
        char *longer = tb_fmt_string(NULL, "%s\"%s\", ", list, project->features.items[index]);
        tb_str_free(NULL, list);
        list = longer;
    }
    return list;
}

/* The generated runner_inputs.c: the program's name, its features, and its
 * package, or the name of its file. */
static char *tb_build_runner_inputs(const tb_build_session *session, const uint8_t *bytes,
                                    size_t size, size_t *length)
{
    static const char digits[] = "0123456789abcdef";
    const tb_build_project *project = &session->project;
    const bool embed = bytes != NULL;
    char *features = tb_build_c_features(project);
    char *head = tb_fmt_string(
        NULL,
        "/* Generated by badger build: %s %s. Do not edit, and do not commit. */\n"
        "#include \"runner_inputs.h\"\n\n"
        "const char tb_runner_name[] = \"%s\";\n"
        "const char *const tb_runner_features[] = {%sNULL};\n"
        "const size_t tb_runner_feature_count = %zu;\n"
        "const char tb_runner_package_file[] = \"%s%s\";\n"
        "const size_t tb_runner_package_size = %zu;\n"
        "_Alignas(16) const uint8_t tb_runner_package[] = {",
        project->binary, project->version, project->binary, features, project->features.count,
        embed ? "" : project->binary, embed ? "" : TB_BUILD_DATA_SUFFIX, embed ? size : 0);
    tb_str_free(NULL, features);
    const size_t head_length = tb_str_length(head);
    const size_t count = embed ? size : 1;
    const size_t capacity = head_length + count * 5 + count / TB_BUILD_BYTES_PER_LINE + 16;
    char *text = (char *)tb_malloc(capacity);
    size_t written = 0;
    for (; written < head_length; written++)
    {
        text[written] = head[written];
    }
    tb_str_free(NULL, head);
    for (size_t index = 0; index < count; index++)
    {
        const uint8_t byte = embed ? bytes[index] : 0;
        if (index % TB_BUILD_BYTES_PER_LINE == 0)
        {
            text[written++] = '\n';
        }
        text[written++] = '0';
        text[written++] = 'x';
        text[written++] = digits[byte >> 4];
        text[written++] = digits[byte & 0xf];
        text[written++] = ',';
    }
    static const char tail[] = "\n};\n";
    for (size_t index = 0; index + 1 < sizeof(tail); index++)
    {
        text[written++] = tail[index];
    }
    *length = written;
    return text;
}

bool tb_build_make_package(tb_build_session *session)
{
    tb_stream sink = {0};
    tb_stream_open_buffer(NULL, &sink);
    bool good = tb_build_write_package(session, &sink);
    size_t size = 0;
    const unsigned char *bytes = tb_stream_buffer_bytes(&sink, &size);
    const bool embed = session->project.data == TB_BUILD_DATA_EMBED;
    if (good && !embed)
    {
        char *name = tb_fmt_string(NULL, "%s%s", session->project.binary, TB_BUILD_DATA_SUFFIX);
        char *path = tb_build_join(session->dist_folder, name);
        good = tb_build_write_file(path, bytes, size);
        if (!good)
        {
            tb_build_error(session, "badger build: error: %s could not be written [output]\n",
                           path);
        }
        tb_str_free(NULL, path);
        tb_str_free(NULL, name);
    }
    if (good)
    {
        size_t length = 0;
        char *inputs = tb_build_runner_inputs(session, embed ? bytes : NULL, size, &length);
        char *directory = tb_build_join(session->work, "inputs");
        char *path = tb_build_join(directory, "runner_inputs.c");
        good = tb_build_make_directories(directory) && tb_build_write_file(path, inputs, length);
        if (!good)
        {
            tb_build_error(session, "badger build: error: %s could not be written [output]\n",
                           path);
        }
        tb_str_free(NULL, path);
        tb_str_free(NULL, directory);
        tb_free(inputs);
    }
    (void)tb_stream_close(&sink);
    return good;
}
