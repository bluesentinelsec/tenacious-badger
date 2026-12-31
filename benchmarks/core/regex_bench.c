/* The regular expression benchmarks (docs/regex.md, library benchmark S):
 * what a search costs per byte of text, at 16 B, 1 KiB, 64 KiB and 1 MiB,
 * for literals, classes, quantifiers and alternation, captures, lookahead,
 * and Unicode beside ASCII; what a pattern costs to compile; and the
 * patterns that make a backtracking matcher take exponential time, whose
 * cost per byte must not grow with the text.
 *
 * Each group is compared with a reference from the same rounds: the C
 * library's memchr and strstr where the pattern is a literal, a loop written
 * here that does the same work a byte at a time (the scalar reference), and
 * the system's own regular expressions, POSIX's regcomp and regexec, where
 * the platform has them (benchmarks/platform/native.h). A case counts every
 * match in its text, as a search for all of them does, and its operation is
 * one byte of the text. */
#include "tb_bench.h"

#include "badger/fatal.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/regex.h"
#include "badger/str.h"
#include "badger/text.h"
#include "badger/utf8.h"
#include "native.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Bytes one run of a case goes over, whatever the size of its text. */
#define REGEX_WORK_BYTES ((size_t)1 << 20)
/* Patterns one run of a compile case compiles. */
#define REGEX_COMPILES ((size_t)200)
#define REGEX_GROUPS 3

static const size_t regex_sizes[] = {16, 1024, 65536, (size_t)1 << 20};
static const char *const regex_size_names[] = {"16 B", "1 KiB", "64 KiB", "1 MiB"};
#define REGEX_SIZE_COUNT (sizeof(regex_sizes) / sizeof(regex_sizes[0]))

/* The C library's searches, called through pointers so that the compiler
 * calls them once a round, as it must the engine's. */
/* The C library's searches, with the types they have in C++, where each has two. */
static const void *native_find_byte(const void *bytes, int byte, size_t length)
{
    return memchr(bytes, byte, length);
}

static const char *native_find(const char *string, const char *pattern)
{
    return strstr(string, pattern);
}

typedef struct regex_native
{
    const void *(*find_byte)(const void *bytes, int byte, size_t length);
    const char *(*find)(const char *string, const char *pattern);
} regex_native;

/* One text, one pattern, and how many times a run goes over the text. */
typedef struct regex_input
{
    const regex_native *native;
    const tb_bench_native_table *system;
    char *bytes; /* `length` bytes and a zero byte. */
    size_t length;
    size_t rounds;
    tb_regex *regex;
    tb_regex_matcher *matcher;
    size_t group_count; /* Spans a case asks for: 0 for whether, 1 for where. */
    void *system_regex; /* The same pattern, compiled by the system, or NULL. */
    const char *literal;
} regex_input;

/* Prose-like ASCII with numbers, pairs of a key and a value, and animals. */
static const char regex_ascii[] = "the quick brown fox jumps over 12 lazy dogs; size=large "
                                  "a cat sat, 3 birds flew by: color=red and dogs ran. ";
/* The same words with accents, two bytes a character where they have one. */
static const char regex_two_bytes[] = "l\xC3\xA0 o\xC3\xB9 \xC3\xA9t\xC3\xA9 na\xC3\xAFve "
                                      "caf\xC3\xA9 gr\xC3\xB6\xC3\x9F"
                                      "e \xC3\xBC"
                                      "ber ";
/* Chinese and Japanese, three bytes a character. */
static const char regex_three_bytes[] = "\xE6\xBC\xA2\xE5\xAD\x97\xE3\x81\x8B\xE3\x81\xAA "
                                        "\xE4\xBA\xA4\xE3\x81\x98\xE3\x82\x8A\xE6\x96\x87 ";
/* Emoji, four bytes a character. */
static const char regex_four_bytes[] = "\xF0\x9F\xA6\xA1\xF0\x9F\xA6\x8A \xF0\x9F\x90\xBB"
                                       "\xF0\x9F\x8E\xAE ";

/* Fills `length` bytes with a sample repeated, cut at a character, and pads
 * what is left with spaces, so the text is UTF-8 of exactly that length. */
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
    memset(bytes + filled, ' ', length - filled);
    bytes[length] = '\0';
}

static tb_regex *compile_or_abort(const char *pattern)
{
    tb_regex *regex = NULL;
    tb_regex_error error = TB_REGEX_ERROR_INIT;

    if (tb_regex_compile(NULL, tb_text_from_cstr(pattern), NULL, &regex, &error) != TB_REGEX_OK)
    {
        tb_fatal("benchmark pattern '%s' does not compile: %s", pattern, error.message);
    }
    return regex;
}

