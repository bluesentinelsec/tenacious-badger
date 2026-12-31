/* A project in C packaged (badger/project_build.h): its build, with what its
 * CMakeLists.txt installs, laid out as its system has a program, signed, and put in
 * an archive with its licenses. The archive is then unpacked and its program run, so
 * that what is given to people has been seen to start. */
#include "build_links.h"
#include "build_metadata.h"
#include "build_native.h"

#include "badger/assert.h"
#include "badger/bitmap.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/icon.h"
#include "badger/library.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/project_build.h"
#include "badger/str.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The icon of a project that names none, in an installed engine and in its source. */
#define TB_BUILD_ICON_INSTALLED "lib/cmake/TenaciousBadger/badger_project.png"
#define TB_BUILD_ICON_SOURCE "resources/icons/badger.png"
/* In the tree: what CMake installs, and the archive unpacked. */
#define TB_BUILD_INSTALLED "installed"
#define TB_BUILD_UNPACKED "unpacked"
/* How long a program may take to say its version, the first run of a new program
 * included, which a system may look at first. */
#define TB_BUILD_VERSION_MILLISECONDS 60000u

/* The longest project's name that names a bundle: a file's name has 255 bytes at most. */
#define TB_BUILD_BUNDLE_LIMIT 200

/* Where the parts of a package go, relative to the folder that ships, each the
 * caller's to free. */
typedef struct tb_build_layout_paths
{
    char *bundle; /* macOS's Name.app; NULL for a folder of files. */
    char *extras; /* Where what CMake installed beside the program goes. */
} tb_build_layout_paths;

static bool tb_build_unwritten(const tb_build_session *session, const char *path)
{
    tb_build_error(session, "badger package: error: %s could not be written [output]\n", path);
    return false;
}

/* The directory of a path in the folder that ships, made. False, said. */
static bool tb_build_make_parent(const tb_build_session *session, const char *path)
{
    size_t end = tb_str_length(path);
    while (end > 0 && path[end - 1] != '/' && path[end - 1] != '\\')
    {
        end -= 1;
    }
    char *const parent = tb_str_sub(NULL, path, 0, end > 0 ? end - 1 : 0);
    const bool made = tb_build_make_directories(parent);
    tb_str_free(NULL, parent);
    return made || tb_build_unwritten(session, path);
}

/* Writes a file of the folder that ships, with its directory. False, said. */
static bool tb_build_put(const tb_build_session *session, const char *relative, const void *bytes,
                         size_t size)
{
    char *const path = tb_build_join(session->dist_folder, relative);
    const bool written =
        tb_build_make_parent(session, path) &&
        (tb_build_write_file(path, bytes, size) || tb_build_unwritten(session, path));
    tb_str_free(NULL, path);
    return written;
}

/* The same of text, which it frees. */
static bool tb_build_put_text(const tb_build_session *session, const char *relative, char *text)
{
    const bool written = tb_build_put(session, relative, text, tb_str_length(text));
    tb_str_free(NULL, text);
    return written;
}

/* ---------------------------------------------------------------------------
 * The layout.
 * ------------------------------------------------------------------------- */

/* coverage-off: reached on macOS alone, whose coverage is not measured. */
/* The bundle's name: the project's, or its program's where a file cannot have
 * that name. The caller frees. */
static char *tb_build_bundle_name(const tb_build_project *project)
{
    const char *title = tb_build_title(project);
    if (title[0] == '.' || tb_str_length(title) > TB_BUILD_BUNDLE_LIMIT ||
        tb_str_find_char(title, 0, TB_STR_END, '/') != TB_STR_NOT_FOUND ||
        tb_str_find_char(title, 0, TB_STR_END, ':') != TB_STR_NOT_FOUND)
    {
        title = project->binary;
    }
    return tb_fmt_string(NULL, "%s.app", title);
}

/* coverage-on */

/* Settles where everything goes, and where the program is. */
static void tb_build_choose_layout(tb_build_session *session, tb_build_layout_paths *paths)
{
    if (tb_build_host()->desktop != TB_BUILD_DESKTOP_BUNDLE ||
        !tb_str_equal(session->project.type, "app"))
    {
        paths->extras = tb_str_dup(NULL, "");
        return;
    }
    paths->bundle = tb_build_bundle_name(&session->project);
    paths->extras = tb_fmt_string(NULL, "%s/Contents/Resources/", paths->bundle);
    tb_str_free(NULL, session->program);
    session->program =
        tb_fmt_string(NULL, "%s/Contents/MacOS/%s", paths->bundle, session->project.binary);
    session->zip = true;
}

