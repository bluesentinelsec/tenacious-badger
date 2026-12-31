/* badger-shaderc: compiles the shaders a manifest lists, ahead of time and in
 * parallel, into a shader library for each backend asked for, as Unreal's
 * ShaderCompileWorker compiles for its cooker. It compiles through the
 * engine's own shader module, and shares the engine's shader cache, so what
 * it writes is what the engine would compile at run time, byte for byte.
 * See docs/shader-cache.md. */
#include "badger/arena.h"
#include "badger/cli.h"
#include "badger/crash.h"
#include "badger/d3dcompiler.h"
#include "badger/dxc.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/hash.h"
#include "badger/jobs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/shader.h"
#include "badger/shader_cache.h"
#include "badger/shader_library.h"
#include "badger/str.h"
#include "badger/text_builder.h"
#include "badger/version.h"
#include "badger/vfs.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#define SHADERC_MOST_ROOTS ((size_t)16)
#define SHADERC_MOST_BACKENDS ((size_t)8)
#define SHADERC_PATH_CAPACITY ((size_t)4096)
/* Bytes of a manifest at most. */
#define SHADERC_MOST_MANIFEST ((size_t)16 << 20)

static const char *shaderc_manifest_path = NULL;
static const char *shaderc_roots[SHADERC_MOST_ROOTS] = {0};
static size_t shaderc_root_count = 0;
static const char *shaderc_backends[SHADERC_MOST_BACKENDS] = {0};
static size_t shaderc_backend_count = 0;
static const char *shaderc_output = ".";
static const char *shaderc_cache_path = NULL;
static const char *shaderc_sources = NULL;
static bool shaderc_no_cache = false;
static bool shaderc_debug = false;
static bool shaderc_quiet = false;
static bool shaderc_warnings_are_errors = false;

/* A backend a library is written for, and what its shaders compile into. */
typedef struct shaderc_backend
{
    const char *name;    /* As `graphics.renderer` names it. */
    const char *library; /* Its library's file name. */
    tb_shader_target target;
} shaderc_backend;

static const shaderc_backend shaderc_known_backends[] = {
    {"d3d12", "d3d12.tbsl", TB_SHADER_TARGET_DXIL},
    {"opengl", "opengl.tbsl", TB_SHADER_TARGET_GLSL},
    {"metal", "metal.tbsl", TB_SHADER_TARGET_MSL},
    {"vulkan", "vulkan.tbsl", TB_SHADER_TARGET_SPIRV},
    {"d3d11", "d3d11.tbsl", TB_SHADER_TARGET_DXBC},
    {"software", "software.tbsl", TB_SHADER_TARGET_C},
};

/* One shader of the manifest, compiled for one backend. */
typedef struct shaderc_shader
{
    const tb_shader_manifest_entry *entry;
    tb_arena *arena; /* What the compile gave lives here. */
    tb_shader_result result;
    tb_shader_compiled compiled;
    tb_shader_key key;
    tb_shader_origin origin;
} shaderc_shader;

/* What every job of a backend shares; only read while jobs run. */
typedef struct shaderc_work
{
    const shaderc_backend *backend;
    tb_shader_loader loader;
    tb_dxc *dxc;
    tb_d3dcompiler *d3dcompiler;
    tb_shader_cache *cache;
    shaderc_shader *shaders;
} shaderc_work;

static void shaderc_compile_range(void *argument, size_t first, size_t count)
{
    shaderc_work *const work = (shaderc_work *)argument;
    for (size_t index = first; index < first + count; index++)
    {
        shaderc_shader *const shader = &work->shaders[index];
        const tb_shader_manifest_entry *const entry = shader->entry;
        tb_shader_compile_request request = TB_ZERO;
        request.source.path = entry->path;
        request.source.defines = entry->defines;
        request.source.define_count = entry->define_count;
        request.source.loader = &work->loader;
        request.entry_point = entry->entry_point;
        request.stage = entry->stage;
        request.target = work->backend->target;
        request.flags = shaderc_debug ? TB_SHADER_COMPILE_DEBUG : 0u;
        request.dxc = work->dxc;
        request.d3dcompiler = work->d3dcompiler;
        const tb_shader_lookup lookup = {.cache = work->cache};
        shader->arena = tb_arena_create(0);
        shader->result = tb_shader_compile_cached(&request, &lookup, shader->arena,
                                                  &shader->compiled, &shader->key, &shader->origin);
    }
}