/* Makes a text from a sample, and compiles the pattern for it: the engine's,
 * and where the system has its own and `posix` is given, the system's. */
static void make_input(regex_input *input, size_t length, size_t work, const char *sample,
                       const char *pattern, const char *posix, size_t group_count)
{
    static const regex_native native = {
        .find_byte = native_find_byte,
        .find = native_find,
    };

    input->native = &native;
    input->system = tb_bench_native_get();
    input->bytes = (char *)tb_malloc(length + 1);
    input->length = length;
    input->rounds = work / length > 0 ? work / length : 1;
    input->group_count = group_count;
    fill_sample(input->bytes, length, sample);
    input->regex = compile_or_abort(pattern);
    input->matcher = tb_regex_matcher_create(NULL, input->regex);
    if (posix != NULL && input->system->compile_regex != NULL)
    {
        input->system_regex = input->system->compile_regex(posix);
    }
}

static void release_input(regex_input *input)
{
    if (input->system_regex != NULL)
    {
        input->system->free_regex(input->system_regex);
    }
    tb_regex_matcher_destroy(input->matcher);
    tb_regex_destroy(input->regex);
    tb_free(input->bytes);
}

static tb_bench_case input_case(const char *name, const char *variant, tb_bench_function *run,
                                regex_input *input)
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
 * The runs.
 * ------------------------------------------------------------------------- */

/* Every match of the engine's pattern, with as many spans as the input asks. */
static void run_regex(void *context)
{
    const regex_input *const input = (const regex_input *)context;
    const tb_text text = tb_text_make(input->bytes, input->length);
    tb_regex_span groups[REGEX_GROUPS] = {{0, 0}};
    uint64_t found = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        tb_regex_iterator iterator = tb_regex_iterate(input->matcher, text);

        while (tb_regex_next(&iterator, groups, input->group_count))
        {
            found += groups[0].end;
        }
    }
    tb_bench_keep(found);
}

/* Whether there is a match at all: the search that asks for no spans. */
static void run_regex_whether(void *context)
{
    const regex_input *const input = (const regex_input *)context;
    const tb_text text = tb_text_make(input->bytes, input->length);
    uint64_t found = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        found += tb_regex_find(input->matcher, text, 0, NULL, 0) ? 1u : 0u;
    }
    tb_bench_keep(found);
}

static void run_system(void *context)
{
    const regex_input *const input = (const regex_input *)context;
    uint64_t found = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        found += input->system->count_matches(input->system_regex, input->bytes, input->length);
    }
    tb_bench_keep(found);
}

static void run_text_find(void *context)
{
    const regex_input *const input = (const regex_input *)context;
    const tb_text text = tb_text_make(input->bytes, input->length);
    const tb_text literal = tb_text_from_cstr(input->literal);
    uint64_t found = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        found += tb_text_find(text, 0, TB_TEXT_END, literal);
    }
    tb_bench_keep(found);
}

static void run_strstr(void *context)
{
    const regex_input *const input = (const regex_input *)context;
    uint64_t found = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        found += input->native->find(input->bytes, input->literal) == NULL ? 0u : 1u;
    }
    tb_bench_keep(found);
}

static void run_memchr(void *context)
{
    const regex_input *const input = (const regex_input *)context;
    uint64_t found = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        found += input->native->find_byte(input->bytes, input->literal[0], input->length) == NULL
                     ? 0u
                     : 1u;
    }
    tb_bench_keep(found);
}

static bool is_digit(char byte)
{
    return byte >= '0' && byte <= '9';
}

/* The scalar reference of [0-9]+: every run of digits, a byte at a time. */
static void run_digits_scalar(void *context)
{
    const regex_input *const input = (const regex_input *)context;
    uint64_t found = 0;

    for (size_t round = 0; round < input->rounds; round++)
    {
        size_t position = 0;

        while (position < input->length)
        {
            if (!is_digit(input->bytes[position]))
            {
                position++;
                continue;
            }
            while (position < input->length && is_digit(input->bytes[position]))
            {
                position++;
            }
            found += position;
        }
    }
    tb_bench_keep(found);
}

/* ---------------------------------------------------------------------------
 * The groups.
 * ------------------------------------------------------------------------- */

