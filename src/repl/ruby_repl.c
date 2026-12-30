/* The Ruby REPL (badger/ruby_repl.h): a script session joined to the
 * editing primitives, with the REPL's opinions: Enter takes a whole entry,
 * values printed with `=> `, errors with their backtrace, Tab completing
 * Ruby's names, the entry colored as it is typed, a history kept in a file,
 * and commands that begin with a dot. */
#include "badger/ruby_repl.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/runtime.h"
#include "badger/shutdown.h"
#include "badger/sort.h"
#include "badger/str.h"
#include "badger/text_builder.h"
#include "badger/vfs.h"
#include "badger/vt.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The completion source of Ruby's names. */
#define TB_RUBY_REPL_SOURCE "ruby"
/* Entries `.history` lists when it is not told how many. */
#define TB_RUBY_REPL_HISTORY_SHOWN 20
/* Cells `.ls` fills on a line before it breaks it. */
#define TB_RUBY_REPL_LS_WIDTH 78
/* Features the REPL's own state is granted, at most. */
#define TB_RUBY_REPL_FEATURES_MOST 32
/* The exit status of a terminal or an input that failed. */
#define TB_RUBY_REPL_FAILED 1
/* The exit status of a REPL a request to stop other than Ctrl+C ended, as a
 * shell reports a process SIGTERM ended: 128 and the signal's number. */
#define TB_RUBY_REPL_TERMINATED 143
/* The same, for a terminal that hung up: SIGHUP's. */
#define TB_RUBY_REPL_HUNG_UP 129

/* A command, as the REPL keeps it. */
typedef struct tb_ruby_repl_entry
{
    char *name;
    char *summary;
    tb_ruby_repl_command_function *function;
    void *user;
} tb_ruby_repl_entry;

struct tb_ruby_repl
{
    /* The state the entries run in, its VFS when it is the REPL's own, and
     * the session open on it. */
    tb_script *script;
    bool own_script;
    tb_vfs *vfs;
    tb_script_session *session;
    const tb_script_console *console;
    /* The editing primitives, and the keymap's state between keys. */
    tb_edit_buffer *buffer;
    tb_line_history *history;
    tb_completion *completion;
    tb_keymap *keymap;
    tb_edit_context *context;
    tb_keymap_state keys;
    char *history_path;
    /* Whether the history could not be written, which is said once. */
    bool history_failed;
    char *prompt;
    char *continuation_prompt;
    char *banner;
    bool color;
    bool echo;
    tb_ruby_repl_output_function *output;
    void *output_user;
    const tb_screen_style *styles;
    size_t style_count;
    tb_screen_colors colors;
    /* The commands, tb_ruby_repl_entry, in the order added. */
    tb_array *commands;
    /* The highlighter's tokens, tb_script_token, kept between calls. */
    tb_array *tokens;
    bool ended;
    int status;
};

/* How each kind of token is drawn when the options give no styles. */
static const tb_screen_style tb_ruby_repl_default_styles[] = {
    TB_ENTRY(TB_SCRIPT_TOKEN_OTHER, {{0}, {0}, 0}),
    TB_ENTRY(TB_SCRIPT_TOKEN_KEYWORD, {{TB_SCREEN_COLOR_INDEXED, 5, 0, 0, 0}, {0}, 0}),
    TB_ENTRY(TB_SCRIPT_TOKEN_CONSTANT,
             {{TB_SCREEN_COLOR_INDEXED, 4, 0, 0, 0}, {0}, TB_SCREEN_BOLD}),
    TB_ENTRY(TB_SCRIPT_TOKEN_NUMBER, {{TB_SCREEN_COLOR_INDEXED, 6, 0, 0, 0}, {0}, 0}),
    TB_ENTRY(TB_SCRIPT_TOKEN_STRING, {{TB_SCREEN_COLOR_INDEXED, 2, 0, 0, 0}, {0}, 0}),
    TB_ENTRY(TB_SCRIPT_TOKEN_SYMBOL, {{TB_SCREEN_COLOR_INDEXED, 3, 0, 0, 0}, {0}, 0}),
    TB_ENTRY(TB_SCRIPT_TOKEN_REGEXP, {{TB_SCREEN_COLOR_INDEXED, 1, 0, 0, 0}, {0}, 0}),
    TB_ENTRY(TB_SCRIPT_TOKEN_VARIABLE, {{TB_SCREEN_COLOR_INDEXED, 4, 0, 0, 0}, {0}, 0}),
    TB_ENTRY(TB_SCRIPT_TOKEN_COMMENT, {{0}, {0}, TB_SCREEN_DIM | TB_SCREEN_ITALIC}),
};

/* An error's first line, and the frames of its backtrace after it. */
static const tb_screen_style tb_ruby_repl_error_style = {
    {TB_SCREEN_COLOR_INDEXED, 1, 0, 0, 0}, {0}, TB_SCREEN_BOLD};
static const tb_screen_style tb_ruby_repl_dim_style = {{0}, {0}, TB_SCREEN_DIM};

/* ---------------------------------------------------------------------------
 * Writing.
 * ------------------------------------------------------------------------- */

/* Writes text as it is to the console. */
static void tb_ruby_repl_console_write(tb_ruby_repl *repl, tb_script_stream stream, tb_text text)
{
    if (text.length > 0)
    {
        (void)repl->console->write_stream(repl->console->context, stream, text.bytes, text.length);
    }
}

void tb_ruby_repl_write(tb_ruby_repl *repl, tb_script_stream stream, tb_text text)
{
    TB_ASSERT(repl != NULL);
    if (text.length == 0)
    {
        return;
    }
    if (repl->output != NULL)
    {
        repl->output(stream, TB_RUBY_REPL_STYLE_TEXT, text, repl->output_user);
        return;
    }
    tb_ruby_repl_console_write(repl, stream, text);
}

static void tb_ruby_repl_write_builder(tb_ruby_repl *repl, tb_script_stream stream,
                                       const tb_text_builder *builder)
{
    tb_ruby_repl_write(repl, stream, tb_text_builder_text(builder));
}

/* What the REPL writes of its own, a run of a style at a time: colored for
 * a terminal and written to the console at its end, or each run given to
 * the options' output function. */
typedef struct tb_ruby_repl_writer
{
    tb_ruby_repl *repl;
    tb_script_stream stream;
    tb_text_builder text;
} tb_ruby_repl_writer;

static tb_ruby_repl_writer tb_ruby_repl_writer_open(tb_ruby_repl *repl, tb_script_stream stream)
{
    tb_ruby_repl_writer writer = {0};
    writer.repl = repl;
    writer.stream = stream;
    tb_text_builder_init(&writer.text, NULL);
    return writer;
}

static void tb_ruby_repl_writer_close(tb_ruby_repl_writer *writer)
{
    if (writer->repl->output == NULL)
    {
        tb_ruby_repl_console_write(writer->repl, writer->stream,
                                   tb_text_builder_text(&writer->text));
    }
    tb_text_builder_release(&writer->text);
}

