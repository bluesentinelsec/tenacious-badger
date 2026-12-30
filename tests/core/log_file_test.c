#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/thread.h"
#include <string.h>

/* A file handler's rotation: at a size, when told, and when it fails. Every
 * case writes in a directory of its own, removes it, and ends with
 * tb_log_shutdown(), so cases are independent. */

#define PLACE_CAPACITY 4096
/* The most a case reads back from one file. */
#define FILE_MOST ((size_t)1 << 20)

/* A directory of a case's own, and the log file's path in it. */
typedef struct place
{
    char directory[PLACE_CAPACITY];
    char path[PLACE_CAPACITY + 16];
} place;

static tb_path_view view_of(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

static void make_place(place *where)
{
    *where = TB_LITERAL(place) TB_ZERO;
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, where->directory,
                                              sizeof(where->directory)),
                         ==, TB_FS_OK);
    (void)tb_fmt_buffer(where->path, sizeof(where->path), "%s/app.log", where->directory);
}

/* The path of the kept file of a number: `app.log.2`. */
static const char *kept(const place *where, size_t number, char *path, size_t capacity)
{
    (void)tb_fmt_buffer(path, capacity, "%s.%zu", where->path, number);
    return path;
}

/* The name of one entry of a directory, or false when it is empty. */
static bool first_entry(const char *directory_path, char *name, size_t capacity)
{
    tb_directory directory = {0};
    size_t required = {0};
    bool found = false;
    TB_TEST_REQUIRE_UINT(tb_directory_open(view_of(directory_path), &directory), ==, TB_FS_OK);
    found = tb_directory_next(&directory, name, capacity, &required) == TB_FS_OK;
    TB_TEST_EXPECT_UINT(tb_directory_close(&directory), ==, TB_FS_OK);
    return found;
}

/* Removes everything the case left in a directory: files, and one level of
 * directories with files in them. An entry is removed while no enumeration
 * is open, since what one sees of a change is unspecified. */
static void remove_in(const char *directory_path, bool and_directories)
{
    char name[256] = {0};
    while (first_entry(directory_path, name, sizeof(name)))
    {
        char path[PLACE_CAPACITY + 512] = {0};
        tb_fs_info info = TB_ZERO;
        (void)tb_fmt_buffer(path, sizeof(path), "%s/%s", directory_path, name);
        if (and_directories && tb_fs_query(view_of(path), &info) == TB_FS_OK &&
            info.kind == TB_FS_DIRECTORY)
        {
            remove_in(path, false);
        }
        TB_TEST_REQUIRE_UINT(tb_fs_remove(view_of(path)), ==, TB_FS_OK);
    }
}

static void remove_place(const place *where)
{
    remove_in(where->directory, true);
    TB_TEST_EXPECT_UINT(tb_fs_remove(view_of(where->directory)), ==, TB_FS_OK);
}

static bool exists(const char *path)
{
    tb_fs_info info = TB_ZERO;
    return tb_fs_query(view_of(path), &info) == TB_FS_OK;
}

/* A file's text, to be freed with tb_free(). */
static char *read_text(const char *path)
{
    tb_fs_buffer content = {0};
    char *text = NULL;
    TB_TEST_REQUIRE_UINT(tb_fs_read_file(view_of(path), NULL, FILE_MOST, &content), ==, TB_FS_OK);
    text = (char *)tb_malloc(content.length + 1);
    memcpy(text, content.data, content.length);
    text[content.length] = '\0';
    tb_fs_buffer_free(&content);
    return text;
}

static void expect_text(const char *path, const char *expected)
{
    char *const text = read_text(path);
    TB_TEST_CONTEXT("%s", path);
    TB_TEST_EXPECT_STRING(text, ==, expected);
    tb_free(text);
}

/* A logger that writes only to a file handler of the options, each record
 * its message and a newline. The logger holds the only reference. */
