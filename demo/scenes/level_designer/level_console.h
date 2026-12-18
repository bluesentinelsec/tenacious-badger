/* The editor's console: a log of lines, each with a severity, that a
 * viewer filters and searches; and a command line, with the commands typed
 * before and completion of a command's name. It knows nothing of the GUI:
 * a table shows its lines without a widget each. */
#ifndef LEVEL_CONSOLE_H
#define LEVEL_CONSOLE_H

#include "badger/str.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The lines a log keeps at most: the oldest go when it is full. */
#define LEVEL_CONSOLE_MOST_LINES 200000u
/* The commands typed that are kept, and the bytes of one. */
#define LEVEL_CONSOLE_HISTORY 32u
#define LEVEL_CONSOLE_LINE 160u
/* The words of a command, its name first. */
#define LEVEL_CONSOLE_WORDS 8u

typedef enum level_severity
{
    LEVEL_LOG_DEBUG,
    LEVEL_LOG_INFO,
    LEVEL_LOG_WARNING,
    LEVEL_LOG_ERROR,
    LEVEL_LOG_COMMAND, /* a command as it was typed */
    LEVEL_SEVERITY_COUNT
} level_severity;

/* Every severity, as a mask for level_console_shows(). */
#define LEVEL_LOG_ALL ((1u << LEVEL_SEVERITY_COUNT) - 1u)

typedef struct level_console_line
{
    double time;       /* seconds since the editor began */
    uint32_t offset;   /* where its text is among the log's bytes */
    uint32_t length;
    uint8_t severity;  /* a level_severity */
} level_console_line;

typedef struct level_console
{
    level_console_line *lines;
    size_t line_count;
    size_t line_capacity;
    char *text; /* every line's text, one after another */
    size_t text_length;
    size_t text_capacity;
    size_t counts[LEVEL_SEVERITY_COUNT]; /* lines of each severity */
    uint64_t revision;                   /* grows when a line is added or the log cleared */
    /* The commands typed, the newest last, and which one the command line
     * shows: `history_count` when it shows none of them. */
    char history[LEVEL_CONSOLE_HISTORY][LEVEL_CONSOLE_LINE];
    size_t history_count;
    size_t history_at;
} level_console;

/* A command of the console. */
typedef struct level_command
{
    const char *name;  /* "add" */
    const char *usage; /* "add <kind>" */
    const char *help;  /* a sentence */
    /* Run it: `words` are the command's words, its name first. */
    void (*run)(void *user, const tb_text *words, size_t count);
} level_command;

void level_console_init(level_console *console);
void level_console_free(level_console *console);

/* A severity's name: "Warning". */
const char *level_severity_name(level_severity severity);

/* Add a line. Text longer than a line holds is cut. */
void level_console_log(level_console *console, level_severity severity, double time,
                       const char *text);
/* Forget every line. */
void level_console_clear(level_console *console);
/* A line's text; borrowed until a line is added or the log cleared. */
tb_text level_console_text(const level_console *console, size_t line);
/* Whether a viewer shows a line: its severity is in the mask, and it holds
 * the text searched for, whatever the case of its letters. Empty text is
 * in every line. */
bool level_console_shows(const level_console *console, size_t line, uint32_t mask, tb_text search);

/* --- The command line. --- */

/* Split a command into its words, at spaces. Returns how many, at most
 * LEVEL_CONSOLE_WORDS; the words are borrowed from `text`. */
size_t level_console_split(tb_text text, tb_text *words);
/* Remember a command typed, unless it is the one typed last. */
void level_console_remember(level_console *console, const char *text);
/* The command typed before the one the command line shows (`older`), or
 * after it; NULL past the oldest, and "" past the newest. */
const char *level_console_recall(level_console *console, bool older);
/* Complete a command's name: the name after `current` among those that
 * begin with `prefix`, in the table's order, the first when `current` is
 * not one of them; NULL when none does. Tab pressed again goes on to the
 * next. */
const char *level_console_complete(const level_command *commands, size_t count, tb_text prefix,
                                   tb_text current);
/* Run a command typed: it is logged and remembered, then its command is
 * run, or the log says there is no such command. False for one unknown or
 * empty. */
bool level_console_run(level_console *console, const level_command *commands, size_t count,
                       const char *text, double time, void *user);

#endif
