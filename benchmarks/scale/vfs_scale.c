/* The VFS at scale: 10,000 files, the nearest thing the engine has to a
 * game's assets today, in a package held in memory and in a real directory:
 * mounted, asked after, and opened and read, in an order shuffled from a
 * fixed seed.
 *
 * An operation is a file. The package's numbers are the VFS's own work:
 * its index and its names. The directory's are this machine's file system
 * as much as the engine: its files are made in the system's temporary
 * directory before the cases run, which takes seconds and is not timed, and
 * removed after. */
#include "tb_bench.h"

#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/package.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"

#include <stddef.h>
#include <stdint.h>

#define VFS_SCALE_FILES ((size_t)10000)
#define VFS_SCALE_NAME_CAPACITY ((size_t)48)
#define VFS_SCALE_FILE_SIZE ((size_t)256)
#define VFS_SCALE_SEED UINT64_C(4096)

/* The files are in this many directories, as assets are in folders. */
#define VFS_SCALE_GROUPS ((size_t)16)

typedef struct vfs_scale
{
    size_t files;
    char (*names)[VFS_SCALE_NAME_CAPACITY]; /* Each file's name in the VFS. */
    size_t *order;                          /* Every index once, shuffled. */
    tb_stream package;                      /* The package's bytes. */
    const unsigned char *package_bytes;
    size_t package_length;
    char *directory; /* The real directory, or "" before it is made. */
    char *path;      /* Room for the path of one file in it. */
    tb_vfs *vfs;
} vfs_scale;

/* What a file holds: bytes from its number, so that no two are alike. */
static void fill_file(unsigned char *bytes, size_t index)
{
    uint64_t random = VFS_SCALE_SEED + index;

    for (size_t byte = 0; byte < VFS_SCALE_FILE_SIZE; byte++)
    {
        bytes[byte] = (unsigned char)tb_bench_random(&random);
    }
}

/* ---------------------------------------------------------------------------
 * The cases, over whatever is mounted.
 * ------------------------------------------------------------------------- */

static void create_vfs(void *context)
{
    vfs_scale *const scale = (vfs_scale *)context;

    scale->vfs = tb_vfs_create(NULL);
}

static void destroy_vfs(void *context)
{
    vfs_scale *const scale = (vfs_scale *)context;

    tb_vfs_destroy(scale->vfs);
    scale->vfs = NULL;
}

static void run_mount_package(void *context)
{
    const vfs_scale *const scale = (const vfs_scale *)context;

    tb_bench_keep(tb_vfs_mount_archive_memory(scale->vfs, "", 0, scale->package_bytes,
                                              scale->package_length, NULL, 0) == TB_VFS_OK);
}

static void run_mount_directory(void *context)
{
    const vfs_scale *const scale = (const vfs_scale *)context;

    tb_bench_keep(tb_vfs_mount_directory(scale->vfs, "", 0, scale->directory, 0) == TB_VFS_OK);
}

static void mount_package(void *context)
{
    create_vfs(context);
    run_mount_package(context);
}

static void mount_directory(void *context)
{
    create_vfs(context);
    run_mount_directory(context);
}

static void run_query(void *context)
{
    const vfs_scale *const scale = (const vfs_scale *)context;
    uint64_t found = 0;

    for (size_t index = 0; index < scale->files; index++)
    {
        const char *const name = scale->names[scale->order[index]];
        tb_vfs_info info = TB_ZERO;

        if (tb_vfs_query(scale->vfs, name, tb_str_length(name), &info) == TB_VFS_OK)
        {
            found++;
        }
    }
    tb_bench_keep(found);
}

static void run_open(void *context)
{
    const vfs_scale *const scale = (const vfs_scale *)context;
    unsigned char bytes[VFS_SCALE_FILE_SIZE] = {0};
    uint64_t total = 0;

    for (size_t index = 0; index < scale->files; index++)
    {
        const char *const name = scale->names[scale->order[index]];
        tb_stream stream = {0};
        size_t count = 0;

        if (tb_vfs_open(scale->vfs, name, tb_str_length(name), NULL, &stream) != TB_VFS_OK)
        {
            continue;
        }
        (void)tb_stream_read(&stream, bytes, sizeof(bytes), &count);
        total += count;
        (void)tb_stream_close(&stream);
    }
    tb_bench_keep(total);
}

/* ---------------------------------------------------------------------------
 * A package in memory.
 * ------------------------------------------------------------------------- */

static void measure_package(tb_bench *bench, vfs_scale *scale)
{
    const tb_bench_case cases[3] = {
        {.name = "10,000 files in a package in memory: mount it, a file",
         .variant = "tb_vfs_mount_archive_memory",
         .operations = (double)scale->files,
         .setup = create_vfs,
         .run = run_mount_package,
         .teardown = destroy_vfs,
         .context = scale},
        {.name = "10,000 files in a package in memory: ask what one is",
         .variant = "tb_vfs_query",
         .operations = (double)scale->files,
         .setup = mount_package,
         .run = run_query,
         .teardown = destroy_vfs,
         .context = scale},
        {.name = "10,000 files in a package in memory: open one and read its 256 bytes",
         .variant = "tb_vfs_open",
         .operations = (double)scale->files,
         .setup = mount_package,
         .run = run_open,
         .teardown = destroy_vfs,
         .context = scale},
    };
    tb_package_writer *writer = NULL;
    unsigned char bytes[VFS_SCALE_FILE_SIZE] = {0};

    tb_stream_open_buffer(NULL, &scale->package);
    (void)tb_package_writer_create(&scale->package, NULL, NULL, &writer);
    for (size_t index = 0; index < scale->files; index++)
    {
        fill_file(bytes, index);
        (void)tb_package_add(writer, scale->names[index], tb_str_length(scale->names[index]), bytes,
                             sizeof(bytes), 0);
    }
    (void)tb_package_writer_finish(writer);
    tb_package_writer_destroy(writer);
    scale->package_bytes = tb_stream_buffer_bytes(&scale->package, &scale->package_length);
    for (size_t index = 0; index < 3; index++)
    {
        tb_bench_measure(bench, "scale_vfs", &cases[index], 1);
    }
    (void)tb_stream_close(&scale->package);
}