/* Where in the folder that ships a file that CMake installed goes: the program to its
 * place, and the rest beside it, or in its bundle. The symbols that badger_project()
 * installs of a debug build are beside the bundle, which macOS finds them by. The caller
 * frees. */
static char *tb_build_place(const tb_build_session *session, const tb_build_layout_paths *paths,
                            const char *file, bool program)
{
    if (program)
    {
        return tb_str_dup(NULL, session->program);
    }
    char *const symbols = tb_fmt_string(NULL, "%s.dSYM/", session->project.binary);
    char *const place = tb_str_starts_with(file, symbols) ? tb_str_dup(NULL, file)
                                                          : tb_str_cat(NULL, paths->extras, file);
    tb_str_free(NULL, symbols);
    return place;
}

/* Has CMake install the project, and moves each file to its place, which keeps a
 * program one that can be run. False, said. */
static bool tb_build_stage(tb_build_native *native, const tb_build_layout_paths *paths)
{
    tb_build_session *const session = &native->session;
    char *const installed = tb_build_join(native->tree, TB_BUILD_INSTALLED);
    /* A library is installed where the package has it. */
    char *const binary = tb_build_is_library(&session->project)
                             ? tb_str_dup(NULL, session->program)
                             : tb_build_product_name(&session->project);
    const char *const arguments[] = {"--install", native->tree, "--config", session->configuration,
                                     "--prefix",  installed};
    tb_build_strings files = {0};
    size_t links = 0;
    bool found = false;
    bool good = tb_build_remove_tree(installed) &&
                tb_build_run_program(session, "installing the program", session->toolchain.cmake,
                                     arguments, sizeof(arguments) / sizeof(arguments[0]), NULL) &&
                tb_build_list_files(installed, NULL, &files, &links);

    for (size_t index = 0; good && index < files.count; index++)
    {
        const bool program = tb_str_equal(files.items[index], binary);
        char *const from = tb_build_join(installed, files.items[index]);
        char *const place = tb_build_place(session, paths, files.items[index], program);
        char *const to = tb_build_join(session->dist_folder, place);
        found = found || program;
        good = tb_build_make_parent(session, to) &&
               (tb_fs_rename(TB_LITERAL(tb_path_view){from, tb_str_length(from)},
                             TB_LITERAL(tb_path_view){to, tb_str_length(to)}) == TB_FS_OK ||
                tb_build_unwritten(session, to));
        tb_str_free(NULL, to);
        tb_str_free(NULL, place);
        tb_str_free(NULL, from);
    }
    if (good && links > 0)
    {
        tb_build_error(session,
                       "CMakeLists.txt:1:1: warning: %zu symbolic links were installed, "
                       "and are not in the package [links]\n",
                       links);
    }
    if (good && !found)
    {
        tb_build_error(session,
                       "badger package: error: CMake installed no %s: badger_project() "
                       "installs it [layout]\n",
                       binary);
        good = false;
    }
    tb_build_strings_release(&files);
    tb_str_free(NULL, binary);
    tb_str_free(NULL, installed);
    return good;
}

/* ---------------------------------------------------------------------------
 * What a desktop shows of it.
 * ------------------------------------------------------------------------- */

/* Writes the project's icon in a format, or badger's for a project with none.
 * False, said. */