static tb_log_handler *log_to(tb_log *log, const place *where, const tb_log_file_options *options)
{
    tb_log_handler *handler = NULL;
    TB_TEST_REQUIRE_UINT(tb_log_handler_open_file(where->path, options, &handler), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(handler, "{message}"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_set_propagate(log, false), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    tb_log_handler_release(handler);
    return handler;
}

/* --- rotation at a size ---------------------------------------------------------- */

/* A record that would take the file past its size rotates it first: the file
 * becomes `.1`, what was `.1` becomes `.2`, and what was the oldest kept is
 * gone. Each record is 10 bytes with its newline, and the size is 25. */
TB_TEST(core_log_file, a_file_is_rotated_when_a_record_would_take_it_past_its_size)
{
    place where = TB_ZERO;
    char path[PLACE_CAPACITY + 32] = {0};
    tb_log *const log = tb_log_get("rotating");
    tb_log_handler *handler = NULL;
    make_place(&where);
    /* A file past the number kept, as an earlier run with more would leave. */
    TB_TEST_REQUIRE_UINT(
        tb_fs_write_file(view_of(kept(&where, 5, path, sizeof(path))), "older\n", 6), ==, TB_FS_OK);
    handler =
        log_to(log, &where, TB_TEMPORARY(tb_log_file_options, .maximum_size = 25, .kept_files = 2));

    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 01"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 02"), ==, TB_LOG_OK);
    expect_text(where.path, "record 01\nrecord 02\n");
    TB_TEST_EXPECT(!exists(kept(&where, 1, path, sizeof(path))));
    /* 20 bytes and 10 more are past 25: the third record opens a new file. */
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 03"), ==, TB_LOG_OK);
    expect_text(where.path, "record 03\n");
    expect_text(kept(&where, 1, path, sizeof(path)), "record 01\nrecord 02\n");
    TB_TEST_EXPECT(!exists(kept(&where, 2, path, sizeof(path))));

    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 04"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 05"), ==, TB_LOG_OK);
    expect_text(where.path, "record 05\n");
    expect_text(kept(&where, 1, path, sizeof(path)), "record 03\nrecord 04\n");
    expect_text(kept(&where, 2, path, sizeof(path)), "record 01\nrecord 02\n");

    /* Two are kept: the oldest goes at the next rotation. */
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 06"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 07"), ==, TB_LOG_OK);
    expect_text(where.path, "record 07\n");
    expect_text(kept(&where, 1, path, sizeof(path)), "record 05\nrecord 06\n");
    expect_text(kept(&where, 2, path, sizeof(path)), "record 03\nrecord 04\n");
    TB_TEST_EXPECT(!exists(kept(&where, 3, path, sizeof(path))));
    /* What is past the number kept is not the handler's to touch. */
    expect_text(kept(&where, 5, path, sizeof(path)), "older\n");
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(handler), ==, 0);

    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    remove_place(&where);
}

/* With no file kept, a rotation empties the file. */
TB_TEST(core_log_file, a_rotation_that_keeps_nothing_empties_the_file)
{
    place where = TB_ZERO;
    char path[PLACE_CAPACITY + 32] = {0};
    tb_log *const log = tb_log_get("rotating");
    make_place(&where);
    (void)log_to(log, &where, TB_TEMPORARY(tb_log_file_options, .maximum_size = 25));
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 01"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 02"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 03"), ==, TB_LOG_OK);
    expect_text(where.path, "record 03\n");
    TB_TEST_EXPECT(!exists(kept(&where, 1, path, sizeof(path))));
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    remove_place(&where);
}

/* A record is never split: one longer than the size is written whole, in a
 * file of its own, and an empty file is never rotated. */
TB_TEST(core_log_file, a_record_longer_than_the_size_is_written_whole)
{
    place where = TB_ZERO;
    char path[PLACE_CAPACITY + 32] = {0};
    tb_log *const log = tb_log_get("rotating");
    make_place(&where);
    (void)log_to(log, &where,
                 TB_TEMPORARY(tb_log_file_options, .maximum_size = 8, .kept_files = 3));
    TB_TEST_EXPECT_UINT(tb_log_info(log, "a record of thirty-one bytes..."), ==, TB_LOG_OK);
    expect_text(where.path, "a record of thirty-one bytes...\n");
    TB_TEST_EXPECT(!exists(kept(&where, 1, path, sizeof(path))));
    TB_TEST_EXPECT_UINT(tb_log_info(log, "short"), ==, TB_LOG_OK);
    expect_text(where.path, "short\n");
    expect_text(kept(&where, 1, path, sizeof(path)), "a record of thirty-one bytes...\n");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    remove_place(&where);
}

/* What a file holds when it is opened counts toward its size, unless the
 * options empty it. With no options a file is added to and never rotated. */