/* Write a shader's errors and warnings, each as editors read it. Returns
 * whether it compiled. */
static bool shaderc_report(const shaderc_shader *shader, const char *manifest)
{
    bool warned = false;

    for (size_t index = 0; index < shader->compiled.diagnostic_count; index++)
    {
        const tb_shader_diagnostic *const diagnostic = &shader->compiled.diagnostics[index];
        char line[1024] = {0};
        (void)tb_shader_diagnostic_format(diagnostic, line, sizeof(line));
        (void)tb_fmt_print_error("%s\n", line);
        warned = warned || diagnostic->severity == TB_SHADER_WARNING;
    }
    if (shader->result == TB_SHADER_OK && !(warned && shaderc_warnings_are_errors))
    {
        return true;
    }
    (void)tb_fmt_print_error(
        "%s(%zu,1): error: %s %s of %s did not compile: %s\n", manifest, shader->entry->line,
        tb_shader_stage_name(shader->entry->stage), shader->entry->entry_point, shader->entry->path,
        shader->result == TB_SHADER_OK ? "a warning is an error (--warnings-as-errors)"
                                       : tb_shader_result_name(shader->result));
    return false;
}

static bool shaderc_write_library(const shaderc_work *work, size_t count, const char *compiler)
{
    tb_path_view target = TB_ZERO;
    tb_shader_library_writer *const writer = tb_shader_library_writer_create();
    tb_arena *const arena = tb_arena_create(0);
    char *path = NULL;
    tb_path_result joined = TB_PATH_OK;
    const void *bytes = NULL;
    size_t size = 0;
    bool written = false;
    size_t cached = 0;
    for (size_t index = 0; index < count; index++)
    {
        const shaderc_shader *const shader = &work->shaders[index];
        (void)tb_shader_library_writer_add(writer, &shader->key, shader->compiled.code,
                                           shader->compiled.code_size);
        cached += shader->origin == TB_SHADER_ORIGIN_CACHE ? 1u : 0u;
    }
    const tb_path_view output = {shaderc_output, tb_str_length(shaderc_output)};
    const tb_path_view name = {work->backend->library, tb_str_length(work->backend->library)};
    path = tb_path_join_new(NULL, tb_fs_native_style(), output, name, &joined);
    if (path == NULL || tb_fs_make_directories(output) != TB_FS_OK)
    {
        (void)tb_fmt_print_error("badger-shaderc: error: cannot make the directory %s\n",
                                 shaderc_output);
        goto cleanup;
    }
    if (!tb_shader_library_writer_finish(writer, compiler, arena, &bytes, &size))
    {
        (void)tb_fmt_print_error("badger-shaderc: error: %s's library is too large\n",
                                 work->backend->name);
        goto cleanup;
    }
    target = TB_LITERAL(tb_path_view){path, tb_str_length(path)};
    if (tb_fs_replace_file(target, bytes, size) != TB_FS_OK)
    {
        (void)tb_fmt_print_error("badger-shaderc: error: cannot write %s\n", path);
        goto cleanup;
    }
    written = true;
    if (!shaderc_quiet)
    {
        (void)tb_fmt_print("badger-shaderc: %s: %zu shaders, %zu of them from the cache, into %s\n",
                           work->backend->name, count, cached, path);
    }
cleanup:
    tb_str_free(NULL, path);
    tb_arena_destroy(arena);
    tb_shader_library_writer_destroy(writer);
    return written;
}

/* Write a file of a directory; false, reported, when it cannot be. */
static bool shaderc_write_source(const char *directory, const char *file, tb_text_builder *text)
{
    const tb_path_view output = {directory, tb_str_length(directory)};
    const tb_path_view name = {file, tb_str_length(file)};
    tb_path_result joined = TB_PATH_OK;
    char *const path = tb_path_join_new(NULL, tb_fs_native_style(), output, name, &joined);
    const tb_text bytes = tb_text_builder_text(text);
    bool written = path != NULL && tb_fs_make_directories(output) == TB_FS_OK;

    if (written)
    {
        const tb_path_view target = {path, tb_str_length(path)};
        written = tb_fs_replace_file(target, bytes.bytes, bytes.length) == TB_FS_OK;
    }
    if (!written)
    {
        (void)tb_fmt_print_error("badger-shaderc: error: cannot write %s in %s\n", file, directory);
    }
    tb_str_free(NULL, path);
    return written;
}

