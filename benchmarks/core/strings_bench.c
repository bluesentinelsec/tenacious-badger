/* The string library benchmarks (docs/strings.md, library benchmark R): UTF-8
 * validation, counting and iteration, searching, comparison, appending and
 * hashing, each at 16 B, 64 B, 1 KiB, 64 KiB and 1 MiB.
 *
 * Every case of a size runs in one group, so that each is compared with a
 * reference from the same rounds on the same machine: the C library's
 * memchr, strlen, memcmp and strstr, which are the native rivals and are
 * vectorized where the platform's are; and a scalar reference written here,
 * which does the same work one byte or one scalar at a time, as code with no
 * fast path does. A case's operation is one byte of its text, so what is
 * printed is the time per byte, and its inverse the throughput. */
#include "tb_bench.h"

#include "badger/fmt.h"
#include "badger/hash.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/text.h"
#include "badger/text_builder.h"
#include "badger/utf8.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Bytes one run of a case goes over, whatever the size of its text: a text
 * of 16 bytes is gone over 65,536 times, one of 1 MiB once. */
#define STRINGS_WORK_BYTES ((size_t)1 << 20)
/* A byte that is never in UTF-8, for the inputs that fail. A character
 * literal, since a cast of 0xFF to a signed char is the implementation's to
 * define. */
#define STRINGS_NEVER_UTF8 '\xFF'

static const size_t strings_sizes[] = {16, 64, 1024, 65536, (size_t)1 << 20};
static const char *const strings_size_names[] = {"16 B", "64 B", "1 KiB", "64 KiB", "1 MiB"};
#define STRINGS_SIZE_COUNT (sizeof(strings_sizes) / sizeof(strings_sizes[0]))

/* The C library's functions, called through pointers. The compiler knows
 * what memchr and its peers do, and that they change nothing, so it would
 * otherwise call each once and not once a round: a pointer from the case's
 * context is a function it cannot see into, as the engine's are. */
/* The C library's searches, with the types they have in C++, where each has two. */
static const void *native_find_byte(const void *bytes, int byte, size_t length)
{
    return memchr(bytes, byte, length);
}

static const char *native_find(const char *string, const char *pattern)
{
    return strstr(string, pattern);
}

typedef struct strings_native
{
    const void *(*find_byte)(const void *bytes, int byte, size_t length);
    size_t (*length)(const char *string);
    const char *(*find)(const char *string, const char *pattern);
    int (*compare)(const void *left, const void *right, size_t length);
} strings_native;

/* One text a case works on, and how many times a run goes over it. */
typedef struct strings_input
{
    const strings_native *native;
    char *bytes; /* `length` bytes and a zero byte, for the C library. */
    size_t length;
    size_t rounds;
    tb_text pattern; /* What a search looks for, or the other side of a comparison. */
} strings_input;

/* Fills `length` bytes with a sample repeated, cut at the last character
 * that fits, and fills the few bytes left after it with ASCII, so that the
 * text is valid UTF-8 of exactly that length, and a text of 16 bytes holds
 * as many characters of its sample as fit. */
static void fill_sample(char *bytes, size_t length, const char *sample)
{
    const size_t sample_length = tb_str_length(sample);
    size_t filled = 0;

    while (filled < length)
    {
        size_t take = sample_length;

        if (take > length - filled)
        {
            (void)tb_utf8_boundary(sample, sample_length, length - filled, &take);
        }
        if (take == 0)
        {
            break;
        }
        memcpy(bytes + filled, sample, take);
        filled += take;
    }
    memset(bytes + filled, 'a', length - filled);
    bytes[length] = '\0';
}

/* Makes a text of a length from a sample, gone over enough times that a run
 * reads `work` bytes. */
static void make_input(strings_input *input, size_t length, size_t work, const char *sample)
{
    static const strings_native native = {
        .find_byte = native_find_byte,
        .length = strlen,
        .find = native_find,
        .compare = memcmp,
    };

    input->native = &native;
    input->bytes = (char *)tb_malloc(length + 1);
    input->length = length;
    input->rounds = work / length;
    if (input->rounds == 0)
    {
        input->rounds = 1;
    }
    fill_sample(input->bytes, length, sample);
}

static void release_input(strings_input *input)
{
    tb_free(input->bytes);
    input->bytes = NULL;
}