TB_TEST(core_log_file, what_a_file_holds_already_counts_toward_its_size)
{
    place where = TB_ZERO;
    char path[PLACE_CAPACITY + 32] = {0};
    tb_log *const log = tb_log_get("rotating");
    make_place(&where);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(view_of(where.path), "from an earlier run\n", 20), ==,
                         TB_FS_OK);
    (void)log_to(log, &where,
                 TB_TEMPORARY(tb_log_file_options, .maximum_size = 25, .kept_files = 1));
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 01"), ==, TB_LOG_OK);
    expect_text(where.path, "record 01\n");
    expect_text(kept(&where, 1, path, sizeof(path)), "from an earlier run\n");
    TB_TEST_REQUIRE_UINT(tb_log_clear_handlers(log), ==, TB_LOG_OK);

    /* Emptied when asked, and then nothing counts. */
    (void)log_to(
        log, &where,
        TB_TEMPORARY(tb_log_file_options, .truncate = true, .maximum_size = 25, .kept_files = 1));
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 02"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 03"), ==, TB_LOG_OK);
    expect_text(where.path, "record 02\nrecord 03\n");
    expect_text(kept(&where, 1, path, sizeof(path)), "from an earlier run\n");
    TB_TEST_REQUIRE_UINT(tb_log_clear_handlers(log), ==, TB_LOG_OK);

    /* No options: added to, whatever its size. */
    (void)log_to(log, &where, NULL);
    for (size_t index = 0; index < 20; index++)
    {
        TB_TEST_EXPECT_UINT(tb_log_info(log, "record"), ==, TB_LOG_OK);
    }
    {
        tb_fs_info info = TB_ZERO;
        TB_TEST_REQUIRE_UINT(tb_fs_query(view_of(where.path), &info), ==, TB_FS_OK);
        TB_TEST_EXPECT_UINT(info.size, ==, 20 + 20 * 7);
    }
    expect_text(kept(&where, 1, path, sizeof(path)), "from an earlier run\n");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    remove_place(&where);
}

/* A handler keeps so many files, and no more. */
TB_TEST(core_log_file, the_files_kept_are_bounded)
{
    place where = TB_ZERO;
    tb_log_handler *handler = (tb_log_handler *)&where;
    make_place(&where);
    TB_TEST_EXPECT_UINT(
        tb_log_handler_open_file(where.path,
                                 TB_TEMPORARY(tb_log_file_options, .maximum_size = 1,
                                              .kept_files = TB_LOG_KEPT_FILES_MOST + 1),
                                 &handler),
        ==, TB_LOG_TOO_LARGE);
    TB_TEST_EXPECT_POINTER(handler, ==, NULL);
    TB_TEST_EXPECT(!exists(where.path));
    TB_TEST_EXPECT_UINT(
        tb_log_handler_open_file(where.path,
                                 TB_TEMPORARY(tb_log_file_options, .maximum_size = 1,
                                              .kept_files = TB_LOG_KEPT_FILES_MOST),
                                 &handler),
        ==, TB_LOG_OK);
    tb_log_handler_release(handler);
    remove_place(&where);
}

/* --- rotation when told ---------------------------------------------------------- */

/* tb_log_handler_rotate() is the primitive: it rotates a file of any size,
 * for a program that rotates by a rule of its own. */