/* The style a terminal draws a run in; NULL for none. */
static const tb_screen_style *tb_ruby_repl_screen_style(const tb_ruby_repl *repl, uint32_t style)
{
    if (style == TB_RUBY_REPL_STYLE_NOTE || style == TB_RUBY_REPL_STYLE_BACKTRACE)
    {
        return &tb_ruby_repl_dim_style;
    }
    if (style == TB_RUBY_REPL_STYLE_ERROR)
    {
        return &tb_ruby_repl_error_style;
    }
    if (style == TB_RUBY_REPL_STYLE_TEXT || style >= TB_RUBY_REPL_STYLE_PROMPT)
    {
        return NULL;
    }
    if (style < repl->style_count)
    {
        return &repl->styles[style];
    }
    return NULL;
}

static void tb_ruby_repl_put(tb_ruby_repl_writer *writer, uint32_t style, tb_text text)
{
    tb_ruby_repl *repl = writer->repl;
    if (text.length == 0)
    {
        return;
    }
    if (repl->output != NULL)
    {
        repl->output(writer->stream, style, text, repl->output_user);
        return;
    }
    const tb_screen_style *screen = tb_ruby_repl_screen_style(repl, style);
    if (repl->color && screen != NULL)
    {
        tb_vt_style(&writer->text, screen, repl->colors);
        tb_text_builder_append(&writer->text, text);
        tb_vt_reset_style(&writer->text);
        return;
    }
    tb_text_builder_append(&writer->text, text);
}

/* The tokens of a text, in the REPL's array; their count. */
static size_t tb_ruby_repl_tokenize(tb_ruby_repl *repl, tb_text text)
{
    size_t capacity = tb_array_length(repl->tokens);
    size_t count = tb_script_session_tokens(repl->session, text.bytes, text.length,
                                            TB_ARRAY_DATA(repl->tokens, tb_script_token), capacity);
    if (count > capacity)
    {
        tb_array_resize(repl->tokens, count);
        count = tb_script_session_tokens(repl->session, text.bytes, text.length,
                                         TB_ARRAY_DATA(repl->tokens, tb_script_token), count);
    }
    return count;
}

/* Puts a text of Ruby, a run for each kind of token, when its styles are
 * drawn. */
static void tb_ruby_repl_put_ruby(tb_ruby_repl_writer *writer, tb_text text)
{
    tb_ruby_repl *repl = writer->repl;
    /* An object's default inspect, "#<Ship ...>", reads as a comment. */
    const bool styled = repl->color || repl->output != NULL;
    if (!styled || tb_text_starts_with(text, TB_TEXT("#<")))
    {
        tb_ruby_repl_put(writer, TB_RUBY_REPL_STYLE_TEXT, text);
        return;
    }
    const size_t count = tb_ruby_repl_tokenize(repl, text);
    const tb_script_token *tokens = TB_ARRAY_DATA(repl->tokens, tb_script_token);
    size_t at = 0;
    for (size_t index = 0; index < count; index++)
    {
        const tb_script_token *token = &tokens[index];
        if (token->begin < at || token->kind == TB_SCRIPT_TOKEN_OTHER)
        {
            continue;
        }
        /* Tokens of one kind side by side, as a symbol's colon and name,
         * are one run of its style. */
        size_t end = token->end;
        while (index + 1 < count && tokens[index + 1].kind == token->kind &&
               tokens[index + 1].begin == end)
        {
            index++;
            end = tokens[index].end;
        }
        tb_ruby_repl_put(writer, TB_RUBY_REPL_STYLE_TEXT, tb_text_sub(text, at, token->begin));
        tb_ruby_repl_put(writer, (uint32_t)token->kind, tb_text_sub(text, token->begin, end));
        at = end;
    }
    tb_ruby_repl_put(writer, TB_RUBY_REPL_STYLE_TEXT, tb_text_sub(text, at, text.length));
}

static void tb_ruby_repl_print_value(tb_ruby_repl *repl, const tb_script_value *value)
{
    tb_ruby_repl_writer writer = tb_ruby_repl_writer_open(repl, TB_SCRIPT_OUTPUT);
    tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_NOTE, TB_TEXT("=> "));
    tb_ruby_repl_put_ruby(&writer, tb_text_make(value->inspect, value->length));
    if (value->inspect_failed)
    {
        tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_NOTE, TB_TEXT("  (its inspect failed)"));
    }
    tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_TEXT, TB_TEXT("\n"));
    tb_ruby_repl_writer_close(&writer);
}

/* Writes an error as Ruby reports one: where, the message and the class,
 * then each frame it came through. */
static void tb_ruby_repl_print_error(tb_ruby_repl *repl, const tb_script_error *error)
{
    tb_ruby_repl_writer writer = tb_ruby_repl_writer_open(repl, TB_SCRIPT_ERROR);
    tb_text_builder first_line = TB_TEXT_BUILDER_INIT;
    const tb_text backtrace = tb_text_from_cstr(error->backtrace);
    tb_text_splitter frames = tb_text_split(backtrace, TB_TEXT("\n"));
    tb_text first = {0};
    const bool has_frame = backtrace.length > 0 && tb_text_split_next(&frames, &first);
    if (has_frame)
    {
        tb_text_builder_append(&first_line, first);
        tb_text_builder_append(&first_line, TB_TEXT(": "));
    }
    else if (error->file[0] != '\0' && error->line > 0)
    {
        (void)tb_text_builder_append_format(&first_line, "%s:%d: ", error->file, (int)error->line);
    }
    (void)tb_text_builder_append_format(&first_line, "%s (%s)", error->message, error->class_name);
    tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_ERROR, tb_text_builder_text(&first_line));
    tb_text_builder_release(&first_line);
    tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_TEXT, TB_TEXT("\n"));
    tb_text frame = {0};
    while (has_frame && tb_text_split_next(&frames, &frame))
    {
        if (frame.length == 0)
        {
            continue;
        }
        tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_BACKTRACE, TB_TEXT("\tfrom "));
        tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_BACKTRACE, frame);
        tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_TEXT, TB_TEXT("\n"));
    }
    tb_ruby_repl_writer_close(&writer);
}

static void tb_ruby_repl_say(tb_ruby_repl *repl, tb_script_stream stream, const char *format, ...)
{
    va_list arguments = TB_ZERO;
    va_start(arguments, format);
    char *text = tb_fmt_vstring(NULL, format, arguments);
    va_end(arguments);
    tb_ruby_repl_write(repl, stream, tb_text_from_cstr(text));
    tb_str_free(NULL, text);
}

/* ---------------------------------------------------------------------------
 * The history's file.
 * ------------------------------------------------------------------------- */

/* Writes the history whole, making its directory the first time it is
 * missing; says once when it cannot. */
static void tb_ruby_repl_save_history(tb_ruby_repl *repl)
{
    if (repl->history_path == NULL || repl->history_failed)
    {
        return;
    }
    tb_fs_result saved = tb_line_history_save_file(repl->history, repl->history_path);
    if (saved != TB_FS_OK)
    {
        const tb_text path = tb_text_from_cstr(repl->history_path);
        const size_t slash = tb_text_rfind_any(path, 0, path.length, TB_TEXT("/\\"));
        if (slash != SIZE_MAX && slash > 0)
        {
            (void)tb_fs_make_directories(TB_LITERAL(tb_path_view){path.bytes, slash});
            saved = tb_line_history_save_file(repl->history, repl->history_path);
        }
    }
    if (saved != TB_FS_OK)
    {
        repl->history_failed = true;
        tb_ruby_repl_say(repl, TB_SCRIPT_ERROR,
                         "repl: the history could not be written to %s (%s): it is kept only "
                         "until the REPL ends\n",
                         repl->history_path, tb_fs_result_name(saved));
    }
}