/* The case of one input: its name, variant and work, per byte. */
static tb_bench_case input_case(const char *name, const char *variant, tb_bench_function *run,
                                strings_input *input)
{
    const tb_bench_case measured = {
        .name = name,
        .variant = variant,
        .operations = (double)input->length * (double)input->rounds,
        .run = run,
        .context = input,
    };

    return measured;
}

/* ---------------------------------------------------------------------------
 * The scalar references: the same answers, one byte or one scalar at a time.
 * ------------------------------------------------------------------------- */

/* Validation and counting as code without a fast path does them: decode
 * every scalar. */
static bool scalar_count(const char *bytes, size_t length, size_t *count)
{
    size_t position = 0;
    size_t found = 0;

    while (position < length)
    {
        uint32_t scalar = 0;

        if (!tb_utf8_decode(bytes, length, position, &scalar, &position))
        {
            return false;
        }
        found++;
    }
    *count = found;
    return true;
}

/* A search that tries the pattern at every position. */
static size_t scalar_find(const char *bytes, size_t length, tb_text pattern)
{
    if (pattern.length > length)
    {
        return SIZE_MAX;
    }
    for (size_t position = 0; position + pattern.length <= length; position++)
    {
        size_t matched = 0;

        while (matched < pattern.length && bytes[position + matched] == pattern.bytes[matched])
        {
            matched++;
        }
        if (matched == pattern.length)
        {
            return position;
        }
    }
    return SIZE_MAX;
}

/* ---------------------------------------------------------------------------
 * Validation.
 * ------------------------------------------------------------------------- */

static void run_validate(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t valid = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        size_t error = 0;

        valid += tb_utf8_validate(input->bytes, input->length, &error) ? 1u : error;
    }
    tb_bench_keep(valid);
}

static void run_validate_scalar(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t valid = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        size_t count = 0;

        valid += scalar_count(input->bytes, input->length, &count) ? 1u : 0u;
    }
    tb_bench_keep(valid);
}

/* The native rivals of ASCII validation, which also read every byte: a
 * search for a byte the text does not hold, and the length of the text. */
static void run_memchr(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t found = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        found += input->native->find_byte(input->bytes, 0x80, input->length) == NULL ? 0u : 1u;
    }
    tb_bench_keep(found);
}

static void run_strlen(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        total += input->native->length(input->bytes);
    }
    tb_bench_keep(total);
}

/* Text of each width of character, as it is found: paths and code; Latin
 * text with an accent here and there; Chinese and Japanese; emoji. */
static const char strings_ascii[] = "assets/levels/level_01/geometry.mesh ";
static const char strings_two_bytes[] = "Gr\xC3\xB6\xC3\x9F"
                                        "e \xC3\xBC"
                                        "ber \xC3\x84rger "
                                        "\xC3\xB6"
                                        "ffnet T\xC3\xBCren; caf\xC3\xA9 na\xC3\xAFve ";
static const char strings_three_bytes[] = "\xE6\xBC\xA2\xE5\xAD\x97\xE3\x81\x8B\xE3\x81\xAA"
                                          "\xE4\xBA\xA4\xE3\x81\x98\xE3\x82\x8A\xE6\x96\x87"
                                          "\xE3\x80\x81";
static const char strings_four_bytes[] = "\xF0\x9F\xA6\xA1\xF0\x9F\xA6\x8A\xF0\x9F\x90\xBB "
                                         "\xF0\x9F\x8E\xAE\xF0\x9F\x95\xB9 ";