/* A shader's name in C: its file's, without directories or extension, and its
 * entry point's. */
static void shaderc_append_name(tb_text_builder *text, const tb_shader_manifest_entry *entry)
{
    const tb_path_view path = {entry->path, tb_str_length(entry->path)};
    tb_path_parts parts = TB_ZERO;

    if (tb_path_parse(TB_PATH_POSIX, path, &parts) == TB_PATH_OK)
    {
        const tb_text stem = {parts.stem.length, parts.stem.data};
        tb_text_builder_append(text, stem);
    }
    tb_text_builder_append_format(text, "_%s", entry->entry_point);
}

/* Whether an earlier shader compiled into the same C, whose function serves both. */
static bool shaderc_is_repeated(const shaderc_work *work, size_t index)
{
    const tb_shader_compiled *const compiled = &work->shaders[index].compiled;

    for (size_t before = 0; before < index; before++)
    {
        const tb_shader_compiled *const other = &work->shaders[before].compiled;
        if (other->code_size == compiled->code_size &&
            memcmp(other->code, compiled->code, compiled->code_size) == 0)
        {
            return true;
        }
    }
    return false;
}

/* Write the shaders as C files for the software renderer to be built with, and the
 * table of them by which it finds one. */
static bool shaderc_write_sources(const shaderc_work *work, size_t count)
{
    tb_text_builder table = {0};
    tb_text_builder names = {0};
    size_t files = 0;
    bool written = true;

    for (size_t index = 0; index < count && written; index++)
    {
        const shaderc_shader *const shader = &work->shaders[index];
        const tb_text code = {shader->compiled.code_size, (const char *)shader->compiled.code};
        tb_text_builder name = {0};
        tb_text_builder file = {0};
        tb_text_builder text = {0};
        if (shaderc_is_repeated(work, index))
        {
            continue;
        }
        shaderc_append_name(&name, shader->entry);
        tb_text_builder_append_format(&file, "%s.c", tb_text_builder_cstr(&name));
        tb_text_builder_append_format(
            &text,
            "/* clang-format off */\n"
            "/* %s of %s, written by badger-shaderc: do not edit (docs/shaders.md). */\n"
            "/* coverage-off: which way a shader goes is its own tests' to cover */\n"
            "#include \"soft_shaders.h\"\n\n"
            "#define TB_SOFT_NAME tb_soft_shader_%s\n"
            "#define TB_SOFT_HASH UINT64_C(0x%016" PRIx64 ")\n\n",
            shader->entry->entry_point, shader->entry->path, tb_text_builder_cstr(&name),
            tb_hash_bytes(shader->compiled.code, shader->compiled.code_size));
        tb_text_builder_append(&text, code);
        tb_text_builder_append(&text, TB_TEXT("/* coverage-on */\n"));
        tb_text_builder_append_format(&names, "extern const tb_soft_shader tb_soft_shader_%s;\n",
                                      tb_text_builder_cstr(&name));
        tb_text_builder_append_format(&table, "    &tb_soft_shader_%s,\n",
                                      tb_text_builder_cstr(&name));
        written = shaderc_write_source(shaderc_sources, tb_text_builder_cstr(&file), &text);
        files++;
        tb_text_builder_release(&text);
        tb_text_builder_release(&file);
        tb_text_builder_release(&name);
    }
    if (written)
    {
        tb_text_builder text = {0};
        tb_text_builder_append(
            &text, TB_TEXT("/* clang-format off */\n"
                           "/* Shaders for the software renderer, written by badger-shaderc: do "
                           "not edit (docs/shaders.md). */\n"
                           "#ifndef TB_SOFT_SHADERS_H\n#define TB_SOFT_SHADERS_H\n\n"
                           "#include \"soft_shader.h\"\n\n"));
        tb_text_builder_append(&text, tb_text_builder_text(&names));
        tb_text_builder_append_format(&text,
                                      "\n#define TB_SOFT_SHADER_COUNT %zu\n"
                                      "extern const tb_soft_shader *const "
                                      "tb_soft_shaders[TB_SOFT_SHADER_COUNT];\n\n#endif\n",
                                      files);
        written = shaderc_write_source(shaderc_sources, "soft_shaders.h", &text);
        tb_text_builder_release(&text);
    }
    if (written)
    {
        tb_text_builder text = {0};
        tb_text_builder_append(
            &text, TB_TEXT("/* clang-format off */\n"
                           "/* Written by badger-shaderc: do not edit (docs/shaders.md). */\n"
                           "#include \"soft_shaders.h\"\n\n"
                           "const tb_soft_shader *const tb_soft_shaders[TB_SOFT_SHADER_COUNT] = "
                           "{\n"));
        tb_text_builder_append(&text, tb_text_builder_text(&table));
        tb_text_builder_append(&text, TB_TEXT("};\n"));
        written = shaderc_write_source(shaderc_sources, "soft_shaders.c", &text);
        tb_text_builder_release(&text);
    }
    tb_text_builder_release(&names);
    tb_text_builder_release(&table);
    return written;
}