static void tb_ruby_repl_load_history(tb_ruby_repl *repl)
{
    if (repl->history_path == NULL)
    {
        return;
    }
    size_t refused = 0;
    const tb_fs_result loaded =
        tb_line_history_load_file(repl->history, repl->history_path, &refused);
    if (loaded != TB_FS_OK && loaded != TB_FS_NOT_FOUND)
    {
        tb_ruby_repl_say(repl, TB_SCRIPT_ERROR,
                         "repl: the history %s could not be read (%s): beginning with none\n",
                         repl->history_path, tb_fs_result_name(loaded));
    }
    else if (refused > 0)
    {
        tb_ruby_repl_say(repl, TB_SCRIPT_ERROR,
                         "repl: %zu lines of the history %s are not UTF-8, and were left out\n",
                         refused, repl->history_path);
    }
}

/* ---------------------------------------------------------------------------
 * Evaluating an entry.
 * ------------------------------------------------------------------------- */

static bool tb_ruby_repl_is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static tb_text tb_ruby_repl_trim(tb_text text)
{
    return tb_text_trim(text, TB_TEXT(" \t\r\n"));
}

/* Whether an entry is a command: a dot, then a letter. */
static bool tb_ruby_repl_is_command(tb_text entry)
{
    return entry.length >= 2 && entry.bytes[0] == '.' && entry.bytes[1] >= 'a' &&
           entry.bytes[1] <= 'z';
}

static const tb_ruby_repl_entry *tb_ruby_repl_find_command(const tb_ruby_repl *repl, tb_text name)
{
    const tb_ruby_repl_entry *entries = TB_ARRAY_DATA(repl->commands, tb_ruby_repl_entry);
    for (size_t index = 0; index < tb_array_length(repl->commands); index++)
    {
        if (tb_text_equal(tb_text_from_cstr(entries[index].name), name))
        {
            return &entries[index];
        }
    }
    return NULL;
}

static void tb_ruby_repl_run_command(tb_ruby_repl *repl, tb_text entry)
{
    size_t end = 1;
    while (end < entry.length && !tb_ruby_repl_is_space(entry.bytes[end]))
    {
        end++;
    }
    const tb_text name = tb_text_sub(entry, 1, end);
    const tb_text argument = tb_ruby_repl_trim(tb_text_sub(entry, end, entry.length));
    const tb_ruby_repl_entry *command = tb_ruby_repl_find_command(repl, name);
    if (command == NULL)
    {
        tb_ruby_repl_say(repl, TB_SCRIPT_ERROR, "no command is named .%.*s: .help lists them\n",
                         (int)name.length, name.bytes);
        return;
    }
    command->function(repl, argument, command->user);
}

static void tb_ruby_repl_evaluate(tb_ruby_repl *repl, tb_text entry)
{
    tb_script_value value = {0};
    const tb_script_result result =
        tb_script_session_eval(repl->session, entry.bytes, entry.length, &value);
    if (result == TB_SCRIPT_OK)
    {
        tb_ruby_repl_print_value(repl, &value);
        return;
    }
    const tb_script_error *error = tb_script_last_error(repl->script);
    if (tb_str_equal(error->class_name, "SystemExit"))
    {
        tb_ruby_repl_end(repl, (int)error->exit_status);
        return;
    }
    tb_ruby_repl_print_error(repl, error);
}

/* Writes an entry after its prompts, as a transcript shows it, in its
 * tokens' styles where they are drawn. */
static void tb_ruby_repl_echo(tb_ruby_repl *repl, tb_text entry)
{
    tb_ruby_repl_writer writer = tb_ruby_repl_writer_open(repl, TB_SCRIPT_OUTPUT);
    tb_text_splitter lines = tb_text_split(entry, TB_TEXT("\n"));
    tb_text line = {0};
    size_t number = 0;
    while (tb_text_split_next(&lines, &line))
    {
        tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_PROMPT,
                         tb_text_from_cstr(tb_ruby_repl_prompt(repl, number)));
        if (tb_ruby_repl_is_command(tb_ruby_repl_trim(entry)))
        {
            tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_TEXT, line);
        }
        else
        {
            tb_ruby_repl_put_ruby(&writer, line);
        }
        tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_TEXT, TB_TEXT("\n"));
        number++;
    }
    tb_ruby_repl_writer_close(&writer);
}

bool tb_ruby_repl_submit(tb_ruby_repl *repl, tb_text entry)
{
    TB_ASSERT(repl != NULL);
    const tb_text trimmed = tb_ruby_repl_trim(entry);
    if (repl->ended || trimmed.length == 0)
    {
        return !repl->ended;
    }
    if (repl->echo)
    {
        tb_ruby_repl_echo(repl, entry);
    }
    if (tb_line_history_add(repl->history, entry, 0) == TB_LINE_HISTORY_ADDED)
    {
        /* Written before the entry runs, which may never return. */
        tb_ruby_repl_save_history(repl);
    }
    if (tb_ruby_repl_is_command(trimmed))
    {
        tb_ruby_repl_run_command(repl, trimmed);
    }
    else if (tb_text_equal(trimmed, TB_TEXT("exit")) || tb_text_equal(trimmed, TB_TEXT("quit")))
    {
        tb_ruby_repl_end(repl, 0);
    }
    else
    {
        tb_ruby_repl_evaluate(repl, entry);
    }
    (void)repl->console->flush(repl->console->context);
    return !repl->ended;
}

/* Whether Enter takes an entry: a command always, and Ruby once it is whole. */
static bool tb_ruby_repl_is_whole(tb_text text, void *user)
{
    tb_ruby_repl *repl = (tb_ruby_repl *)user;
    if (tb_ruby_repl_is_command(tb_ruby_repl_trim(text)))
    {
        return true;
    }
    return tb_script_session_check(repl->session, text.bytes, text.length) !=
           TB_SCRIPT_ENTRY_INCOMPLETE;
}

/* Styles an entry by its tokens, each a span whose style is its kind. */
static size_t tb_ruby_repl_highlight(tb_text text, size_t begin, size_t end, tb_edit_span *spans,
                                     size_t capacity, void *user)
{
    tb_ruby_repl *repl = (tb_ruby_repl *)user;
    if (tb_ruby_repl_is_command(tb_ruby_repl_trim(text)))
    {
        return 0;
    }
    const size_t count = tb_ruby_repl_tokenize(repl, text);
    const tb_script_token *tokens = TB_ARRAY_DATA(repl->tokens, tb_script_token);
    size_t written = 0;
    size_t at = begin;
    for (size_t index = 0; index < count && written < capacity; index++)
    {
        const tb_script_token *token = &tokens[index];
        if (token->kind == TB_SCRIPT_TOKEN_OTHER || token->end <= at || token->begin >= end)
        {
            continue;
        }
        const size_t from = token->begin < at ? at : token->begin;
        const size_t to = token->end > end ? end : token->end;
        spans[written] = TB_LITERAL(tb_edit_span){from, to, (uint32_t)token->kind};
        written++;
        at = to;
    }
    return written;
}

/* ---------------------------------------------------------------------------
 * Completion.
 * ------------------------------------------------------------------------- */