static void measure_validation(tb_bench *bench, size_t size, size_t work, const char *size_name)
{
    strings_input ascii = {0};
    strings_input two = {0};
    strings_input three = {0};
    strings_input four = {0};
    strings_input early = {0};
    strings_input late = {0};
    char names[2][64] = {{0}};

    make_input(&ascii, size, work, strings_ascii);
    make_input(&two, size, work, strings_two_bytes);
    make_input(&three, size, work, strings_three_bytes);
    make_input(&four, size, work, strings_four_bytes);
    /* Invalid ASCII: a byte that starts no sequence, an eighth of the way in
     * and in the last byte. */
    make_input(&early, size, work, strings_ascii);
    make_input(&late, size, work, strings_ascii);
    early.bytes[size / 8] = STRINGS_NEVER_UTF8;
    late.bytes[size - 1] = STRINGS_NEVER_UTF8;

    (void)tb_fmt_buffer(names[0], sizeof(names[0]), "validate UTF-8, %s", size_name);
    (void)tb_fmt_buffer(names[1], sizeof(names[1]), "find where UTF-8 fails, %s", size_name);
    {
        const tb_bench_case cases[] = {
            input_case(names[0], "memchr, ASCII", run_memchr, &ascii),
            input_case(names[0], "strlen, ASCII", run_strlen, &ascii),
            input_case(names[0], "badger, ASCII", run_validate, &ascii),
            input_case(names[0], "scalar, ASCII", run_validate_scalar, &ascii),
            input_case(names[0], "badger, 2-byte Latin", run_validate, &two),
            input_case(names[0], "badger, 3-byte CJK", run_validate, &three),
            input_case(names[0], "badger, 4-byte emoji", run_validate, &four),
            input_case(names[0], "scalar, 3-byte CJK", run_validate_scalar, &three),
        };

        tb_bench_compare(bench, "strings", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    {
        const tb_bench_case cases[] = {
            input_case(names[1], "badger, valid", run_validate, &ascii),
            input_case(names[1], "badger, an eighth in", run_validate, &early),
            input_case(names[1], "badger, last byte", run_validate, &late),
            input_case(names[1], "scalar, last byte", run_validate_scalar, &late),
        };

        tb_bench_compare(bench, "strings", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    release_input(&ascii);
    release_input(&two);
    release_input(&three);
    release_input(&four);
    release_input(&early);
    release_input(&late);
}

/* ---------------------------------------------------------------------------
 * Counting and iterating.
 * ------------------------------------------------------------------------- */

static void run_count(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        size_t count = 0;

        (void)tb_utf8_count(input->bytes, input->length, &count);
        total += count;
    }
    tb_bench_keep(total);
}

static void run_count_scalar(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        size_t count = 0;

        (void)scalar_count(input->bytes, input->length, &count);
        total += count;
    }
    tb_bench_keep(total);
}

/* Every scalar from the start, as a caller walks a text. */
static void run_iterate_forward(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t sum = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        size_t position = 0;
        uint32_t scalar = 0;

        while (tb_utf8_decode(input->bytes, input->length, position, &scalar, &position))
        {
            sum += scalar;
        }
    }
    tb_bench_keep(sum);
}

/* Every scalar from the end. */
static void run_iterate_backward(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t sum = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        size_t position = input->length;
        uint32_t scalar = 0;

        while (tb_utf8_previous(input->bytes, input->length, position, &scalar, &position))
        {
            sum += scalar;
        }
    }
    tb_bench_keep(sum);
}

static void measure_counting(tb_bench *bench, size_t size, size_t work, const char *size_name)
{
    static const char mixed[] = "a\xC3\xA9\xE6\xBC\xA2\xF0\x9F\xA6\xA1 na\xC3\xAFve \xE2\x82\xAC ";
    strings_input ascii = {0};
    strings_input text = {0};
    char name[64] = {0};

    make_input(&ascii, size, work, strings_ascii);
    make_input(&text, size, work, mixed);
    (void)tb_fmt_buffer(name, sizeof(name), "count or walk the characters, %s", size_name);
    {
        const tb_bench_case cases[] = {
            input_case(name, "count, badger, ASCII", run_count, &ascii),
            input_case(name, "count, badger, 1 to 4 bytes", run_count, &text),
            input_case(name, "count, scalar, 1 to 4 bytes", run_count_scalar, &text),
            input_case(name, "forward, 1 to 4 bytes", run_iterate_forward, &text),
            input_case(name, "backward, 1 to 4 bytes", run_iterate_backward, &text),
        };

        tb_bench_compare(bench, "strings", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    release_input(&ascii);
    release_input(&text);
}

/* ---------------------------------------------------------------------------
 * Searching.
 * ------------------------------------------------------------------------- */

static void run_find(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    const tb_text text = tb_text_make(input->bytes, input->length);
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        total += tb_text_find(text, 0, TB_TEXT_END, input->pattern);
    }
    tb_bench_keep(total);
}

static void run_find_strstr(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        total += input->native->find(input->bytes, input->pattern.bytes) == NULL ? 0u : 1u;
    }
    tb_bench_keep(total);
}