static bool tb_build_put_icon(const tb_build_native *native, const char *relative,
                              tb_icon_format format)
{
    const tb_build_session *const session = &native->session;
    const char *const named = session->project.icon;
    char *const path = named != NULL ? tb_build_join(session->directory, named)
                                     : tb_build_engine_file(session, TB_BUILD_ICON_INSTALLED,
                                                            TB_BUILD_ICON_SOURCE);
    size_t size = 0;
    uint8_t *const bytes = tb_build_read_file(path, &size);
    tb_bitmap *picture = NULL;
    tb_stream icon = {0};
    bool good = false;

    tb_stream_open_buffer(NULL, &icon);
    if (bytes != NULL &&
        tb_bitmap_decode(bytes, size, NULL, NULL, &picture, NULL) == TB_BITMAP_OK &&
        tb_icon_write(picture, format, &icon) == TB_BITMAP_OK)
    {
        size_t length = 0;
        const unsigned char *const written = tb_stream_buffer_bytes(&icon, &length);
        good = tb_build_put(session, relative, written, length);
    }
    else
    {
        tb_build_error(session,
                       "project.json:1:1: error: the \"icon\" %s is not a square picture that "
                       "can be read [icon]\n",
                       path);
    }
    (void)tb_stream_close(&icon);
    tb_bitmap_destroy(picture);
    tb_free(bytes);
    tb_str_free(NULL, path);
    return good;
}

/* coverage-off: reached on macOS alone, whose coverage is not measured. */
static bool tb_build_put_bundle(const tb_build_native *native, const char *bundle)
{
    const tb_build_session *const session = &native->session;
    char *const minimum = tb_build_native_cached(native, "CMAKE_OSX_DEPLOYMENT_TARGET");
    char *const list = tb_fmt_string(NULL, "%s/Contents/Info.plist", bundle);
    char *const icon =
        tb_fmt_string(NULL, "%s/Contents/Resources/%s.icns", bundle, session->project.binary);
    const bool good =
        tb_build_put_text(session, list,
                          tb_build_info_plist(&session->project, minimum != NULL ? minimum : "")) &&
        tb_build_put_icon(native, icon, TB_ICON_ICNS);
    tb_str_free(NULL, icon);
    tb_str_free(NULL, list);
    tb_str_free(NULL, minimum);
    return good;
}

/* coverage-on */

static bool tb_build_put_entry(const tb_build_native *native)
{
    const tb_build_session *const session = &native->session;
    const char *const id = session->project.id;
    char *const entry = tb_fmt_string(NULL, "share/applications/%s.desktop", id);
    char *const metadata = tb_fmt_string(NULL, "share/metainfo/%s.metainfo.xml", id);
    char *const icon = tb_fmt_string(NULL, "share/icons/hicolor/256x256/apps/%s.png", id);
    const bool good =
        tb_build_put_text(session, entry, tb_build_desktop_entry(&session->project)) &&
        tb_build_put_text(session, metadata, tb_build_appstream(&session->project)) &&
        tb_build_put_icon(native, icon, TB_ICON_PNG);
    tb_str_free(NULL, icon);
    tb_str_free(NULL, metadata);
    tb_str_free(NULL, entry);
    return good;
}

/* What the system's desktop reads. A tool has none of it: it is run by its name.
 * False, said. */
static bool tb_build_put_metadata(const tb_build_native *native, const char *bundle)
{
    if (!tb_str_equal(native->session.project.type, "app"))
    {
        return true;
    }
    switch (tb_build_host()->desktop)
    {
    case TB_BUILD_DESKTOP_BUNDLE:
        return tb_build_put_bundle(native, bundle);
    case TB_BUILD_DESKTOP_ENTRY:
        return tb_build_put_entry(native);
    case TB_BUILD_DESKTOP_RESOURCES:
    default:
        /* In the program, since it was linked. */
        return true;
    }
}

/* A bundle is moved about without the folder it came in, so that the licenses are
 * in it too. False, said. */
static bool tb_build_put_licenses(const tb_build_session *session,
                                  const tb_build_layout_paths *paths)
{
    static const char *const names[] = {"LICENSE", "NOTICES"};
    bool good = true;

    for (size_t index = 0;
         good && paths->bundle != NULL && index < sizeof(names) / sizeof(names[0]); index++)
    {
        char *const from = tb_build_join(session->dist_folder, names[index]);
        char *const to = tb_str_cat(NULL, paths->extras, names[index]);
        size_t size = 0;
        uint8_t *const bytes = tb_build_read_file(from, &size);
        good = bytes != NULL && tb_build_put(session, to, bytes, size);
        tb_free(bytes);
        tb_str_free(NULL, to);
        tb_str_free(NULL, from);
    }
    return good;
}

static bool tb_build_sign(tb_build_session *session, const char *bundle)
{
    char *const signed_path =
        tb_build_join(session->dist_folder, bundle != NULL ? bundle : session->program);
    const bool good = tb_build_host_sign(session, signed_path);
    tb_str_free(NULL, signed_path);
    return good;
}