static bool tb_ruby_repl_is_name_byte(unsigned char c)
{
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c >= 0x80;
}

size_t tb_ruby_repl_word(tb_text text, size_t cursor, void *user)
{
    (void)user;
    TB_ASSERT(cursor <= text.length);
    size_t start = cursor;
    while (start > 0 && tb_ruby_repl_is_name_byte((unsigned char)text.bytes[start - 1]))
    {
        start--;
    }
    /* Past bytes of a character's middle, to its first. */
    while (start < cursor && ((unsigned char)text.bytes[start] & 0xC0u) == 0x80u)
    {
        start++;
    }
    if (start > 0 && text.bytes[start - 1] == '$')
    {
        return start - 1;
    }
    if (start > 0 && text.bytes[start - 1] == '@')
    {
        start--;
        if (start > 0 && text.bytes[start - 1] == '@')
        {
            start--;
        }
    }
    return start;
}

/* What a kind of name is called in a list of candidates. */
static tb_text tb_ruby_repl_tag(tb_script_name_kind kind)
{
    switch (kind)
    {
    case TB_SCRIPT_NAME_LOCAL:
        return TB_TEXT("local");
    case TB_SCRIPT_NAME_METHOD:
        return TB_TEXT("method");
    case TB_SCRIPT_NAME_CONSTANT:
        return TB_TEXT("constant");
    case TB_SCRIPT_NAME_GLOBAL:
        return TB_TEXT("global");
    case TB_SCRIPT_NAME_INSTANCE_VARIABLE:
        return TB_TEXT("instance variable");
    case TB_SCRIPT_NAME_KEYWORD:
        return TB_TEXT("keyword");
    case TB_SCRIPT_NAME_FILE:
        return TB_TEXT("file");
    case TB_SCRIPT_NAME_DIRECTORY:
        return TB_TEXT("directory");
    }
    return TB_TEXT("");
}

/* What a name function gives a completion: each name a candidate, those of
 * a path after the path's directory. */
typedef struct tb_ruby_repl_adding
{
    tb_completion *completion;
    tb_text directory;
} tb_ruby_repl_adding;

static void tb_ruby_repl_add_name(void *context, tb_script_name_kind kind, const char *name,
                                  size_t length)
{
    tb_ruby_repl_adding *adding = (tb_ruby_repl_adding *)context;
    tb_text_builder text = TB_TEXT_BUILDER_INIT;
    tb_text_builder_append(&text, adding->directory);
    tb_text_builder_append(&text, tb_text_make(name, length));
    const tb_completion_candidate candidate = {.text = tb_text_builder_text(&text),
                                               .tag = tb_ruby_repl_tag(kind)};
    (void)tb_completion_add(adding->completion, &candidate);
    tb_text_builder_release(&text);
}

/* Where the receiver before a `.` or `::` at `end` begins: a name or a path
 * of constants, a number, or a literal whose brackets or quotes close at
 * `end`. */
static size_t tb_ruby_repl_receiver_start(tb_text text, size_t end)
{
    if (end == 0)
    {
        return 0;
    }
    const char last = text.bytes[end - 1];
    if (last == ']' || last == '}' || last == ')')
    {
        size_t depth = 0;
        for (size_t at = end; at > 0; at--)
        {
            const char c = text.bytes[at - 1];
            if (c == ']' || c == '}' || c == ')')
            {
                depth++;
            }
            else if (c == '[' || c == '{' || c == '(')
            {
                depth--;
                if (depth == 0)
                {
                    return at - 1;
                }
            }
        }
        return end;
    }
    if (last == '"' || last == '\'')
    {
        const size_t open = end > 1 ? tb_text_rfind_char(text, 0, end - 1, last) : SIZE_MAX;
        return open == SIZE_MAX ? end : open;
    }
    size_t start = end;
    while (start > 0)
    {
        const char c = text.bytes[start - 1];
        const bool decimal_point = c == '.' && start >= 2 && start < end &&
                                   text.bytes[start - 2] >= '0' && text.bytes[start - 2] <= '9' &&
                                   text.bytes[start] >= '0' && text.bytes[start] <= '9';
        if (tb_ruby_repl_is_name_byte((unsigned char)c) || c == ':' || c == '@' || c == '$' ||
            decimal_point)
        {
            start--;
            continue;
        }
        break;
    }
    return start;
}

/* The path a `require("` before the cursor has begun: true with where its
 * text begins. */
static bool tb_ruby_repl_require_path(tb_text text, size_t cursor, size_t *path_start)
{
    size_t quote = cursor;
    while (quote > 0)
    {
        const char c = text.bytes[quote - 1];
        if (c == '"' || c == '\'')
        {
            break;
        }
        if (tb_ruby_repl_is_space(c) || c == '(' || c == ')')
        {
            return false;
        }
        quote--;
    }
    if (quote == 0)
    {
        return false;
    }
    tb_text before = tb_text_sub(text, 0, quote - 1);
    before = tb_text_trim(before, TB_TEXT(" \t"));
    if (tb_text_ends_with(before, TB_TEXT("(")))
    {
        before = tb_text_trim(tb_text_sub(before, 0, before.length - 1), TB_TEXT(" \t"));
    }
    if (!tb_text_ends_with(before, TB_TEXT("require")))
    {
        return false;
    }
    const size_t keyword = before.length - tb_str_length("require");
    if (keyword > 0 && tb_ruby_repl_is_name_byte((unsigned char)before.bytes[keyword - 1]))
    {
        return false;
    }
    *path_start = quote;
    return true;
}

static void tb_ruby_repl_complete_path(tb_ruby_repl *repl, tb_completion *completion, tb_text text,
                                       size_t path_start, size_t cursor)
{
    const tb_text path = tb_text_sub(text, path_start, cursor);
    const size_t slash = tb_text_rfind_char(path, 0, path.length, '/');
    const tb_text directory = slash == SIZE_MAX ? TB_TEXT("") : tb_text_sub(path, 0, slash);
    tb_completion_set_start(completion, path_start);
    tb_ruby_repl_adding adding = {completion, slash == SIZE_MAX ? TB_TEXT("")
                                                                : tb_text_sub(path, 0, slash + 1)};
    (void)tb_script_files(repl->script, directory.bytes, directory.length, tb_ruby_repl_add_name,
                          &adding);
}

static void tb_ruby_repl_complete_commands(const tb_ruby_repl *repl, tb_completion *completion)
{
    const tb_ruby_repl_entry *entries = TB_ARRAY_DATA(repl->commands, tb_ruby_repl_entry);
    for (size_t index = 0; index < tb_array_length(repl->commands); index++)
    {
        const tb_completion_candidate candidate = {.text = tb_text_from_cstr(entries[index].name),
                                                   .description =
                                                       tb_text_from_cstr(entries[index].summary),
                                                   .tag = TB_TEXT("command")};
        (void)tb_completion_add(completion, &candidate);
    }
}

/* The completion source of Ruby's names: what may follow the text before
 * the word. */
