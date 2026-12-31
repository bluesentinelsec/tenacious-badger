/* The Ruby REPL's benchmarks (docs/repl.md, library benchmark T): what an
 * entry costs evaluated through a session, the primitive, and taken by the
 * REPL, which keeps it in the history and prints its value; what reading an
 * entry's tokens costs, at 80 bytes and 4 KiB, which the colors of every
 * keystroke are; what a key costs typed into a Ruby entry with its colors
 * taken as a front end draws them; and what Tab costs after a receiver,
 * finding its class and listing its methods. */
#include "tb_bench.h"

#include "badger/memory.h"
#include "badger/ruby_repl.h"
#include "badger/script.h"
#include "badger/text_builder.h"

#include <stdbool.h>
#include <stddef.h>

/* Entries one run of an evaluation case takes. */
#define REPL_ENTRIES ((size_t)200)
/* Readings of an entry's tokens one run of a token case makes. */
#define REPL_READINGS ((size_t)200)
/* Keys one run of the keystroke case presses. */
#define REPL_KEYS ((size_t)200)
/* Completions one run of the completion case makes. */
#define REPL_COMPLETIONS ((size_t)100)
/* Room for an entry's tokens. */
#define REPL_TOKENS ((size_t)4096)

static bool repl_discard(void *context, tb_script_stream stream, const char *bytes, size_t length)
{
    (void)context;
    (void)stream;
    (void)bytes;
    (void)length;
    return true;
}

static bool repl_no_input(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    (void)bytes;
    (void)capacity;
    *length = 0;
    return true;
}

static bool repl_flush(void *context)
{
    (void)context;
    return true;
}

static const tb_script_console repl_console = {repl_discard, repl_no_input, repl_flush, NULL};

typedef struct repl_bench
{
    tb_ruby_repl *repl;
    tb_script_session *session;
    tb_text_builder entry; /* The entry a token case reads. */
    tb_script_token *tokens;
} repl_bench;

static void repl_bench_open(repl_bench *bench)
{
    tb_ruby_repl_options options = {0};
    options.console = &repl_console;
    options.color = true;
    (void)tb_ruby_repl_create(&options, &bench->repl);
    bench->session = tb_ruby_repl_session(bench->repl);
    tb_text_builder_init(&bench->entry, NULL);
    bench->tokens = (tb_script_token *)tb_calloc(REPL_TOKENS, sizeof(tb_script_token));
    (void)tb_script_session_eval(bench->session, "total = 0", 9, NULL);
}

static void repl_bench_close(repl_bench *bench)
{
    tb_free(bench->tokens);
    tb_text_builder_release(&bench->entry);
    tb_ruby_repl_destroy(bench->repl);
}

/* ---------------------------------------------------------------------------
 * Evaluating.
 * ------------------------------------------------------------------------- */

static void eval_session_run(void *context)
{
    repl_bench *bench = (repl_bench *)context;
    static const char entry[] = "total = total + 1";
    for (size_t index = 0; index < REPL_ENTRIES; index++)
    {
        (void)tb_script_session_eval(bench->session, entry, sizeof(entry) - 1, NULL);
    }
}

static void eval_repl_run(void *context)
{
    repl_bench *bench = (repl_bench *)context;
    for (size_t index = 0; index < REPL_ENTRIES; index++)
    {
        (void)tb_ruby_repl_submit(bench->repl, TB_TEXT("total = total + 1"));
    }
}

static void measure_evaluation(tb_bench *bench, repl_bench *repl)
{
    const tb_bench_case cases[] = {
        {.name = "evaluate an entry, through a session",
         .variant = "badger",
         .operations = (double)REPL_ENTRIES,
         .run = eval_session_run,
         .context = repl},
        {.name = "evaluate an entry, through the REPL",
         .variant = "badger",
         .operations = (double)REPL_ENTRIES,
         .run = eval_repl_run,
         .context = repl},
    };
    tb_bench_measure(bench, "repl", cases, 2);
}

/* ---------------------------------------------------------------------------
 * Colors.
 * ------------------------------------------------------------------------- */

/* Lines of Ruby of 80 bytes, the last cut where it fits. */
static void fill_entry(tb_text_builder *entry, size_t size)
{
    static const char line[] =
        "ships.each do |ship| total = total + ship.speed * 2.5 # :fast, \"knots\"\n";
    tb_text_builder_truncate(entry, 0);
    while (entry->length + sizeof(line) - 1u <= size)
    {
        tb_text_builder_append(entry, TB_TEXT(line));
    }
    while (entry->length < size)
    {
        tb_text_builder_append_byte(entry, ' ');
    }
}