/* ---------------------------------------------------------------------------
 * A directory on disk.
 * ------------------------------------------------------------------------- */

static tb_path_view view_of(const char *text)
{
    return TB_LITERAL(tb_path_view){text, tb_str_length(text)};
}

/* The path on disk of a name in the directory: the name's slashes are the
 * directory's on every platform the engine runs on, or are taken as such. */
static bool disk_path(const vfs_scale *scale, const char *name)
{
    return tb_bench_temp_path(scale->directory, name, scale->path);
}

/* Make the directory and every file in it. Returns whether all were made. */
static bool make_directory(vfs_scale *scale)
{
    unsigned char bytes[VFS_SCALE_FILE_SIZE] = {0};
    char group[VFS_SCALE_NAME_CAPACITY] = {0};

    if (!tb_bench_temp_directory(scale->directory))
    {
        return false;
    }
    for (size_t index = 0; index < VFS_SCALE_GROUPS; index++)
    {
        (void)tb_fmt_buffer(group, sizeof(group), "assets/group-%02zu", index);
        if (!disk_path(scale, group) || tb_fs_make_directories(view_of(scale->path)) != TB_FS_OK)
        {
            return false;
        }
    }
    for (size_t index = 0; index < scale->files; index++)
    {
        fill_file(bytes, index);
        if (!disk_path(scale, scale->names[index]) ||
            tb_fs_write_file_cached(view_of(scale->path), bytes, sizeof(bytes)) != TB_FS_OK)
        {
            return false;
        }
    }
    return true;
}

/* Remove what make_directory() made, as far as it got. */
static void remove_directory(vfs_scale *scale)
{
    char group[VFS_SCALE_NAME_CAPACITY] = {0};

    for (size_t index = 0; index < scale->files; index++)
    {
        if (disk_path(scale, scale->names[index]))
        {
            (void)tb_fs_remove(view_of(scale->path));
        }
    }
    for (size_t index = 0; index < VFS_SCALE_GROUPS; index++)
    {
        (void)tb_fmt_buffer(group, sizeof(group), "assets/group-%02zu", index);
        if (disk_path(scale, group))
        {
            (void)tb_fs_remove(view_of(scale->path));
        }
    }
    if (disk_path(scale, "assets"))
    {
        (void)tb_fs_remove(view_of(scale->path));
    }
    (void)tb_fs_remove(view_of(scale->directory));
}

static void measure_directory(tb_bench *bench, vfs_scale *scale)
{
    const tb_bench_case cases[3] = {
        {.name = "10,000 files in a directory on disk: mount it",
         .variant = "tb_vfs_mount_directory",
         .operations = 1.0,
         .setup = create_vfs,
         .run = run_mount_directory,
         .teardown = destroy_vfs,
         .context = scale},
        {.name = "10,000 files in a directory on disk: ask what one is",
         .variant = "tb_vfs_query",
         .operations = (double)scale->files,
         .setup = mount_directory,
         .run = run_query,
         .teardown = destroy_vfs,
         .context = scale},
        {.name = "10,000 files in a directory on disk: open one and read its 256 bytes",
         .variant = "tb_vfs_open",
         .operations = (double)scale->files,
         .setup = mount_directory,
         .run = run_open,
         .teardown = destroy_vfs,
         .context = scale},
    };

    scale->directory = (char *)tb_calloc(TB_BENCH_PATH_CAPACITY, 1);
    scale->path = (char *)tb_calloc(TB_BENCH_PATH_CAPACITY, 1);
    if (make_directory(scale))
    {
        for (size_t index = 0; index < 3; index++)
        {
            tb_bench_measure(bench, "scale_vfs", &cases[index], 1);
        }
    }
    else
    {
        tb_bench_skip(bench, "scale_vfs",
                      "the directory cases: its files could not be made in the temporary "
                      "directory");
    }
    if (scale->directory[0] != '\0')
    {
        remove_directory(scale);
    }
    tb_free(scale->path);
    tb_free(scale->directory);
}

void tb_bench_scale_vfs(tb_bench *bench)
{
    vfs_scale scale = {0};

    if (!tb_bench_wants(bench, "scale_vfs"))
    {
        return;
    }
    scale.files = tb_bench_size(bench, VFS_SCALE_FILES);
    scale.names = (char (*)[VFS_SCALE_NAME_CAPACITY])tb_calloc(scale.files, sizeof(*scale.names));
    scale.order = (size_t *)tb_calloc(scale.files, sizeof(*scale.order));
    for (size_t index = 0; index < scale.files; index++)
    {
        (void)tb_fmt_buffer(scale.names[index], VFS_SCALE_NAME_CAPACITY,
                            "assets/group-%02zu/file-%05zu.bin", index % VFS_SCALE_GROUPS, index);
    }
    tb_bench_shuffle(scale.order, scale.files, VFS_SCALE_SEED);
    measure_package(bench, &scale);
    measure_directory(bench, &scale);
    tb_free(scale.order);
    tb_free(scale.names);
}