static void run_find_scalar(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        total += scalar_find(input->bytes, input->length, input->pattern);
    }
    tb_bench_keep(total);
}

static void run_find_byte(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    const tb_text text = tb_text_make(input->bytes, input->length);
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        total += tb_text_find_char(text, 0, TB_TEXT_END, '#');
    }
    tb_bench_keep(total);
}

static void run_find_byte_memchr(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        total += input->native->find_byte(input->bytes, '#', input->length) == NULL ? 0u : 1u;
    }
    tb_bench_keep(total);
}

/* The searches look for what the text does not hold, so that each goes over
 * all of it. A short pattern begins with a byte that is common in the text;
 * a long one shares its first 40 bytes with the text, so that every
 * occurrence of the sample nearly matches; and in the worst case for a
 * search, every position nearly matches: a text of one byte and a pattern of
 * that byte, ending in another. */
static void measure_searching(tb_bench *bench, size_t size, size_t work, const char *size_name)
{
    static const char short_pattern[] = "s/lev3";
    static const char long_pattern[] =
        "assets/levels/level_01/geometry.mesh assets/levels/level_01/geometry.bin";
    static const char periodic_pattern[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaab";
    strings_input prose = {0};
    strings_input prose_long = {0};
    strings_input periodic = {0};
    char names[2][64] = {{0}};

    make_input(&prose, size, work, strings_ascii);
    make_input(&prose_long, size, work, strings_ascii);
    make_input(&periodic, size, work, "a");
    prose.pattern = tb_text_make(short_pattern, sizeof(short_pattern) - 1);
    prose_long.pattern = tb_text_make(long_pattern, sizeof(long_pattern) - 1);
    periodic.pattern = tb_text_make(periodic_pattern, sizeof(periodic_pattern) - 1);
    (void)tb_fmt_buffer(names[0], sizeof(names[0]), "find a byte or a short pattern, %s",
                        size_name);
    (void)tb_fmt_buffer(names[1], sizeof(names[1]), "find a long or a periodic pattern, %s",
                        size_name);
    {
        const tb_bench_case cases[] = {
            input_case(names[0], "memchr, a byte", run_find_byte_memchr, &prose),
            input_case(names[0], "badger, a byte", run_find_byte, &prose),
            input_case(names[0], "strstr, 6 bytes", run_find_strstr, &prose),
            input_case(names[0], "badger, 6 bytes", run_find, &prose),
            input_case(names[0], "scalar, 6 bytes", run_find_scalar, &prose),
        };

        tb_bench_compare(bench, "strings", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    {
        const tb_bench_case cases[] = {
            input_case(names[1], "strstr, 72 bytes", run_find_strstr, &prose_long),
            input_case(names[1], "badger, 72 bytes", run_find, &prose_long),
            input_case(names[1], "scalar, 72 bytes", run_find_scalar, &prose_long),
            input_case(names[1], "strstr, periodic", run_find_strstr, &periodic),
            input_case(names[1], "badger, periodic", run_find, &periodic),
            input_case(names[1], "scalar, periodic", run_find_scalar, &periodic),
        };

        tb_bench_compare(bench, "strings", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    release_input(&prose);
    release_input(&prose_long);
    release_input(&periodic);
}

/* ---------------------------------------------------------------------------
 * Comparing.
 * ------------------------------------------------------------------------- */

static void run_memcmp(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        total += input->native->compare(input->bytes, input->pattern.bytes, input->length) == 0
                     ? 1u
                     : 0u;
    }
    tb_bench_keep(total);
}

static void run_compare(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    const tb_text text = tb_text_make(input->bytes, input->length);
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        total += tb_text_compare(text, input->pattern) == 0 ? 1u : 0u;
    }
    tb_bench_keep(total);
}

static void run_equal(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    const tb_text text = tb_text_make(input->bytes, input->length);
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        total += tb_text_equal(text, input->pattern) ? 1u : 0u;
    }
    tb_bench_keep(total);
}

static void run_compare_ascii_case(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    const tb_text text = tb_text_make(input->bytes, input->length);
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        total += tb_text_compare_ascii_case(text, input->pattern) == 0 ? 1u : 0u;
    }
    tb_bench_keep(total);
}

static void run_lower(void *context)
{
    const strings_input *const input = (const strings_input *)context;
    const tb_text text = tb_text_make(input->bytes, input->length);
    uint64_t total = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        const tb_text lowered = tb_text_lower(NULL, text);

        total += (unsigned char)lowered.bytes[0];
        tb_text_free(NULL, lowered);
    }
    tb_bench_keep(total);
}