static void tb_ruby_repl_complete(tb_completion *completion, const tb_completion_request *request,
                                  void *user)
{
    tb_ruby_repl *repl = (tb_ruby_repl *)user;
    const tb_text text = request->text;
    const size_t start = request->start;
    size_t path_start = 0;
    tb_ruby_repl_adding adding = {completion, TB_TEXT("")};
    if (start == 1 && text.bytes[0] == '.')
    {
        tb_ruby_repl_complete_commands(repl, completion);
        return;
    }
    if (tb_ruby_repl_require_path(text, request->cursor, &path_start))
    {
        tb_ruby_repl_complete_path(repl, completion, text, path_start, request->cursor);
        return;
    }
    if (start >= 2 && text.bytes[start - 1] == ':' && text.bytes[start - 2] == ':')
    {
        const size_t receiver = tb_ruby_repl_receiver_start(text, start - 2);
        if (receiver == start - 2)
        {
            /* `::Name`: the constants of the top level. */
            (void)tb_script_session_members(repl->session, "Object", 6, TB_SCRIPT_MEMBER_CONSTANTS,
                                            tb_ruby_repl_add_name, &adding);
            return;
        }
        (void)tb_script_session_members(repl->session, text.bytes + receiver, start - 2 - receiver,
                                        TB_SCRIPT_MEMBER_CONSTANTS, tb_ruby_repl_add_name, &adding);
        return;
    }
    if (start >= 1 && text.bytes[start - 1] == '.' && (start < 2 || text.bytes[start - 2] != '.'))
    {
        size_t dot = start - 1;
        if (dot > 0 && text.bytes[dot - 1] == '&')
        {
            dot--;
        }
        const size_t receiver = tb_ruby_repl_receiver_start(text, dot);
        (void)tb_script_session_members(repl->session, text.bytes + receiver, dot - receiver,
                                        TB_SCRIPT_MEMBER_METHODS, tb_ruby_repl_add_name, &adding);
        return;
    }
    tb_script_session_names(repl->session, tb_ruby_repl_add_name, &adding);
}

/* ---------------------------------------------------------------------------
 * The standard commands.
 * ------------------------------------------------------------------------- */

static void tb_ruby_repl_command_help(tb_ruby_repl *repl, tb_text argument, void *user)
{
    (void)argument;
    (void)user;
    tb_text_builder output = TB_TEXT_BUILDER_INIT;
    tb_text_builder_append(
        &output,
        TB_TEXT("Type Ruby and press Enter: its value is printed after =>, and _ is the last "
                "value.\n"
                "An entry that is not finished, such as an open def or block, goes on to a new "
                "line;\n"
                "Alt+Enter begins a new line whatever the entry is.\n"
                "Tab completes a name; Tab twice lists what it could be. Ctrl+R searches what "
                "was entered.\n"
                "Ctrl+C abandons the entry; Ctrl+D on an empty one, or exit, leaves.\n\n"
                "Commands:\n"));
    const tb_ruby_repl_entry *entries = TB_ARRAY_DATA(repl->commands, tb_ruby_repl_entry);
    for (size_t index = 0; index < tb_array_length(repl->commands); index++)
    {
        (void)tb_text_builder_append_format(&output, "  .%-10s %s\n", entries[index].name,
                                            entries[index].summary);
    }
    tb_ruby_repl_write_builder(repl, TB_SCRIPT_OUTPUT, &output);
    tb_text_builder_release(&output);
}

static void tb_ruby_repl_command_keys(tb_ruby_repl *repl, tb_text argument, void *user)
{
    (void)argument;
    (void)user;
    tb_text_builder output = TB_TEXT_BUILDER_INIT;
    tb_keymap_write_help(repl->keymap, &output);
    tb_ruby_repl_write_builder(repl, TB_SCRIPT_OUTPUT, &output);
    tb_text_builder_release(&output);
}

/* A name `.ls` lists, with its kind. */
typedef struct tb_ruby_repl_listed
{
    tb_script_name_kind kind;
    tb_text name; /* a view of the list's pool */
    size_t offset;
} tb_ruby_repl_listed;

typedef struct tb_ruby_repl_listing
{
    tb_array *names; /* tb_ruby_repl_listed */
    tb_text_builder pool;
} tb_ruby_repl_listing;

static void tb_ruby_repl_list_name(void *context, tb_script_name_kind kind, const char *name,
                                   size_t length)
{
    tb_ruby_repl_listing *listing = (tb_ruby_repl_listing *)context;
    if (kind == TB_SCRIPT_NAME_KEYWORD)
    {
        return;
    }
    tb_ruby_repl_listed listed = {kind, {0}, listing->pool.length};
    listed.name.length = length;
    tb_text_builder_append(&listing->pool, tb_text_make(name, length));
    tb_array_push(listing->names, &listed);
}

static int tb_ruby_repl_listed_compare(const void *left, const void *right, void *context)
{
    (void)context;
    const tb_ruby_repl_listed *a = (const tb_ruby_repl_listed *)left;
    const tb_ruby_repl_listed *b = (const tb_ruby_repl_listed *)right;
    if (a->kind != b->kind)
    {
        return a->kind < b->kind ? -1 : 1;
    }
    return tb_text_compare(a->name, b->name);
}

/* What a kind of name is called as a heading of `.ls`. */
static const char *tb_ruby_repl_heading(tb_script_name_kind kind)
{
    switch (kind)
    {
    case TB_SCRIPT_NAME_LOCAL:
        return "locals";
    case TB_SCRIPT_NAME_METHOD:
        return "methods";
    case TB_SCRIPT_NAME_CONSTANT:
        return "constants";
    case TB_SCRIPT_NAME_GLOBAL:
        return "globals";
    case TB_SCRIPT_NAME_INSTANCE_VARIABLE:
        return "instance variables";
    case TB_SCRIPT_NAME_KEYWORD:
        return "keywords";
    case TB_SCRIPT_NAME_FILE:
        return "files";
    case TB_SCRIPT_NAME_DIRECTORY:
        return "directories";
    }
    return "";
}

/* Writes the names, sorted, a heading for each kind and its names filled
 * across lines. */
static void tb_ruby_repl_write_listing(tb_ruby_repl *repl, tb_ruby_repl_listing *listing)
{
    tb_ruby_repl_listed *names = TB_ARRAY_DATA(listing->names, tb_ruby_repl_listed);
    const size_t count = tb_array_length(listing->names);
    const char *pool = listing->pool.bytes;
    for (size_t index = 0; index < count; index++)
    {
        names[index].name.bytes = pool + names[index].offset;
    }
    tb_sort_stable(names, count, sizeof(*names), tb_ruby_repl_listed_compare, NULL, NULL);
    tb_ruby_repl_writer writer = tb_ruby_repl_writer_open(repl, TB_SCRIPT_OUTPUT);
    tb_text_builder heading = TB_TEXT_BUILDER_INIT;
    size_t column = 0;
    for (size_t index = 0; index < count; index++)
    {
        if (index > 0 && tb_text_equal(names[index].name, names[index - 1].name) &&
            names[index].kind == names[index - 1].kind)
        {
            continue;
        }
        if (index == 0 || names[index].kind != names[index - 1].kind)
        {
            if (index > 0)
            {
                tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_TEXT, TB_TEXT("\n"));
            }
            tb_text_builder_truncate(&heading, 0);
            (void)tb_text_builder_append_format(&heading,
                                                "%s:", tb_ruby_repl_heading(names[index].kind));
            tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_NOTE, tb_text_builder_text(&heading));
            column = tb_str_length(tb_ruby_repl_heading(names[index].kind)) + 1;
        }
        if (column + 2 + names[index].name.length > TB_RUBY_REPL_LS_WIDTH)
        {
            tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_TEXT, TB_TEXT("\n "));
            column = 1;
        }
        tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_TEXT, TB_TEXT("  "));
        tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_TEXT, names[index].name);
        column += 2 + names[index].name.length;
    }
    if (count > 0)
    {
        tb_ruby_repl_put(&writer, TB_RUBY_REPL_STYLE_TEXT, TB_TEXT("\n"));
    }
    tb_text_builder_release(&heading);
    tb_ruby_repl_writer_close(&writer);
}