TB_TEST(core_log_file, a_file_is_rotated_when_told)
{
    place where = TB_ZERO;
    char path[PLACE_CAPACITY + 32] = {0};
    tb_log *const log = tb_log_get("rotating");
    tb_log_handler *handler = NULL;
    tb_log_handler *const other = tb_log_handler_create_stdout();
    make_place(&where);
    handler = log_to(log, &where, TB_TEMPORARY(tb_log_file_options, .kept_files = 2));
    TB_TEST_EXPECT_UINT(tb_log_info(log, "before"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_rotate(handler), ==, TB_LOG_OK);
    expect_text(where.path, "");
    expect_text(kept(&where, 1, path, sizeof(path)), "before\n");
    TB_TEST_EXPECT_UINT(tb_log_info(log, "after"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_rotate(handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_rotate(handler), ==, TB_LOG_OK);
    expect_text(where.path, "");
    expect_text(kept(&where, 1, path, sizeof(path)), "");
    expect_text(kept(&where, 2, path, sizeof(path)), "after\n");
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(handler), ==, 0);
    /* Only a file handler has a file to rotate. */
    TB_TEST_EXPECT_UINT(tb_log_handler_rotate(other), ==, TB_LOG_INVALID);
    tb_log_handler_release(other);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    remove_place(&where);
}

/* --- a rotation that fails ------------------------------------------------------- */

/* A rotation that cannot be made loses no record: the handler writes on to
 * the same file. The failure is counted, the call that met it is IO, and
 * the rotation is not tried again at every record. Once it can be made, it
 * is. Here `app.log.1` is a directory that is not empty, which no file can
 * be renamed onto. */
TB_TEST(core_log_file, a_rotation_that_fails_loses_no_record)
{
    place where = TB_ZERO;
    char path[PLACE_CAPACITY + 32] = {0};
    char inside[PLACE_CAPACITY + 64] = {0};
    tb_log *const log = tb_log_get("rotating");
    tb_log_handler *handler = NULL;
    make_place(&where);
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(view_of(kept(&where, 1, path, sizeof(path)))), ==,
                         TB_FS_OK);
    (void)tb_fmt_buffer(inside, sizeof(inside), "%s/in the way", path);
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(view_of(inside), "x", 1), ==, TB_FS_OK);
    handler =
        log_to(log, &where, TB_TEMPORARY(tb_log_file_options, .maximum_size = 25, .kept_files = 1));

    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 01"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 02"), ==, TB_LOG_OK);
    /* The third needs a rotation, which fails; it is written all the same. */
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 03"), ==, TB_LOG_IO);
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(handler), ==, 1);
    expect_text(where.path, "record 01\nrecord 02\nrecord 03\n");
    /* The next records do not try again so soon: they are written, and are OK. */
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 04"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 05"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(handler), ==, 1);
    expect_text(where.path, "record 01\nrecord 02\nrecord 03\nrecord 04\nrecord 05\n");
    /* Told to, it tries, fails again, and still has its file. */
    TB_TEST_EXPECT_UINT(tb_log_handler_rotate(handler), ==, TB_LOG_IO);
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(handler), ==, 2);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 06"), ==, TB_LOG_OK);
    expect_text(where.path, "record 01\nrecord 02\nrecord 03\nrecord 04\nrecord 05\nrecord 06\n");

    /* With the way clear, the rotation is made, and rotation by size works
     * again from there. */
    TB_TEST_REQUIRE_UINT(tb_fs_remove(view_of(inside)), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_fs_remove(view_of(path)), ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_rotate(handler), ==, TB_LOG_OK);
    expect_text(where.path, "");
    expect_text(path, "record 01\nrecord 02\nrecord 03\nrecord 04\nrecord 05\nrecord 06\n");
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 07"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 08"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 09"), ==, TB_LOG_OK);
    expect_text(where.path, "record 09\n");
    expect_text(path, "record 07\nrecord 08\n");
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(handler), ==, 2);

    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    remove_place(&where);
}

/* --- formatters and threads ------------------------------------------------------ */

/* A formatter of the program's own keeps the handler's rotation: the escape
 * hatch replaces how a line is written, and nothing else. */
static void format_shouting(void *context, const tb_log_record *record, tb_log_sink *sink,
                            void *output)
{
    (void)context;
    sink(output, "! ", 2);
    sink(output, record->message, record->length);
}

TB_TEST(core_log_file, a_formatter_function_keeps_the_files_rotation)
{
    place where = TB_ZERO;
    char path[PLACE_CAPACITY + 32] = {0};
    tb_log *const log = tb_log_get("rotating");
    tb_log_handler *handler = NULL;
    make_place(&where);
    handler =
        log_to(log, &where, TB_TEMPORARY(tb_log_file_options, .maximum_size = 25, .kept_files = 1));
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_formatter_function(handler, format_shouting, NULL), ==,
                         TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 1"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 2"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "record 3"), ==, TB_LOG_OK);
    expect_text(where.path, "! record 3\n");
    expect_text(kept(&where, 1, path, sizeof(path)), "! record 1\n! record 2\n");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    remove_place(&where);
}

#define WRITERS 4
#define RECORDS_EACH 120
/* Enough files that none of the threads' records is rotated away. */
#define KEPT_FOR_THREADS 200

typedef struct writer
{
    tb_log *log;
    unsigned id;
    size_t failures;
} writer;

static void write_records(void *context)
{
    writer *const state = (writer *)context;
    for (unsigned sequence = 0; sequence < RECORDS_EACH; sequence++)
    {
        if (tb_log_info(state->log, "<%u:%u>", state->id, sequence) != TB_LOG_OK)
        {
            state->failures++;
        }
    }
}