static void measure_literal(tb_bench *bench, size_t size, size_t work, const char *size_name)
{
    regex_input input = {0};
    char name[64] = {0};

    /* A word the text never holds, so every case reads all of it. */
    make_input(&input, size, work, regex_ascii, "Zebra", "Zebra", 0);
    input.literal = "Zebra";
    (void)tb_fmt_buffer(name, sizeof(name), "find a literal, %s", size_name);
    tb_bench_case cases[5] = TB_ZERO;
    size_t count = 0;
    cases[count++] = input_case(name, "memchr of its first byte", run_memchr, &input);
    cases[count++] = input_case(name, "strstr", run_strstr, &input);
    cases[count++] = input_case(name, "tb_text_find", run_text_find, &input);
    cases[count++] = input_case(name, "badger", run_regex_whether, &input);
    if (input.system_regex != NULL)
    {
        cases[count++] = input_case(name, input.system->regex_name, run_system, &input);
    }
    tb_bench_compare(bench, "regex", cases, count, 0);
    release_input(&input);
}

/* A group of the engine's pattern beside its scalar reference, if any, and
 * the system's. */
static void measure_pattern(tb_bench *bench, const char *what, const char *pattern,
                            const char *posix, tb_bench_function *scalar, size_t group_count,
                            size_t size, size_t work, const char *size_name)
{
    regex_input input = {0};
    char name[96] = {0};
    tb_bench_case cases[3] = TB_ZERO;
    size_t count = 0;

    make_input(&input, size, work, regex_ascii, pattern, posix, group_count);
    (void)tb_fmt_buffer(name, sizeof(name), "%s, %s", what, size_name);
    cases[count++] = input_case(name, "badger", run_regex, &input);
    if (scalar != NULL)
    {
        cases[count++] = input_case(name, "scalar", scalar, &input);
    }
    if (input.system_regex != NULL)
    {
        cases[count++] = input_case(name, input.system->regex_name, run_system, &input);
    }
    tb_bench_compare(bench, "regex", cases, count, 0);
    release_input(&input);
}