static void tb_ruby_repl_command_ls(tb_ruby_repl *repl, tb_text argument, void *user)
{
    (void)user;
    tb_ruby_repl_listing listing = {TB_ARRAY_CREATE(NULL, tb_ruby_repl_listed),
                                    TB_TEXT_BUILDER_INIT};
    if (argument.length == 0)
    {
        tb_script_session_names(repl->session, tb_ruby_repl_list_name, &listing);
    }
    else
    {
        const bool path = tb_text_ends_with(argument, TB_TEXT("::"));
        const tb_text receiver = path ? tb_text_sub(argument, 0, argument.length - 2) : argument;
        const tb_script_result found = tb_script_session_members(
            repl->session, receiver.bytes, receiver.length,
            path || (receiver.length > 0 && receiver.bytes[0] >= 'A' && receiver.bytes[0] <= 'Z')
                ? TB_SCRIPT_MEMBER_CONSTANTS
                : TB_SCRIPT_MEMBER_METHODS,
            tb_ruby_repl_list_name, &listing);
        if (found != TB_SCRIPT_OK)
        {
            tb_ruby_repl_say(repl, TB_SCRIPT_ERROR,
                             ".ls finds a local, a constant, a variable or a literal without "
                             "running code, and %.*s is none: assign it to a local first\n",
                             (int)argument.length, argument.bytes);
        }
    }
    tb_ruby_repl_write_listing(repl, &listing);
    tb_array_destroy(listing.names);
    tb_text_builder_release(&listing.pool);
}

/* A count from a command's argument; `otherwise` for none. false when the
 * argument is not one. */
static bool tb_ruby_repl_count(tb_text argument, size_t otherwise, size_t *count)
{
    *count = otherwise;
    if (argument.length == 0)
    {
        return true;
    }
    size_t value = 0;
    for (size_t index = 0; index < argument.length; index++)
    {
        const char c = argument.bytes[index];
        if (c < '0' || c > '9' || value > (SIZE_MAX - 9) / 10)
        {
            return false;
        }
        value = value * 10 + (size_t)(c - '0');
    }
    *count = value;
    return true;
}

static void tb_ruby_repl_command_history(tb_ruby_repl *repl, tb_text argument, void *user)
{
    (void)user;
    size_t shown = 0;
    if (!tb_ruby_repl_count(argument, TB_RUBY_REPL_HISTORY_SHOWN, &shown))
    {
        tb_ruby_repl_say(repl, TB_SCRIPT_ERROR, ".history takes how many entries to show\n");
        return;
    }
    const size_t count = tb_line_history_count(repl->history);
    const size_t first = count > shown ? count - shown : 0;
    tb_text_builder output = TB_TEXT_BUILDER_INIT;
    for (size_t index = first; index < count; index++)
    {
        const tb_text text = tb_line_history_at(repl->history, index).text;
        (void)tb_text_builder_append_format(&output, "%5zu  ", index + 1);
        tb_text_splitter lines = tb_text_split(text, TB_TEXT("\n"));
        tb_text line = {0};
        bool first_line = true;
        while (tb_text_split_next(&lines, &line))
        {
            if (!first_line)
            {
                tb_text_builder_append(&output, TB_TEXT("\n       "));
            }
            tb_text_builder_append(&output, line);
            first_line = false;
        }
        tb_text_builder_append_byte(&output, '\n');
    }
    tb_ruby_repl_write_builder(repl, TB_SCRIPT_OUTPUT, &output);
    tb_text_builder_release(&output);
}

static void tb_ruby_repl_command_exit(tb_ruby_repl *repl, tb_text argument, void *user)
{
    (void)user;
    size_t status = 0;
    if (!tb_ruby_repl_count(argument, 0, &status) || status > 255)
    {
        tb_ruby_repl_say(repl, TB_SCRIPT_ERROR, ".exit takes a status from 0 to 255\n");
        return;
    }
    tb_ruby_repl_end(repl, (int)status);
}

/* ---------------------------------------------------------------------------
 * Commands.
 * ------------------------------------------------------------------------- */

static bool tb_ruby_repl_valid_command_name(const char *name)
{
    if (name == NULL || name[0] == '\0')
    {
        return false;
    }
    for (size_t index = 0; name[index] != '\0'; index++)
    {
        const char c = name[index];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
        {
            return false;
        }
    }
    return name[0] >= 'a' && name[0] <= 'z';
}

bool tb_ruby_repl_add_command(tb_ruby_repl *repl, const tb_ruby_repl_command *command)
{
    TB_ASSERT(repl != NULL && command != NULL && command->function != NULL);
    if (!tb_ruby_repl_valid_command_name(command->name))
    {
        return false;
    }
    tb_ruby_repl_entry entry = {tb_str_dup(NULL, command->name),
                                tb_str_dup(NULL, command->summary == NULL ? "" : command->summary),
                                command->function, command->user};
    tb_ruby_repl_entry *entries = TB_ARRAY_DATA(repl->commands, tb_ruby_repl_entry);
    for (size_t index = 0; index < tb_array_length(repl->commands); index++)
    {
        if (tb_str_equal(entries[index].name, command->name))
        {
            tb_str_free(NULL, entries[index].name);
            tb_str_free(NULL, entries[index].summary);
            entries[index] = entry;
            return true;
        }
    }
    tb_array_push(repl->commands, &entry);
    return true;
}

static void tb_ruby_repl_add_standard_commands(tb_ruby_repl *repl)
{
    const tb_ruby_repl_command standard[] = {
        {"help", "Say how the REPL is used, and list its commands.", tb_ruby_repl_command_help,
         NULL},
        {"keys", "List every key and what it does.", tb_ruby_repl_command_keys, NULL},
        {"ls", "List the names in reach; with a receiver, its methods or constants.",
         tb_ruby_repl_command_ls, NULL},
        {"history", "List the last entries; with a number, that many.",
         tb_ruby_repl_command_history, NULL},
        {"exit", "Leave the REPL; with a number, with that exit status.", tb_ruby_repl_command_exit,
         NULL},
    };
    for (size_t index = 0; index < sizeof(standard) / sizeof(standard[0]); index++)
    {
        (void)tb_ruby_repl_add_command(repl, &standard[index]);
    }
}

/* ---------------------------------------------------------------------------
 * Making and destroying.
 * ------------------------------------------------------------------------- */

/* Makes the REPL's own state: `directory` mounted at its VFS's root, and
 * every feature this build carries granted. */