/* Reads a file's lines, each `<writer:sequence>`, and checks that every
 * writer's come in the order it wrote them. Returns how many lines. */
static size_t check_lines(const char *path, unsigned next[WRITERS])
{
    char *const text = read_text(path);
    const char *line = text;
    size_t lines = {0};
    while (*line != '\0')
    {
        char expected[32] = {0};
        const size_t found = tb_str_find_char(line, 0, TB_STR_END, '\n');
        unsigned id = {0};
        TB_TEST_REQUIRE_UINT(found, !=, TB_STR_NOT_FOUND);
        TB_TEST_REQUIRE(line[0] == '<' && line[1] >= '0' && line[1] < '0' + WRITERS);
        id = (unsigned)(line[1] - '0');
        (void)tb_fmt_buffer(expected, sizeof(expected), "<%u:%u>\n", id, next[id]);
        TB_TEST_REQUIRE_UINT(found + 1, ==, tb_str_length(expected));
        TB_TEST_REQUIRE(memcmp(line, expected, found + 1) == 0);
        next[id]++;
        lines++;
        line += found + 1;
    }
    tb_free(text);
    return lines;
}

/* Threads log to one file that rotates under them: every record is in one
 * of the files, whole and once, and from the oldest file to the newest each
 * thread's records are in the order it wrote them. */
TB_TEST(core_log_file, records_stay_whole_while_threads_log_to_a_file_that_rotates)
{
    place where = TB_ZERO;
    char path[PLACE_CAPACITY + 32] = {0};
    tb_log *const log = tb_log_get("rotating");
    tb_log_handler *handler = NULL;
    tb_thread threads[WRITERS] = TB_ZERO;
    writer writers[WRITERS] = TB_ZERO;
    unsigned next[WRITERS] = {0};
    size_t lines = {0};
    size_t files = {0};
    make_place(&where);
    handler = log_to(
        log, &where,
        TB_TEMPORARY(tb_log_file_options, .maximum_size = 256, .kept_files = KEPT_FOR_THREADS));
    for (unsigned index = 0; index < WRITERS; index++)
    {
        writers[index] = TB_LITERAL(writer){log, index, 0};
        tb_thread_create(&threads[index], write_records, &writers[index]);
    }
    for (size_t index = 0; index < WRITERS; index++)
    {
        tb_thread_join(&threads[index]);
        TB_TEST_EXPECT_UINT(writers[index].failures, ==, 0);
    }
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(handler), ==, 0);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);

    /* The oldest is the highest number there is. */
    for (size_t number = KEPT_FOR_THREADS; number >= 1; number--)
    {
        if (exists(kept(&where, number, path, sizeof(path))))
        {
            tb_fs_info info = TB_ZERO;
            TB_TEST_REQUIRE_UINT(tb_fs_query(view_of(path), &info), ==, TB_FS_OK);
            TB_TEST_EXPECT_UINT(info.size, <=, 256);
            lines += check_lines(path, next);
            files++;
        }
    }
    lines += check_lines(where.path, next);
    TB_TEST_EXPECT_UINT(lines, ==, WRITERS * RECORDS_EACH);
    /* It did rotate, many times. */
    TB_TEST_EXPECT_UINT(files, >, 8);
    TB_TEST_EXPECT_UINT(files, <, KEPT_FOR_THREADS);
    for (size_t index = 0; index < WRITERS; index++)
    {
        TB_TEST_EXPECT_UINT(next[index], ==, RECORDS_EACH);
    }
    remove_place(&where);
}

/* --- contracts ------------------------------------------------------------------- */

static void bad_file_contract(void *context)
{
    const size_t *const choice = (const size_t *)context;
    tb_log_handler *handler = NULL;
    switch (*choice)
    {
    case 0:
        (void)tb_log_handler_open_file(NULL, NULL, &handler);
        break;
    case 1:
        (void)tb_log_handler_open_file("app.log", NULL, NULL);
        break;
    case 2:
        (void)tb_log_handler_rotate(NULL);
        break;
    default:
        break;
    }
}

TB_TEST(core_log_file, required_arguments_are_asserted)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("assertions disabled");
    }
    for (size_t choice = 0; choice < 3; choice++)
    {
        TB_TEST_CONTEXT("choice %zu", choice);
        TB_TEST_EXPECT_TRAP(bad_file_contract, &choice, "assertion failed");
    }
}