/* Compile every shader of the manifest for a backend, then write its library. */
static bool shaderc_build(const shaderc_backend *backend, const tb_shader_manifest *manifest,
                          tb_vfs *vfs, tb_shader_cache *cache, tb_jobs *jobs)
{
    tb_dxc *dxc = NULL;
    tb_dxc_error error = TB_DXC_ERROR_INIT;
    tb_d3dcompiler *d3dcompiler = NULL;
    tb_d3dcompiler_error d3dcompiler_error = TB_D3DCOMPILER_ERROR_INIT;
    const char *compiler = NULL;
    bool built = true;
    if (backend->target == TB_SHADER_TARGET_DXIL && tb_dxc_open(&dxc, &error) != TB_DXC_OK)
    {
        (void)tb_fmt_print_error("badger-shaderc: error: %s needs DXC: %s\n", backend->name,
                                 error.message);
        return false;
    }
    if (backend->target == TB_SHADER_TARGET_DXBC &&
        tb_d3dcompiler_open(&d3dcompiler, &d3dcompiler_error) != TB_D3DCOMPILER_OK)
    {
        (void)tb_fmt_print_error("badger-shaderc: error: %s needs D3DCompiler: %s\n", backend->name,
                                 d3dcompiler_error.message);
        return false;
    }
    compiler = backend->target == TB_SHADER_TARGET_GLSL    ? "badger-glsl410"
               : backend->target == TB_SHADER_TARGET_MSL   ? "badger-msl"
               : backend->target == TB_SHADER_TARGET_SPIRV ? "badger-spirv"
               : backend->target == TB_SHADER_TARGET_C     ? "badger-c"
               : dxc != NULL                               ? tb_dxc_version(dxc)
                                                           : tb_d3dcompiler_version(d3dcompiler);
    shaderc_work work = {0};
    work.backend = backend;
    work.loader = tb_shader_vfs_loader(vfs);
    work.dxc = dxc;
    work.d3dcompiler = d3dcompiler;
    work.cache = cache;
    work.shaders = (shaderc_shader *)tb_calloc(
        manifest->entry_count == 0 ? 1 : manifest->entry_count, sizeof(shaderc_shader));
    size_t count = 0;
    for (size_t index = 0; index < manifest->entry_count; index++)
    {
        if ((backend->target == TB_SHADER_TARGET_GLSL || backend->target == TB_SHADER_TARGET_C) &&
            manifest->entries[index].stage == TB_SHADER_STAGE_COMPUTE)
        {
            continue; /* Neither macOS's OpenGL nor the software renderer has a compute stage. */
        }
        if (!tb_shader_manifest_entry_is_for(&manifest->entries[index], backend->name))
        {
            continue; /* It needs what other backends have. */
        }
        work.shaders[count++].entry = &manifest->entries[index];
    }
    tb_jobs_for(jobs, count, 1, shaderc_compile_range, &work);
    for (size_t index = 0; index < count; index++)
    {
        built = shaderc_report(&work.shaders[index], shaderc_manifest_path) && built;
    }
    if (built)
    {
        built = shaderc_write_library(&work, count, compiler);
    }
    if (built && backend->target == TB_SHADER_TARGET_C && shaderc_sources != NULL)
    {
        built = shaderc_write_sources(&work, count);
    }
    for (size_t index = 0; index < count; index++)
    {
        tb_arena_destroy(work.shaders[index].arena);
    }
    tb_free(work.shaders);
    tb_d3dcompiler_close(d3dcompiler);
    tb_dxc_close(dxc);
    return built;
}