/* Lookahead beside the same pattern without it. */
static void measure_lookahead(tb_bench *bench, size_t size, size_t work, const char *size_name)
{
    regex_input plain = {0};
    regex_input ahead = {0};
    char name[64] = {0};

    make_input(&plain, size, work, regex_ascii, "\\w+[,;]", NULL, 1);
    make_input(&ahead, size, work, regex_ascii, "\\w+(?=[,;])", NULL, 1);
    (void)tb_fmt_buffer(name, sizeof(name), "words before punctuation, %s", size_name);
    {
        const tb_bench_case cases[] = {
            input_case(name, "badger, \\w+[,;]", run_regex, &plain),
            input_case(name, "badger, \\w+(?=[,;])", run_regex, &ahead),
        };

        tb_bench_compare(bench, "regex", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    release_input(&plain);
    release_input(&ahead);
}

/* The same pattern over text of each width of character. */
static void measure_unicode(tb_bench *bench, size_t size, size_t work, const char *size_name)
{
    static const char *const samples[] = {regex_ascii, regex_two_bytes, regex_three_bytes,
                                          regex_four_bytes};
    static const char *const variants[][2] = {
        {"badger \\p{L}+, ASCII", "badger .+, ASCII"},
        {"badger \\p{L}+, 2-byte Latin", "badger .+, 2-byte Latin"},
        {"badger \\p{L}+, 3-byte CJK", "badger .+, 3-byte CJK"},
        {"badger \\p{L}+, 4-byte emoji", "badger .+, 4-byte emoji"},
    };
    regex_input letters[4] = {{0}};
    regex_input anything[4] = {{0}};
    char names[2][64] = {{0}};

    (void)tb_fmt_buffer(names[0], sizeof(names[0]), "runs of letters, %s", size_name);
    (void)tb_fmt_buffer(names[1], sizeof(names[1]), "runs of any character, %s", size_name);
    for (size_t index = 0; index < 4; index++)
    {
        make_input(&letters[index], size, work, samples[index], "\\p{L}+", NULL, 1);
        make_input(&anything[index], size, work, samples[index], "(?s).+", NULL, 1);
    }
    {
        const tb_bench_case cases[] = {
            input_case(names[0], variants[0][0], run_regex, &letters[0]),
            input_case(names[0], variants[1][0], run_regex, &letters[1]),
            input_case(names[0], variants[2][0], run_regex, &letters[2]),
            input_case(names[0], variants[3][0], run_regex, &letters[3]),
        };

        tb_bench_compare(bench, "regex", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    {
        const tb_bench_case cases[] = {
            input_case(names[1], variants[0][1], run_regex, &anything[0]),
            input_case(names[1], variants[1][1], run_regex, &anything[1]),
            input_case(names[1], variants[2][1], run_regex, &anything[2]),
            input_case(names[1], variants[3][1], run_regex, &anything[3]),
        };

        tb_bench_compare(bench, "regex", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    for (size_t index = 0; index < 4; index++)
    {
        release_input(&letters[index]);
        release_input(&anything[index]);
    }
}

/* Patterns that take a backtracking matcher exponential or polynomial time
 * on a text of 'a's with no match. Their time per byte stays the same at
 * every size: that is linear time. */
static void measure_adversarial(tb_bench *bench, size_t size, size_t work, const char *size_name)
{
    static const char *const patterns[] = {"(a*)*b", "(a|aa)*b", "(?:a?){30}a{30}b",
                                           "(?:a|(?=a{1,20}))*b"};
    regex_input inputs[4] = {{0}};
    char name[64] = {0};

    (void)tb_fmt_buffer(name, sizeof(name), "adversarial, %s of 'a'", size_name);
    for (size_t index = 0; index < 4; index++)
    {
        make_input(&inputs[index], size, work, "a", patterns[index], NULL, 1);
    }
    {
        const tb_bench_case cases[] = {
            input_case(name, patterns[0], run_regex, &inputs[0]),
            input_case(name, patterns[1], run_regex, &inputs[1]),
            input_case(name, patterns[2], run_regex, &inputs[2]),
            input_case(name, patterns[3], run_regex, &inputs[3]),
        };

        tb_bench_compare(bench, "regex", cases, sizeof(cases) / sizeof(cases[0]), 0);
    }
    for (size_t index = 0; index < 4; index++)
    {
        release_input(&inputs[index]);
    }
}

/* ---------------------------------------------------------------------------
 * Compiling.
 * ------------------------------------------------------------------------- */

static void run_compile(void *context)
{
    const char *const pattern = (const char *)context;
    const tb_text text = tb_text_from_cstr(pattern);
    uint64_t total = 0;

    for (size_t round = 0; round < REGEX_COMPILES; round++)
    {
        tb_regex *regex = NULL;

        (void)tb_regex_compile(NULL, text, NULL, &regex, NULL);
        total += tb_regex_group_count(regex);
        tb_regex_destroy(regex);
    }
    tb_bench_keep(total);
}

static void measure_compiling(tb_bench *bench)
{
    static const char *const patterns[] = {
        "zebra",          "([\\w.]+)@([\\w.]+)\\.(?:com|org|net)",
        "\\p{L}+",        "(?i)[a-z\\x{100}-\\x{17F}]+",
        "(?u)\\b\\w+\\b", "a{1000}",
    };
    tb_bench_case cases[sizeof(patterns) / sizeof(patterns[0])] = TB_ZERO;

    for (size_t index = 0; index < sizeof(patterns) / sizeof(patterns[0]); index++)
    {
        cases[index] = TB_LITERAL(tb_bench_case){
            .name = "compile a pattern",
            .variant = patterns[index],
            .operations = (double)REGEX_COMPILES,
            .run = run_compile,
            .context = (void *)(uintptr_t)patterns[index],
        };
    }
    tb_bench_compare(bench, "regex", cases, sizeof(cases) / sizeof(cases[0]), 0);
}

void tb_bench_regex(tb_bench *bench)
{
    const size_t work = tb_bench_bytes(bench, REGEX_WORK_BYTES);

    if (!tb_bench_wants(bench, "regex"))
    {
        return;
    }
    for (size_t index = 0; index < REGEX_SIZE_COUNT; index++)
    {
        const size_t size = regex_sizes[index];
        const char *const name = regex_size_names[index];

        measure_literal(bench, size, work, name);
        measure_pattern(bench, "runs of digits", "[0-9]+", "[0-9]+", run_digits_scalar, 1, size,
                        work, name);
        measure_pattern(bench, "alternation", "(?:cat|dogs?|birds?)", "(cat|dogs?|birds?)", NULL, 1,
                        size, work, name);
        measure_pattern(bench, "captures", "(\\w+)=(\\w+)", "([A-Za-z0-9_]+)=([A-Za-z0-9_]+)", NULL,
                        3, size, work, name);
        measure_lookahead(bench, size, work, name);
        measure_unicode(bench, size, work, name);
        measure_adversarial(bench, size, work, name);
    }
    measure_compiling(bench);
}