/* ---------------------------------------------------------------------------
 * The check of what was made.
 * ------------------------------------------------------------------------- */

/* Runs the program for its version. False, said. */
static bool tb_build_check_version(const tb_build_session *session, const char *program)
{
    static const char *const arguments[] = {"--version"};
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    const char *const version = session->project.version;

    command.program = program;
    command.arguments = arguments;
    command.argument_count = 1;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = TB_PROCESS_PIPE_CAPTURE;
    command.error = TB_PROCESS_PIPE_CAPTURE;
    command.timeout_milliseconds = TB_BUILD_VERSION_MILLISECONDS;
    const tb_process_status status = tb_process_run(&command, &outcome);
    const bool good = status == TB_PROCESS_EXITED && outcome.exit_code == 0 &&
                      outcome.output != NULL &&
                      tb_str_find(outcome.output, 0, TB_STR_END, version) != TB_STR_NOT_FOUND;
    if (!good)
    {
        tb_build_echo(session, outcome.output != NULL ? outcome.output : "", outcome.output_length);
        tb_build_echo(session, outcome.error != NULL ? outcome.error : "", outcome.error_length);
        char *const ended = status == TB_PROCESS_EXITED
                                ? tb_fmt_string(NULL, "it exited %d", outcome.exit_code)
                                : tb_str_dup(NULL, tb_process_status_name(status));
        tb_build_error(session,
                       "badger package: error: the program, unpacked, did not answer --version "
                       "with %s: %s. An app answers where its description has .version = "
                       "PROJECT_VERSION, and a tool where its command has. --no-check packages a "
                       "program that does not [check]\n",
                       version, ended);
        tb_str_free(NULL, ended);
    }
    tb_process_outcome_release(&outcome);
    return good;
}

/* Loads the library, as a program that links it is loaded with it. False, said. */
static bool tb_build_check_loads(const tb_build_session *session, const char *path)
{
    tb_library *library = NULL;
    tb_library_error error = TB_LIBRARY_ERROR_INIT;

    if (tb_library_open(path, TB_LIBRARY_SEARCH_PATH, &library, &error) != TB_LIBRARY_OK)
    {
        tb_build_error(session,
                       "badger package: error: the library, unpacked, does not load: %s. "
                       "--no-check packages it as it is [check]\n",
                       error.message);
        return false;
    }
    tb_library_close(library);
    return true;
}

/* Whether a library ships beside the program, by the last part of its name. */
static bool tb_build_is_shipped(const tb_build_strings *files, const char *library)
{
    const char *const name = tb_build_leaf(library);
    for (size_t index = 0; index < files->count; index++)
    {
        if (tb_str_equal(tb_build_leaf(files->items[index]), name))
        {
            return true;
        }
    }
    return false;
}

/* Warns of each library that the program needs, and other machines may lack. False,
 * said, for a program that cannot be read. */
static bool tb_build_check_links(const tb_build_session *session, const char *program,
                                 const char *folder)
{
    size_t size = 0;
    uint8_t *const bytes = tb_build_read_file(program, &size);
    tb_build_strings libraries = {0};
    tb_build_strings files = {0};
    size_t links = 0;
    const bool good = bytes != NULL && tb_build_read_links(bytes, size, &libraries) &&
                      tb_build_list_files(folder, NULL, &files, &links);

    if (!good)
    {
        tb_build_error(session,
                       "badger package: error: what %s is linked to could not be read [check]\n",
                       program);
    }
    for (size_t index = 0; good && index < libraries.count; index++)
    {
        const char *const library = libraries.items[index];
        if (!tb_build_link_is_system(library) && !tb_build_is_shipped(&files, library))
        {
            tb_build_error(session,
                           "CMakeLists.txt:1:1: warning: the program needs %s, which is no part "
                           "of the system, and will not start where it is missing: link it "
                           "statically, or install() it beside the program [links]\n",
                           library);
        }
    }
    tb_build_strings_release(&files);
    tb_build_strings_release(&libraries);
    tb_free(bytes);
    return good;
}

/* That a release build has no symbols, which tell of its source and make it large. False,
 * said. */