/* Two texts equal to the end, and two that differ halfway: the first is read
 * whole, the second up to its middle. Then a copy of a text with its case
 * changed, which allocates the copy. */
static void measure_comparing(tb_bench *bench, size_t size, size_t work, const char *size_name)
{
    strings_input equal = {0};
    strings_input halfway = {0};
    char *const other = (char *)tb_malloc(size + 1);
    char *const other_halfway = (char *)tb_malloc(size + 1);
    char name[64] = {0};

    make_input(&equal, size, work, strings_ascii);
    make_input(&halfway, size, work, strings_ascii);
    fill_sample(other, size, strings_ascii);
    fill_sample(other_halfway, size, strings_ascii);
    other_halfway[size / 2] = '#';
    equal.pattern = tb_text_make(other, size);
    halfway.pattern = tb_text_make(other_halfway, size);
    (void)tb_fmt_buffer(name, sizeof(name), "compare two texts or change their case, %s",
                        size_name);
    {
        const tb_bench_case cases[] = {
            input_case(name, "memcmp, equal", run_memcmp, &equal),
            input_case(name, "badger compare, equal", run_compare, &equal),
            input_case(name, "badger equal, equal", run_equal, &equal),
            input_case(name, "badger compare, ASCII case, equal", run_compare_ascii_case, &equal),
            input_case(name, "memcmp, differ halfway", run_memcmp, &halfway),
            input_case(name, "badger compare, differ halfway", run_compare, &halfway),
            input_case(name, "badger lower, a copy", run_lower, &equal),
        };

        tb_bench_compare(bench, "strings", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    release_input(&equal);
    release_input(&halfway);
    tb_free(other);
    tb_free(other_halfway);
}

/* ---------------------------------------------------------------------------
 * Appending.
 * ------------------------------------------------------------------------- */

typedef struct strings_append
{
    tb_text piece;  /* What each append adds. */
    size_t appends; /* How many appends make the text. */
    char *buffer;   /* Room for the whole text, for the reference. */
} strings_append;

/* The reference: copying into a buffer that already has room for it all,
 * which is what an append costs at best. */
static void run_append_memcpy(void *context)
{
    const strings_append *const append = (const strings_append *)context;
    size_t length = 0;

    for (size_t index = 0; index < append->appends; index++)
    {
        memcpy(append->buffer + length, append->piece.bytes, append->piece.length);
        length += append->piece.length;
    }
    tb_bench_keep((unsigned char)append->buffer[length - 1]);
}

static void run_append_builder(void *context)
{
    const strings_append *const append = (const strings_append *)context;
    tb_text_builder builder = {0};

    for (size_t index = 0; index < append->appends; index++)
    {
        tb_text_builder_append(&builder, append->piece);
    }
    tb_bench_keep(builder.length);
    tb_text_builder_release(&builder);
}

static void run_append_reserved(void *context)
{
    const strings_append *const append = (const strings_append *)context;
    tb_text_builder builder = {0};

    tb_text_builder_reserve(&builder, append->appends * append->piece.length);
    for (size_t index = 0; index < append->appends; index++)
    {
        tb_text_builder_append(&builder, append->piece);
    }
    tb_bench_keep(builder.length);
    tb_text_builder_release(&builder);
}

/* What a builder saves: growing by exactly what each append needs. */
static void run_append_exact(void *context)
{
    const strings_append *const append = (const strings_append *)context;
    char *bytes = NULL;
    size_t length = 0;

    for (size_t index = 0; index < append->appends; index++)
    {
        bytes = (char *)tb_realloc(bytes, length + append->piece.length);
        memcpy(bytes + length, append->piece.bytes, append->piece.length);
        length += append->piece.length;
    }
    tb_bench_keep((unsigned char)bytes[length - 1]);
    tb_free(bytes);
}

static void measure_appending(tb_bench *bench)
{
    static const char small_piece[] = "geometry";
    const size_t total = tb_bench_bytes(bench, STRINGS_WORK_BYTES);
    const size_t large_length = total / 16;
    char *const buffer = (char *)tb_malloc(total);
    char *const large_piece = (char *)tb_malloc(large_length);
    strings_append small = {
        .piece = TB_TEXT_INIT(small_piece), .appends = total / 8, .buffer = buffer};
    strings_append large = {
        .piece = tb_text_make(large_piece, large_length), .appends = 16, .buffer = buffer};

    memset(large_piece, 'x', large_length);
    {
        const tb_bench_case cases[] = {
            {.name = "append 8 bytes at a time, to 1 MiB",
             .variant = "memcpy into room",
             .operations = (double)total,
             .run = run_append_memcpy,
             .context = &small},
            {.name = "append 8 bytes at a time, to 1 MiB",
             .variant = "badger builder",
             .operations = (double)total,
             .run = run_append_builder,
             .context = &small},
            {.name = "append 8 bytes at a time, to 1 MiB",
             .variant = "badger builder, reserved",
             .operations = (double)total,
             .run = run_append_reserved,
             .context = &small},
            {.name = "append 8 bytes at a time, to 1 MiB",
             .variant = "realloc by what is needed",
             .operations = (double)total,
             .run = run_append_exact,
             .context = &small},
        };

        tb_bench_compare(bench, "strings", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    {
        const tb_bench_case cases[] = {
            {.name = "append 64 KiB at a time, to 1 MiB",
             .variant = "memcpy into room",
             .operations = (double)total,
             .run = run_append_memcpy,
             .context = &large},
            {.name = "append 64 KiB at a time, to 1 MiB",
             .variant = "badger builder",
             .operations = (double)total,
             .run = run_append_builder,
             .context = &large},
        };

        tb_bench_compare(bench, "strings", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    tb_free(buffer);
    tb_free(large_piece);
}

/* ---------------------------------------------------------------------------
 * Hashing.
 * ------------------------------------------------------------------------- */

typedef struct strings_hash
{
    const char *bytes;
    size_t length;
    size_t calls;
} strings_hash;

static void run_hash(void *context)
{
    const strings_hash *const hash = (const strings_hash *)context;
    uint64_t total = 0;

    for (size_t call = 0; call < hash->calls; call++)
    {
        total += tb_hash_bytes(hash->bytes, hash->length);
    }
    tb_bench_keep(total);
}

/* Names, paths and lines: the lengths of strings that are hashed as keys.
 * An operation is one hash. */
static void measure_hashing(tb_bench *bench)
{
    static const size_t lengths[] = {8, 16, 32, 64, 256, 1024};
    static const char *const variants[] = {"8 bytes",  "16 bytes",  "32 bytes",
                                           "64 bytes", "256 bytes", "1024 bytes"};
    strings_input text = {0};
    strings_hash hashes[6] = {{0}};
    tb_bench_case cases[6] = {{0}};
    const size_t calls = tb_bench_size(bench, 100000);

    make_input(&text, 1024, 1024, strings_ascii);
    for (size_t index = 0; index < 6; index++)
    {
        hashes[index].bytes = text.bytes;
        hashes[index].length = lengths[index];
        hashes[index].calls = calls;
        cases[index].name = "hash a key with tb_hash_bytes (per hash)";
        cases[index].variant = variants[index];
        cases[index].operations = (double)calls;
        cases[index].run = run_hash;
        cases[index].context = &hashes[index];
    }
    tb_bench_measure(bench, "strings", cases, 6);
    release_input(&text);
}

void tb_bench_strings(tb_bench *bench)
{
    const size_t work = tb_bench_bytes(bench, STRINGS_WORK_BYTES);

    if (!tb_bench_wants(bench, "strings"))
    {
        return;
    }
    for (size_t index = 0; index < STRINGS_SIZE_COUNT; index++)
    {
        const size_t size = strings_sizes[index];
        const char *const name = strings_size_names[index];

        measure_validation(bench, size, work, name);
        measure_counting(bench, size, work, name);
        measure_searching(bench, size, work, name);
        measure_comparing(bench, size, work, name);
    }
    measure_appending(bench);
    measure_hashing(bench);
}