static void tokens_run(void *context)
{
    repl_bench *bench = (repl_bench *)context;
    for (size_t index = 0; index < REPL_READINGS; index++)
    {
        (void)tb_script_session_tokens(bench->session, tb_text_builder_cstr(&bench->entry),
                                       bench->entry.length, bench->tokens, REPL_TOKENS);
    }
}

static void measure_tokens(tb_bench *bench, repl_bench *repl, size_t size, const char *name)
{
    fill_entry(&repl->entry, size);
    const tb_bench_case cases[] = {
        {.name = name,
         .variant = "badger",
         .operations = (double)REPL_READINGS,
         .run = tokens_run,
         .context = repl},
    };
    tb_bench_measure(bench, "repl", cases, 1);
}

static void key_setup(void *context)
{
    repl_bench *bench = (repl_bench *)context;
    tb_edit_context_reset(tb_ruby_repl_context(bench->repl));
    (void)tb_edit_buffer_set_text(tb_ruby_repl_buffer(bench->repl),
                                  TB_TEXT("ships.each do |ship| total = total + ship.speed"));
}

/* A character typed at the end of an entry, then Backspace, each with the
 * entry's colors taken as a front end takes them before it draws. */
static void key_run(void *context)
{
    repl_bench *bench = (repl_bench *)context;
    tb_edit_buffer *buffer = tb_ruby_repl_buffer(bench->repl);
    tb_edit_span spans[64] = TB_ZERO;
    for (size_t index = 0; index < REPL_KEYS / 2u; index++)
    {
        const tb_keystroke typed = TB_KEYSTROKE_CHAR('x', 0);
        const tb_keystroke erase = {TB_KEYSTROKE_BACKSPACE, 0, 0};
        (void)tb_ruby_repl_key(bench->repl, &typed);
        (void)tb_edit_buffer_styles(buffer, 0, tb_edit_buffer_text(buffer).length, spans, 64);
        (void)tb_ruby_repl_key(bench->repl, &erase);
        (void)tb_edit_buffer_styles(buffer, 0, tb_edit_buffer_text(buffer).length, spans, 64);
    }
}

static void measure_key(tb_bench *bench, repl_bench *repl)
{
    const tb_bench_case cases[] = {
        {.name = "a key typed in a Ruby entry, its colors taken",
         .variant = "badger",
         .operations = (double)REPL_KEYS,
         .setup = key_setup,
         .run = key_run,
         .context = repl},
    };
    tb_bench_measure(bench, "repl", cases, 1);
}

/* ---------------------------------------------------------------------------
 * Completion.
 * ------------------------------------------------------------------------- */

/* Tab after "greeting.up", which a String's methods complete, and the
 * entry put back for the next. */
static void complete_run(void *context)
{
    repl_bench *bench = (repl_bench *)context;
    tb_edit_context *edit = tb_ruby_repl_context(bench->repl);
    tb_edit_buffer *buffer = tb_ruby_repl_buffer(bench->repl);
    const tb_keystroke tab = {TB_KEYSTROKE_TAB, 0, 0};
    for (size_t index = 0; index < REPL_COMPLETIONS; index++)
    {
        tb_edit_context_reset(edit);
        (void)tb_edit_buffer_set_text(buffer, TB_TEXT("greeting.up"));
        (void)tb_ruby_repl_key(bench->repl, &tab);
    }
}

static void measure_completion(tb_bench *bench, repl_bench *repl)
{
    (void)tb_script_session_eval(repl->session, "greeting = \"hello\"", 18, NULL);
    const tb_bench_case cases[] = {
        {.name = "Tab after a receiver, its methods found and matched",
         .variant = "badger",
         .operations = (double)REPL_COMPLETIONS,
         .run = complete_run,
         .context = repl},
    };
    tb_bench_measure(bench, "repl", cases, 1);
}

void tb_bench_repl(tb_bench *bench)
{
    if (!tb_bench_wants(bench, "repl"))
    {
        return;
    }
    repl_bench repl = {0};
    repl_bench_open(&repl);
    measure_evaluation(bench, &repl);
    measure_tokens(bench, &repl, 80, "read an entry's tokens, 80 bytes");
    measure_tokens(bench, &repl, 4096, "read an entry's tokens, 4 KiB");
    measure_key(bench, &repl);
    measure_completion(bench, &repl);
    repl_bench_close(&repl);
}