static bool tb_build_check_symbols(const tb_build_session *session, const char *program)
{
    size_t size = 0;
    uint8_t *const bytes = tb_build_read_file(program, &size);
    bool symbols = false;
    const bool read = bytes != NULL && tb_build_read_symbols(bytes, size, &symbols);

    tb_free(bytes);
    if (read && symbols && !session->options->debug)
    {
        tb_build_error(session,
                       "CMakeLists.txt:1:1: error: the release build has debug symbols: take out "
                       "what adds them, such as /DEBUG or -g in its link options, or package the "
                       "debug build with --debug. --no-check packages it as it is [symbols]\n");
        return false;
    }
    return true;
}

/* Unpacks the archive, by CMake's reader of archives and not the writer's own, and
 * checks the program in it. False, said. */
static bool tb_build_check_archive(tb_build_native *native)
{
    tb_build_session *const session = &native->session;
    char *const unpacked = tb_build_join(native->tree, TB_BUILD_UNPACKED);
    char *const folder = tb_build_join(unpacked, session->dist_name);
    char *const program = tb_build_join(folder, session->program);
    const char *const arguments[] = {"-E", "tar", "xf", session->archive};
    const bool good =
        tb_build_remove_tree(unpacked) && tb_build_make_directories(unpacked) &&
        tb_build_run_program(session, "unpacking the archive", session->toolchain.cmake, arguments,
                             sizeof(arguments) / sizeof(arguments[0]), unpacked) &&
        tb_build_check_links(session, program, folder) &&
        tb_build_check_symbols(session, program) &&
        (tb_build_is_library(&session->project) ? tb_build_check_loads(session, program)
                                                : tb_build_check_version(session, program));

    (void)tb_build_remove_tree(unpacked);
    tb_str_free(NULL, program);
    tb_str_free(NULL, folder);
    tb_str_free(NULL, unpacked);
    return good;
}

/* ---------------------------------------------------------------------------
 * The package.
 * ------------------------------------------------------------------------- */

/* Everything after the build. False, said. */
static bool tb_build_package_native(tb_build_native *native, bool check)
{
    tb_build_session *const session = &native->session;
    tb_build_layout_paths paths = {0};
    bool good = tb_build_prepare_dist(session);

    if (good)
    {
        tb_build_choose_layout(session, &paths);
        good = tb_build_stage(native, &paths) && tb_build_put_metadata(native, paths.bundle) &&
               tb_build_write_documents(session) && tb_build_put_licenses(session, &paths) &&
               tb_build_sign(session, paths.bundle) && tb_build_write_dist(session) &&
               (!check || tb_build_check_archive(native));
    }
    /* What did not pass is not left where it could be taken for what did. */
    if (!good)
    {
        tb_build_remove_dist(session);
    }
    tb_str_free(NULL, paths.extras);
    tb_str_free(NULL, paths.bundle);
    return good;
}

int tb_project_package(const tb_project_package_options *options, char **archive)
{
    tb_build_native native = TB_ZERO;

    TB_ASSERT(options != NULL && options->directory != NULL);
    const tb_project_build_options build = {.directory = options->directory,
                                            .release = !options->debug,
                                            .verbose = options->verbose,
                                            .console = options->console,
                                            .color = options->color,
                                            .engine = options->engine,
                                            .files = options->files};
    native.packages = true;
    const bool good = tb_build_native_run(&native, &build) &&
                      tb_build_package_native(&native, !options->no_check);
    if (good)
    {
        const tb_build_session *const session = &native.session;
        const char *const checked = tb_build_is_library(&session->project)
                                        ? "; it loads from its archive"
                                        : "; it runs from its archive";
        char *const said = tb_fmt_string(
            NULL, "Packaged %s %s for %s%s%s\n", session->project.binary, session->project.version,
            session->target, options->debug ? ", with its symbols" : "",
            options->no_check ? ", not checked" : checked);
        tb_build_echo(session, said, tb_str_length(said));
        tb_str_free(NULL, said);
    }
    if (archive != NULL)
    {
        *archive = good ? tb_str_dup(NULL, native.session.archive) : NULL;
    }
    const int code = good ? TB_BUILD_EXIT_SUCCESS : native.failure;
    tb_build_flush(&native.session);
    tb_build_native_release(&native);
    return code;
}