/* The backend a name names; NULL, reported, for one with no compiler yet. */
static const shaderc_backend *shaderc_find_backend(const char *name)
{
    for (size_t index = 0; index < TB_CLI_COUNT_OF(shaderc_known_backends); index++)
    {
        if (tb_str_equal(shaderc_known_backends[index].name, name))
        {
            return &shaderc_known_backends[index];
        }
    }
    (void)tb_fmt_print_error(
        "badger-shaderc: error: no shader library is written for '%s' yet; "
        "the backends with libraries are: d3d12, d3d11, metal, opengl, vulkan, software\n",
        name);
    return NULL;
}

/* Read the manifest; false, with its errors written, when it cannot be. */
static bool shaderc_read_manifest(tb_arena *arena, tb_shader_manifest *manifest)
{
    tb_fs_buffer text = {0};
    const tb_path_view path = {shaderc_manifest_path, tb_str_length(shaderc_manifest_path)};
    const tb_fs_result read = tb_fs_read_file(path, NULL, SHADERC_MOST_MANIFEST, &text);
    if (read != TB_FS_OK)
    {
        (void)tb_fmt_print_error("badger-shaderc: error: cannot read %s: %s\n",
                                 shaderc_manifest_path, tb_fs_result_name(read));
        return false;
    }
    const tb_shader_result result = tb_shader_manifest_read((const char *)text.data, text.length,
                                                            shaderc_manifest_path, arena, manifest);
    tb_fs_buffer_free(&text);
    for (size_t index = 0; index < manifest->diagnostic_count; index++)
    {
        char line[1024] = {0};
        (void)tb_shader_diagnostic_format(&manifest->diagnostics[index], line, sizeof(line));
        (void)tb_fmt_print_error("%s\n", line);
    }
    return result == TB_SHADER_OK;
}

/* Mount each root at the top of the VFS, later roots over earlier ones. */
static bool shaderc_mount_roots(tb_vfs *vfs)
{
    for (size_t index = 0; index < shaderc_root_count; index++)
    {
        const tb_vfs_result mounted =
            tb_vfs_mount_directory(vfs, "", 0, shaderc_roots[index], (int)index);
        if (mounted != TB_VFS_OK)
        {
            (void)tb_fmt_print_error("badger-shaderc: error: cannot read shaders from %s: %s; "
                                     "give an absolute path to a directory\n",
                                     shaderc_roots[index], tb_vfs_result_name(mounted));
            return false;
        }
    }
    return true;
}

/* Open the shader cache: the one given, or the user's own, which the engine
 * shares. A cache that cannot be opened is no error: compiles go on without. */
static tb_shader_cache *shaderc_open_cache(void)
{
    char path[SHADERC_PATH_CAPACITY] = {0};
    tb_shader_cache *cache = NULL;
    if (shaderc_no_cache)
    {
        return NULL;
    }
    const char *directory = shaderc_cache_path;
    if (directory == NULL)
    {
        if (!tb_shader_cache_default_directory(path, sizeof(path)))
        {
            (void)tb_fmt_print_error("badger-shaderc: warning: this system has no cache "
                                     "directory; compiling without the shader cache\n");
            return NULL;
        }
        directory = path;
    }
    if (tb_shader_cache_open(directory, &cache) != TB_SHADER_CACHE_OK)
    {
        (void)tb_fmt_print_error("badger-shaderc: warning: cannot open the shader cache %s; "
                                 "compiling without it\n",
                                 directory);
    }
    return cache;
}