static tb_script_result tb_ruby_repl_make_script(tb_ruby_repl *repl,
                                                 const tb_ruby_repl_options *options)
{
    repl->vfs = tb_vfs_create(NULL);
    if (options->directory != NULL)
    {
        const tb_vfs_result mounted =
            tb_vfs_mount_directory(repl->vfs, "", 0, options->directory, 0);
        if (mounted != TB_VFS_OK)
        {
            tb_ruby_repl_say(repl, TB_SCRIPT_ERROR,
                             "repl: %s could not be read (%s): require finds no file\n",
                             options->directory, tb_vfs_result_name(mounted));
        }
    }
    const char *features[TB_RUBY_REPL_FEATURES_MOST] = {0};
    size_t feature_count = 0;
    for (size_t index = 0; index < tb_script_feature_count(); index++)
    {
        const tb_script_feature *feature = tb_script_feature_at(index);
        if (feature->compiled && feature_count < TB_RUBY_REPL_FEATURES_MOST)
        {
            features[feature_count] = feature->name;
            feature_count++;
        }
    }
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = repl->vfs;
    config.features = features;
    config.feature_count = feature_count;
    config.console = repl->console;
    repl->own_script = true;
    return tb_script_create(&config, &repl->script);
}

static char *tb_ruby_repl_copy_or(const char *text, const char *otherwise)
{
    return tb_str_dup(NULL, text == NULL ? otherwise : text);
}

tb_script_result tb_ruby_repl_create(const tb_ruby_repl_options *options, tb_ruby_repl **repl)
{
    TB_ASSERT(options != NULL && repl != NULL);
    TB_ASSERT_MSG(options->styles != NULL || options->style_count == 0,
                  "a count of styles comes with its table");
    *repl = NULL;
    tb_ruby_repl *made = (tb_ruby_repl *)tb_calloc(1, sizeof(*made));
    made->console = options->console != NULL ? options->console : tb_script_standard_console();
    made->commands = TB_ARRAY_CREATE(NULL, tb_ruby_repl_entry);
    made->tokens = TB_ARRAY_CREATE(NULL, tb_script_token);
    tb_script_result result = TB_SCRIPT_OK;
    if (options->script != NULL)
    {
        made->script = options->script;
    }
    else
    {
        result = tb_ruby_repl_make_script(made, options);
    }
    if (result == TB_SCRIPT_OK)
    {
        result = tb_script_session_create(made->script, NULL, &made->session);
    }
    if (result != TB_SCRIPT_OK)
    {
        tb_ruby_repl_destroy(made);
        return result;
    }
    made->prompt = tb_ruby_repl_copy_or(options->prompt, TB_RUBY_REPL_PROMPT);
    made->continuation_prompt =
        tb_ruby_repl_copy_or(options->continuation_prompt, TB_RUBY_REPL_CONTINUATION_PROMPT);
    made->banner = options->banner == NULL ? NULL : tb_str_dup(NULL, options->banner);
    made->history_path =
        options->history_path == NULL ? NULL : tb_str_dup(NULL, options->history_path);
    made->color = options->color;
    made->echo = options->echo;
    made->output = options->output;
    made->output_user = options->output_user;
    made->styles = options->styles != NULL ? options->styles : tb_ruby_repl_default_styles;
    made->style_count = options->styles != NULL ? options->style_count
                                                : sizeof(tb_ruby_repl_default_styles) /
                                                      sizeof(tb_ruby_repl_default_styles[0]);
    made->colors = made->color ? tb_screen_colors_from_environment() : TB_SCREEN_COLORS_NONE;

    tb_edit_buffer_create(NULL, &made->buffer);
    tb_edit_buffer_set_highlighter(made->buffer, tb_ruby_repl_highlight, made);
    const tb_line_history_options history = {.capacity = options->history_capacity == 0
                                                             ? TB_RUBY_REPL_HISTORY_CAPACITY
                                                             : options->history_capacity};
    tb_line_history_create(&history, &made->history);
    const tb_completion_options completion = {.word = tb_ruby_repl_word};
    tb_completion_create(&completion, &made->completion);
    const tb_completion_source source = {.name = TB_RUBY_REPL_SOURCE,
                                         .description =
                                             "Ruby's names: locals, methods, constants, globals, "
                                             "keywords, a receiver's methods and require's files.",
                                         .function = tb_ruby_repl_complete,
                                         .user = made};
    (void)tb_completion_add_source(made->completion, &source);
    tb_keymap_create(NULL, &made->keymap);
    tb_edit_actions_bind_emacs(made->keymap);
    const tb_edit_context_options context = {.buffer = made->buffer,
                                             .history = made->history,
                                             .completion = made->completion,
                                             .multiline = true,
                                             .is_complete = tb_ruby_repl_is_whole,
                                             .is_complete_user = made};
    tb_edit_context_create(&context, &made->context);
    made->keys = TB_LITERAL(tb_keymap_state) TB_KEYMAP_STATE_INIT;
    tb_ruby_repl_add_standard_commands(made);
    tb_ruby_repl_load_history(made);
    /* Recalling begins after the newest entry, the loaded ones included. */
    tb_edit_context_reset(made->context);
    *repl = made;
    return TB_SCRIPT_OK;
}

void tb_ruby_repl_destroy(tb_ruby_repl *repl)
{
    if (repl == NULL)
    {
        return;
    }
    tb_edit_context_destroy(repl->context);
    tb_keymap_destroy(repl->keymap);
    tb_completion_destroy(repl->completion);
    tb_line_history_destroy(repl->history);
    tb_edit_buffer_destroy(repl->buffer);
    tb_script_session_destroy(repl->session);
    if (repl->own_script)
    {
        tb_script_destroy(repl->script);
    }
    tb_vfs_destroy(repl->vfs);
    tb_ruby_repl_entry *entries = TB_ARRAY_DATA(repl->commands, tb_ruby_repl_entry);
    for (size_t index = 0; index < tb_array_length(repl->commands); index++)
    {
        tb_str_free(NULL, entries[index].name);
        tb_str_free(NULL, entries[index].summary);
    }
    tb_array_destroy(repl->commands);
    tb_array_destroy(repl->tokens);
    tb_str_free(NULL, repl->prompt);
    tb_str_free(NULL, repl->continuation_prompt);
    tb_str_free(NULL, repl->banner);
    tb_str_free(NULL, repl->history_path);
    tb_free(repl);
}

/* ---------------------------------------------------------------------------
 * Front ends.
 * ------------------------------------------------------------------------- */

void tb_ruby_repl_end(tb_ruby_repl *repl, int status)
{
    TB_ASSERT(repl != NULL);
    repl->ended = true;
    repl->status = status;
}

bool tb_ruby_repl_ended(const tb_ruby_repl *repl)
{
    TB_ASSERT(repl != NULL);
    return repl->ended;
}

int tb_ruby_repl_exit_status(const tb_ruby_repl *repl)
{
    TB_ASSERT(repl != NULL);
    return repl->status;
}

const char *tb_ruby_repl_prompt(const tb_ruby_repl *repl, size_t line)
{
    TB_ASSERT(repl != NULL);
    return line == 0 ? repl->prompt : repl->continuation_prompt;
}

tb_edit_signal tb_ruby_repl_key(tb_ruby_repl *repl, const tb_keystroke *key)
{
    TB_ASSERT(repl != NULL && key != NULL);
    if (repl->ended)
    {
        return TB_EDIT_SIGNAL_END;
    }
    const tb_edit_signal signal =
        tb_edit_context_key(repl->context, repl->keymap, &repl->keys, key);
    if (signal == TB_EDIT_SIGNAL_ACCEPT)
    {
        const tb_text shown = tb_edit_buffer_text(repl->buffer);
        tb_text entry = tb_text_copy(NULL, shown);
        tb_edit_context_reset(repl->context);
        (void)tb_ruby_repl_submit(repl, entry);
        tb_text_free(NULL, entry);
    }
    else if (signal == TB_EDIT_SIGNAL_INTERRUPT)
    {
        tb_edit_context_reset(repl->context);
    }
    else if (signal == TB_EDIT_SIGNAL_END)
    {
        tb_ruby_repl_end(repl, 0);
    }
    return repl->ended ? TB_EDIT_SIGNAL_END : signal;
}

/* Hears a request to stop while an entry runs at a terminal, which is not
 * raw then, so that Ctrl+C is a signal: the entry is interrupted. */
static void tb_ruby_repl_heard(tb_shutdown_reason reason, void *context)
{
    tb_ruby_repl *repl = (tb_ruby_repl *)context;
    (void)reason;
    tb_script_interrupt(repl->script);
}

/* Submits an entry typed at a terminal, so that Ctrl+C interrupts it as it
 * runs; a request to end the process, as `kill` makes, interrupts it too and
 * ends the REPL. Where requests cannot be heard, the entry runs as it is. */
static void tb_ruby_repl_submit_interruptible(tb_ruby_repl *repl, tb_text entry)
{
    if (tb_shutdown_acquire() != TB_SHUTDOWN_OK)
    {
        (void)tb_ruby_repl_submit(repl, entry);
        return;
    }
    /* A Ctrl+C that came between entries stops none. */
    tb_script_interrupt_clear(repl->script);
    const bool listening = tb_shutdown_listen(tb_ruby_repl_heard, repl) == TB_SHUTDOWN_OK;
    (void)tb_ruby_repl_submit(repl, entry);
    if (listening)
    {
        tb_shutdown_unlisten(tb_ruby_repl_heard, repl);
    }
    const tb_shutdown_reason reason = tb_shutdown_requested();
    tb_shutdown_release();
    if (reason == TB_SHUTDOWN_HANGUP)
    {
        tb_ruby_repl_end(repl, TB_RUBY_REPL_HUNG_UP);
    }
    else if (reason != TB_SHUTDOWN_NONE && reason != TB_SHUTDOWN_INTERRUPT)
    {
        tb_ruby_repl_end(repl, TB_RUBY_REPL_TERMINATED);
    }
}

int tb_ruby_repl_run(tb_ruby_repl *repl, tb_terminal *terminal, tb_terminal_error *error)
{
    TB_ASSERT(repl != NULL && terminal != NULL);
    tb_line_editor_options options = {0};
    options.history = repl->history;
    options.manual_history = true;
    options.completion = repl->completion;
    options.keymap = repl->keymap;
    options.multiline = true;
    options.is_complete = tb_ruby_repl_is_whole;
    options.is_complete_user = repl;
    options.continuation_prompt = repl->continuation_prompt;
    if (repl->color)
    {
        options.styles = repl->styles;
        options.style_count = repl->style_count;
        options.colors = repl->colors;
    }
    tb_line_editor *editor = NULL;
    tb_line_editor_create(&options, &editor);
    if (repl->color)
    {
        tb_edit_buffer_set_highlighter(tb_line_editor_buffer(editor), tb_ruby_repl_highlight, repl);
    }
    if (repl->banner == NULL)
    {
        tb_ruby_repl_say(repl, TB_SCRIPT_OUTPUT,
                         "Tenacious Badger %s, Ruby by mruby. .help for help; exit or Ctrl+D "
                         "to leave.\n",
                         tb_runtime_version_string());
    }
    else if (repl->banner[0] != '\0')
    {
        tb_ruby_repl_say(repl, TB_SCRIPT_OUTPUT, "%s\n", repl->banner);
    }
    (void)repl->console->flush(repl->console->context);
    while (!repl->ended)
    {
        const char *line = NULL;
        size_t length = 0;
        const tb_line_result result =
            tb_line_editor_read(editor, terminal, repl->prompt, &line, &length, error);
        if (result == TB_LINE_INTERRUPTED)
        {
            continue;
        }
        if (result == TB_LINE_END)
        {
            tb_ruby_repl_end(repl, 0);
            break;
        }
        if (result != TB_LINE_OK)
        {
            tb_ruby_repl_end(repl, TB_RUBY_REPL_FAILED);
            break;
        }
        tb_text entry = tb_text_copy(NULL, tb_text_make(line, length));
        tb_ruby_repl_submit_interruptible(repl, entry);
        tb_text_free(NULL, entry);
    }
    tb_line_editor_destroy(editor);
    return repl->status;
}

int tb_ruby_repl_run_plain(tb_ruby_repl *repl, tb_line_reader *reader, void *context)
{
    TB_ASSERT(repl != NULL);
    tb_line_editor *editor = NULL;
    tb_line_editor_create(NULL, &editor);
    tb_text_builder entry = TB_TEXT_BUILDER_INIT;
    while (!repl->ended)
    {
        const char *line = NULL;
        size_t length = 0;
        const tb_line_result result =
            tb_line_editor_read_plain(editor, reader, context, &line, &length);
        if (result == TB_LINE_SYSTEM_ERROR)
        {
            tb_ruby_repl_say(repl, TB_SCRIPT_ERROR, "repl: the input could not be read\n");
            tb_ruby_repl_end(repl, TB_RUBY_REPL_FAILED);
            break;
        }
        if (result == TB_LINE_END)
        {
            /* What is left is evaluated, to say why it is not whole. */
            (void)tb_ruby_repl_submit(repl, tb_text_builder_text(&entry));
            tb_ruby_repl_end(repl, repl->ended ? repl->status : 0);
            break;
        }
        if (entry.length > 0)
        {
            tb_text_builder_append_byte(&entry, '\n');
        }
        tb_text_builder_append(&entry, tb_text_make(line, length));
        if (tb_ruby_repl_is_whole(tb_text_builder_text(&entry), repl))
        {
            (void)tb_ruby_repl_submit(repl, tb_text_builder_text(&entry));
            tb_text_builder_truncate(&entry, 0);
        }
    }
    tb_text_builder_release(&entry);
    tb_line_editor_destroy(editor);
    return repl->status;
}

/* ---------------------------------------------------------------------------
 * The primitives beneath.
 * ------------------------------------------------------------------------- */

tb_script_session *tb_ruby_repl_session(const tb_ruby_repl *repl)
{
    TB_ASSERT(repl != NULL);
    return repl->session;
}

tb_edit_buffer *tb_ruby_repl_buffer(const tb_ruby_repl *repl)
{
    TB_ASSERT(repl != NULL);
    return repl->buffer;
}

tb_edit_context *tb_ruby_repl_context(const tb_ruby_repl *repl)
{
    TB_ASSERT(repl != NULL);
    return repl->context;
}

tb_line_history *tb_ruby_repl_history(const tb_ruby_repl *repl)
{
    TB_ASSERT(repl != NULL);
    return repl->history;
}

tb_completion *tb_ruby_repl_completion(const tb_ruby_repl *repl)
{
    TB_ASSERT(repl != NULL);
    return repl->completion;
}

tb_keymap *tb_ruby_repl_keymap(const tb_ruby_repl *repl)
{
    TB_ASSERT(repl != NULL);
    return repl->keymap;
}