static int shaderc_main(const tb_cli_outcome *outcome, void *context)
{
    tb_arena *const arena = tb_arena_create(0);
    tb_vfs *const vfs = tb_vfs_create(NULL);
    tb_shader_manifest manifest = {0};
    tb_shader_cache *cache = NULL;
    tb_jobs *jobs = NULL;
    int status = EXIT_FAILURE;
    (void)outcome;
    (void)context;
    if (!shaderc_read_manifest(arena, &manifest) || !shaderc_mount_roots(vfs))
    {
        goto cleanup;
    }
    for (size_t index = 0; index < shaderc_backend_count; index++)
    {
        if (shaderc_find_backend(shaderc_backends[index]) == NULL)
        {
            goto cleanup;
        }
    }
    if (shaderc_backend_count == 0)
    {
        (void)tb_fmt_print("badger-shaderc: no backend given; nothing to compile\n");
        status = EXIT_SUCCESS;
        goto cleanup;
    }
    cache = shaderc_open_cache();
    jobs = tb_jobs_create(NULL);
    status = EXIT_SUCCESS;
    for (size_t index = 0; index < shaderc_backend_count; index++)
    {
        const shaderc_backend *const backend = shaderc_find_backend(shaderc_backends[index]);
        if (!shaderc_build(backend, &manifest, vfs, cache, jobs))
        {
            status = EXIT_FAILURE;
        }
    }
cleanup:
    tb_jobs_destroy(jobs);
    tb_shader_cache_close(cache);
    tb_vfs_destroy(vfs);
    tb_arena_destroy(arena);
    return status;
}

static const tb_cli_option shaderc_options[] = {
    {.name = "MANIFEST",
     .help = "The manifest: the shaders to compile, one to a line.",
     .required = true,
     .text = &shaderc_manifest_path},
    {.long_name = "root",
     .name = "DIRECTORY",
     .help = "An absolute directory whose files are shaders by their virtual paths: "
             "DIRECTORY/Engine/Private/Sky.hlsl is /Engine/Private/Sky.hlsl. May be given more "
             "than once; a later root's file wins.",
     .texts = shaderc_roots,
     .capacity = SHADERC_MOST_ROOTS,
     .count = &shaderc_root_count},
    {.long_name = "backend",
     .name = "NAME",
     .help = "A backend to write a library for, as graphics.renderer names it: d3d12, d3d11, "
             "metal, opengl, vulkan or software. May be given more than once; none compiles "
             "nothing.",
     .texts = shaderc_backends,
     .capacity = SHADERC_MOST_BACKENDS,
     .count = &shaderc_backend_count},
    {.long_name = "output",
     .name = "DIRECTORY",
     .help = "Where the libraries are written, each named after its backend: d3d12.tbsl. The "
             "default is the current directory.",
     .text = &shaderc_output},
    {.long_name = "sources",
     .name = "DIRECTORY",
     .help = "Where the software backend's shaders are written as C files, which the engine is "
             "built with. The default writes none.",
     .text = &shaderc_sources},
    {.long_name = "cache",
     .name = "DIRECTORY",
     .help = "The shader cache. The default is the user's, which the engine shares.",
     .text = &shaderc_cache_path},
    {.long_name = "no-cache", .help = "Compile without the cache.", .flag = &shaderc_no_cache},
    {.long_name = "debug",
     .help = "Compile for debugging: unoptimized, with the debug information PIX reads.",
     .flag = &shaderc_debug},
    {.long_name = "warnings-as-errors",
     .help = "Fail on a shader that compiles with a warning.",
     .flag = &shaderc_warnings_are_errors},
    {.short_name = 'q',
     .long_name = "quiet",
     .help = "Say only what fails.",
     .flag = &shaderc_quiet},
};

static const tb_cli_command shaderc_program = {
    .name = "badger-shaderc",
    .description = "Compile the shaders a manifest lists, ahead of time and in parallel, into a "
                   "shader library for each backend. The engine finds them there by the same "
                   "keys it compiles them by at run time, and both share the shader cache.\n\n",
    .epilog = "A manifest lists a shader on each line: its virtual path, its stage, its entry "
              "point, and any defines, as NAME or NAME=VALUE. @NAME after the entry point "
              "keeps it to one backend's library. A # begins a comment. See "
              "docs/shader-cache.md.\n\n",
    .version = TB_VERSION_STRING,
    .options = shaderc_options,
    .option_count = TB_CLI_COUNT_OF(shaderc_options),
    .run = shaderc_main,
};

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    int status = EXIT_FAILURE;

    tb_crash_catch();
    if (!tb_process_get_arguments(count, values, &arguments))
    {
        (void)tb_fmt_print_error("badger-shaderc: the command line could not be read\n");
        return EXIT_FAILURE;
    }
    status = tb_cli_run(&shaderc_program, arguments.count, arguments.values, NULL);
    tb_process_release_arguments(&arguments);
    return status;
}
