/* `badger new` and its alias `badger init`: the front end of
 * badger/project_new.h on the command line, as docs/badger-new.md
 * specifies it. Every value is a named flag; what is not given is asked for
 * when a person is at the terminal. Each question is its name, one
 * sentence, and either every choice or the value Enter keeps. Nothing is
 * written until the confirmation is accepted. */
#include "host_commands.h"

#include "badger/assert.h"
#include "badger/cli.h"
#include "badger/color.h"
#include "badger/command.h"
#include "badger/fmt.h"
#include "badger/platform.h"
#include "badger/process.h"
#include "badger/project_new.h"
#include "badger/str.h"
#include "badger/vcs.h"

#include <stdint.h>
#include <stdlib.h>

/* Bytes enough for a path, an answer or a line. */
#define TB_NEW_LINE_CAPACITY 4096

/* A confirmation row's label, padded to this. */
#define TB_NEW_LABEL_WIDTH 16

/* A choice's value, padded so its detail lines up. */
#define TB_NEW_CHOICE_WIDTH 14

/* The year that the system's time is counted from. */
#define TB_NEW_FIRST_YEAR 1970
#define TB_NEW_NANOSECONDS_A_DAY (INT64_C(86400) * INT64_C(1000000000))

/* The exit code of a project not made, cancelled or failed, and of one that was made and
 * could not be put on GitHub. */
#define TB_NEW_FAILED 1

/* What the command line gave. */
typedef struct tb_new_flags
{
    const char *values[TB_PROJECT_FIELD_COUNT];
    bool yes;
    bool dry_run;
    bool no_scaffold;
    /* badger's own, which may come after the command too, as Cargo takes them. */
    bool quiet;
    bool verbose;
    size_t color;
    bool color_given;
} tb_new_flags;

/* --color's choices, as badger's own --color has them. */
static const char *const tb_new_color_choices[] = {"auto", "always", "never"};

/* One value of a closed set. `later` is shown and is not what this command
 * creates yet: choosing it is refused by the field's own rule. */
typedef struct tb_new_choice
{
    const char *value;
    const char *detail;
    bool later;
} tb_new_choice;

/* What decision 0010 has four types for, of which a game is an app. */
static const tb_new_choice tb_new_types[] = {
    {"app", "a desktop application: a window, menus and buttons", false},
    {"game", "a game, or a multi-media application on the whole display", false},
    {"tool", "a command-line program", false},
    {"library", "a shared library, for programs to link", false},
    {"plugin", "one tool of the studio", true},
};

/* The languages of decision 0056. */
static const tb_new_choice tb_new_languages[] = {
    {"c", "built by your C compiler", false},
    {"cpp", "C++, built by your C++ compiler", false},
    {"ruby", "for a tool", false},
};

/* The licenses a new project usually takes. Any other SPDX expression is
 * still accepted. */
static const tb_new_choice tb_new_licenses[] = {
    {"MIT", NULL, false},
    {"Apache-2.0", NULL, false},
    {"BSD-2-Clause", NULL, false},
};

static const tb_new_choice tb_new_version_control[] = {
    {"git", "make a repository", false},
    {"none", "no repository", false},
};

static const tb_new_choice tb_new_visibilities[] = {
    {"none", "keep it on this computer", false},
    {"private", "on GitHub, for those you let in", false},
    {"public", "on GitHub, for everyone", false},
};

static const tb_new_choice tb_new_services[] = {
    {"none", "no workflow", false},
    {"github", "build, test and package it on Windows, macOS and Linux", false},
};

/* A run of `badger new`. */
typedef struct tb_new_run
{
    const tb_command_call *call;
    tb_project_plan *plan;
    bool interactive;
    /* Less than 0 quiet, more than 0 verbose; and whether to color each
     * stream (badger/color.h). */
    int verbosity;
    bool color_output;
    bool color_error;
    /* What the user answered, for the line that makes the same project. */
    bool answered[TB_PROJECT_FIELD_COUNT];
} tb_new_run;

/* -------------------------------------------------------------------------
 * Output.
 * ------------------------------------------------------------------------- */

static void tb_new_say(const tb_new_run *run, const char *format, const char *text)
{
    (void)tb_command_print(run->call, format, text);
}

/* Text in a style on standard output. */
static void tb_new_styled(const tb_new_run *run, tb_color_style style, const char *text)
{
    (void)tb_color_write(run->call->io->output, run->call->io->output_context, run->color_output,
                         style, "%s", text);
}

/* `error: MESSAGE` on standard error, as docs/badger-new.md shows. */
static void tb_new_error(const tb_new_run *run, const char *message)
{
    char *const line = tb_fmt_string(NULL, "error: %s\n", message);
    tb_color_write_diagnostic(run->call->io->error, run->call->io->error_context, run->color_error,
                              line, tb_str_length(line));
    tb_str_free(NULL, line);
}

/* `warning: MESSAGE` on standard error: something the user should fix, which
 * did not stop the project being made. Said even with --quiet. */
static void tb_new_warning(const tb_new_run *run, const char *message)
{
    char *const line = tb_fmt_string(NULL, "warning: %s\n", message);
    tb_color_write_diagnostic(run->call->io->error, run->call->io->error_context, run->color_error,
                              line, tb_str_length(line));
    tb_str_free(NULL, line);
}

/* A mark of failure before a reason, under a question. */
static void tb_new_refused(const tb_new_run *run, const char *message)
{
    (void)tb_command_print(run->call, "  ");
    tb_new_styled(run, TB_COLOR_STYLE_ERROR, "\xe2\x9c\x97");
    (void)tb_command_print(run->call, " %s\n", message);
}

/* A value for the command line that would give it: quoted when it holds a
 * space or a quote. */
static void tb_new_print_argument(const tb_new_run *run, const char *value)
{
    if (tb_str_find_any(value, 0, TB_STR_END, " \"'\\$") == TB_STR_NOT_FOUND && value[0] != '\0')
    {
        tb_new_say(run, "%s", value);
        return;
    }
    (void)tb_command_print(run->call, "\"");
    for (size_t index = 0; value[index] != '\0'; index++)
    {
        const char c = value[index];
        if (c == '"' || c == '\\' || c == '$')
        {
            (void)tb_command_print(run->call, "\\");
        }
        (void)tb_command_print(run->call, "%c", c);
    }
    (void)tb_command_print(run->call, "\"");
}

/* -------------------------------------------------------------------------
 * Questions.
 * ------------------------------------------------------------------------- */

/* Reads an answer; false at the end of the input. */
static bool tb_new_read(const tb_new_run *run, char *answer, size_t capacity)
{
    size_t length = 0;

    (void)tb_command_flush(run->call);
    if (!tb_command_read_line(run->call, answer, capacity, &length))
    {
        return false;
    }
    /* Spaces at either end are never meant. */
    while (length > 0 && (answer[length - 1] == ' ' || answer[length - 1] == '\t'))
    {
        length--;
    }
    answer[length] = '\0';
    size_t start = 0;
    while (answer[start] == ' ' || answer[start] == '\t')
    {
        start++;
    }
    if (start > 0)
    {
        (void)tb_fmt_buffer(answer, capacity, "%s", answer + start);
    }
    return true;
}

/* What a question is deciding, in one sentence. */
static const char *tb_new_hint(tb_project_field field)
{
    switch (field)
    {
    case TB_PROJECT_FIELD_NAME:
        return "The name people see. The program's file name is made from it.";
    case TB_PROJECT_FIELD_TYPE:
        return "What this project is.";
    case TB_PROJECT_FIELD_LANGUAGE:
        return "What it is written in.";
    case TB_PROJECT_FIELD_VERSION:
        return "The release, MAJOR.MINOR.PATCH.";
    case TB_PROJECT_FIELD_DESCRIPTION:
        return "One sentence about the project.";
    case TB_PROJECT_FIELD_PUBLISHER:
        return "Who publishes it.";
    case TB_PROJECT_FIELD_LICENSE:
        return "The SPDX license. Another expression is accepted.";
    case TB_PROJECT_FIELD_BINARY:
        return "The program's file name.";
    case TB_PROJECT_FIELD_COPYRIGHT:
        return "The copyright line.";
    case TB_PROJECT_FIELD_ID:
        return "The application identifier.";
    case TB_PROJECT_FIELD_MODULE:
        return "Where the package is fetched from.";
    case TB_PROJECT_FIELD_DIRECTORY:
        return "Where the project is written.";
    case TB_PROJECT_FIELD_VCS:
        return "The version-control system.";
    case TB_PROJECT_FIELD_GITHUB:
        return "Whether it is put on GitHub, with gh, and who may see it there.";
    case TB_PROJECT_FIELD_CI:
        return "What checks it after each push.";
    case TB_PROJECT_FIELD_ENGINE:
        return "The badger library it is built with.";
    case TB_PROJECT_FIELD_COUNT:
        break;
    }
    return "";
}

/* The closed set a field offers, or NULL when the answer is free text. */
static const tb_new_choice *tb_new_choices(tb_project_field field, size_t *count)
{
    switch (field)
    {
    case TB_PROJECT_FIELD_TYPE:
        *count = sizeof(tb_new_types) / sizeof(tb_new_types[0]);
        return tb_new_types;
    case TB_PROJECT_FIELD_LANGUAGE:
        *count = sizeof(tb_new_languages) / sizeof(tb_new_languages[0]);
        return tb_new_languages;
    case TB_PROJECT_FIELD_LICENSE:
        *count = sizeof(tb_new_licenses) / sizeof(tb_new_licenses[0]);
        return tb_new_licenses;
    case TB_PROJECT_FIELD_VCS:
        *count = sizeof(tb_new_version_control) / sizeof(tb_new_version_control[0]);
        return tb_new_version_control;
    case TB_PROJECT_FIELD_GITHUB:
        *count = sizeof(tb_new_visibilities) / sizeof(tb_new_visibilities[0]);
        return tb_new_visibilities;
    case TB_PROJECT_FIELD_CI:
        *count = sizeof(tb_new_services) / sizeof(tb_new_services[0]);
        return tb_new_services;
    case TB_PROJECT_FIELD_NAME:
    case TB_PROJECT_FIELD_VERSION:
    case TB_PROJECT_FIELD_DESCRIPTION:
    case TB_PROJECT_FIELD_PUBLISHER:
    case TB_PROJECT_FIELD_BINARY:
    case TB_PROJECT_FIELD_COPYRIGHT:
    case TB_PROJECT_FIELD_ID:
    case TB_PROJECT_FIELD_MODULE:
    case TB_PROJECT_FIELD_DIRECTORY:
    case TB_PROJECT_FIELD_ENGINE:
    case TB_PROJECT_FIELD_COUNT:
        *count = 0;
        return NULL;
    }
    *count = 0;
    return NULL;
}

/* The question, its sentence, its choices, and the value Enter keeps. */
static void tb_new_question(const tb_new_run *run, tb_project_field field)
{
    size_t count = 0;
    const tb_new_choice *const choices = tb_new_choices(field, &count);
    const char *const current = tb_project_plan_get(run->plan, field);

    (void)tb_command_print(run->call, "\n");
    tb_new_styled(run, TB_COLOR_STYLE_HEADING, tb_project_field_label(field));
    (void)tb_command_print(run->call, "\n  %s\n", tb_new_hint(field));
    if (count > 0)
    {
        (void)tb_command_print(run->call, "\n");
    }
    for (size_t index = 0; index < count; index++)
    {
        const tb_new_choice *const choice = &choices[index];
        const bool selected = tb_str_equal(current, choice->value);
        (void)tb_command_print(run->call, "    %s %-*s", selected ? "\xe2\x97\x8f" : "\xe2\x97\x8b",
                               TB_NEW_CHOICE_WIDTH, choice->value);
        if (choice->detail != NULL)
        {
            (void)tb_command_print(run->call, " %s", choice->detail);
        }
        if (choice->later)
        {
            (void)tb_command_print(run->call, "    ");
            tb_new_styled(run, TB_COLOR_STYLE_DIM, "later");
        }
        (void)tb_command_print(run->call, "\n");
    }
    (void)tb_command_print(run->call, "\n  %s \xe2\x80\xba ", current);
}

/* Asks for a field until it is given a value its rule keeps; an empty
 * answer takes the value shown. False at the end of the input. */
static bool tb_new_ask(tb_new_run *run, tb_project_field field)
{
    char answer[TB_NEW_LINE_CAPACITY] = {0};
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};

    for (;;)
    {
        char *const fallback = tb_str_dup(NULL, tb_project_plan_get(run->plan, field));
        tb_new_question(run, field);
        if (!tb_new_read(run, answer, sizeof(answer)))
        {
            tb_str_free(NULL, fallback);
            return false;
        }
        const char *const value = answer[0] != '\0' ? answer : fallback;
        const bool kept = tb_project_plan_set(run->plan, field, value, message, sizeof(message));
        tb_str_free(NULL, fallback);
        if (kept)
        {
            run->answered[field] = answer[0] != '\0';
            return true;
        }
        tb_new_refused(run, message);
    }
}

/* -------------------------------------------------------------------------
 * The summary.
 * ------------------------------------------------------------------------- */

/* One fact of the confirmation: its label, its value, and a note. */
static void tb_new_fact(const tb_new_run *run, const char *label, tb_project_field field,
                        const char *note)
{
    (void)tb_command_print(run->call, "  %-*s %s\n", TB_NEW_LABEL_WIDTH, label,
                           tb_project_plan_get(run->plan, field));
    if (note == NULL)
    {
        return;
    }
    (void)tb_command_print(run->call, "  %-*s", TB_NEW_LABEL_WIDTH, "");
    tb_new_styled(
        run, tb_str_starts_with(note, "(warning:") ? TB_COLOR_STYLE_WARNING : TB_COLOR_STYLE_DIM,
        note);
    (void)tb_command_print(run->call, "\n");
}

/* The summary's note on --vcs: why there is no repository, or that one is
 * kept; NULL when one is made, or none was asked for. */
static const char *tb_new_repository_note(tb_new_run *run)
{
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};

    switch (tb_project_plan_repository(run->plan, message, sizeof(message)))
    {
    case TB_PROJECT_REPOSITORY_REUSED:
        return "(the existing repository)";
    case TB_PROJECT_REPOSITORY_UNAVAILABLE:
        return "(warning: git was not found)";
    case TB_PROJECT_REPOSITORY_INSIDE:
        return "(inside a repository already)";
    case TB_PROJECT_REPOSITORY_MADE:
    case TB_PROJECT_REPOSITORY_NONE:
        break;
    }
    return NULL;
}

/* What is said of the repository once the project is made, or would be: a
 * warning when git was not found, and a line when the project is inside a
 * repository already. `repository` and `message` are what
 * tb_project_plan_repository() said before anything was written. */
static void tb_new_say_repository(const tb_new_run *run, tb_project_repository repository,
                                  const char *message)
{
    if (repository == TB_PROJECT_REPOSITORY_UNAVAILABLE)
    {
        tb_new_warning(run, message);
    }
    else if (repository == TB_PROJECT_REPOSITORY_INSIDE && run->verbosity >= 0)
    {
        (void)tb_command_print(run->call, "%s\n", message);
    }
}

/* Whether the project goes on GitHub, and whether it has a workflow: both only when
 * asked. */
static bool tb_new_on_github(const tb_new_run *run)
{
    return !tb_str_equal(tb_project_plan_get(run->plan, TB_PROJECT_FIELD_GITHUB), "none");
}

static bool tb_new_has_workflow(const tb_new_run *run)
{
    return !tb_str_equal(tb_project_plan_get(run->plan, TB_PROJECT_FIELD_CI), "none");
}

static void tb_new_summary(tb_new_run *run)
{
    char note[TB_NEW_LINE_CAPACITY] = {0};
    const char *const binary = tb_project_plan_get(run->plan, TB_PROJECT_FIELD_BINARY);
    const char *const kind =
        tb_project_type_summary(tb_project_plan_get(run->plan, TB_PROJECT_FIELD_TYPE));
    const char first = kind[0] >= 'a' && kind[0] <= 'z' ? (char)(kind[0] - 'a' + 'A') : kind[0];

    (void)tb_command_print(run->call, "\n  ");
    tb_new_styled(run, TB_COLOR_STYLE_HEADING, binary);
    (void)tb_command_print(run->call, "\n  %c%s, in %s\n\n", first, kind + 1,
                           tb_project_plan_get(run->plan, TB_PROJECT_FIELD_DIRECTORY));
    tb_new_fact(run, "Name", TB_PROJECT_FIELD_NAME, NULL);
    (void)tb_fmt_buffer(note, sizeof(note), "(the program: %s.exe on Windows)", binary);
    tb_new_fact(run, "Program", TB_PROJECT_FIELD_BINARY, note);
    tb_new_fact(run, "Version", TB_PROJECT_FIELD_VERSION, NULL);
    tb_new_fact(run, "Description", TB_PROJECT_FIELD_DESCRIPTION, NULL);
    if (tb_project_plan_given(run->plan, TB_PROJECT_FIELD_PUBLISHER) ||
        !tb_str_equal(tb_project_plan_get(run->plan, TB_PROJECT_FIELD_PUBLISHER),
                      "Unknown Publisher"))
    {
        tb_new_fact(run, "Publisher", TB_PROJECT_FIELD_PUBLISHER, NULL);
    }
    else
    {
        tb_new_fact(run, "Publisher", TB_PROJECT_FIELD_PUBLISHER,
                    "(warning: set --publisher, or git's user.name)");
    }
    tb_new_fact(run, "Copyright", TB_PROJECT_FIELD_COPYRIGHT, NULL);
    tb_new_fact(run, "License", TB_PROJECT_FIELD_LICENSE, NULL);
    tb_new_fact(run, "Identifier", TB_PROJECT_FIELD_ID, NULL);
    tb_new_fact(run, "Module", TB_PROJECT_FIELD_MODULE, NULL);
    tb_new_fact(run, "Directory", TB_PROJECT_FIELD_DIRECTORY, NULL);
    if (tb_project_plan_get(run->plan, TB_PROJECT_FIELD_ENGINE)[0] != '\0')
    {
        tb_new_fact(run, "Engine", TB_PROJECT_FIELD_ENGINE, "(fetched by the first build)");
    }
    tb_new_fact(run, "Version control", TB_PROJECT_FIELD_VCS, tb_new_repository_note(run));
    if (tb_new_on_github(run))
    {
        tb_new_fact(run, "GitHub", TB_PROJECT_FIELD_GITHUB, "(gh makes the repository)");
    }
    if (tb_new_has_workflow(run))
    {
        tb_new_fact(run, "CI", TB_PROJECT_FIELD_CI, NULL);
    }
    (void)tb_command_print(run->call, "\n");
}

/* Whether `answer` is `word`, without regard to case. */
static bool tb_new_same(const char *answer, const char *word)
{
    size_t index = 0;

    for (; answer[index] != '\0' && word[index] != '\0'; index++)
    {
        char left = answer[index];
        char right = word[index];
        if (left >= 'A' && left <= 'Z')
        {
            left = (char)(left - 'A' + 'a');
        }
        if (right >= 'A' && right <= 'Z')
        {
            right = (char)(right - 'A' + 'a');
        }
        if (left != right)
        {
            return false;
        }
    }
    return answer[index] == '\0' && word[index] == '\0';
}

/* A field named by its label, its flag, or its flag without the dashes. */
static bool tb_new_names(const char *answer, tb_project_field field)
{
    const char *const flag = tb_project_field_flag(field);

    return tb_new_same(answer, tb_project_field_label(field)) || tb_str_equal(answer, flag) ||
           tb_str_equal(answer, flag + 2);
}

/* Every field, one name a line, until one is named. False at the end of
 * the input. */
static bool tb_new_edit(tb_new_run *run)
{
    char answer[TB_NEW_LINE_CAPACITY] = {0};

    for (;;)
    {
        (void)tb_command_print(run->call, "\n");
        tb_new_styled(run, TB_COLOR_STYLE_HEADING, "Revise");
        (void)tb_command_print(run->call, "\n\n");
        for (size_t index = 0; index < TB_PROJECT_FIELD_COUNT; index++)
        {
            (void)tb_command_print(run->call, "  %s\n",
                                   tb_project_field_label((tb_project_field)index));
        }
        (void)tb_command_print(run->call, "\n  \xe2\x80\xba ");
        if (!tb_new_read(run, answer, sizeof(answer)))
        {
            return false;
        }
        for (size_t index = 0; index < TB_PROJECT_FIELD_COUNT; index++)
        {
            if (tb_new_names(answer, (tb_project_field)index))
            {
                return tb_new_ask(run, (tb_project_field)index);
            }
        }
        char reason[TB_NEW_LINE_CAPACITY] = {0};
        (void)tb_fmt_buffer(reason, sizeof(reason), "\"%s\" is not one of them.", answer);
        tb_new_refused(run, reason);
    }
}

/* -------------------------------------------------------------------------
 * The run.
 * ------------------------------------------------------------------------- */

/* The bytes of a long flag's name, `--name` of `--name=value`. */
static size_t tb_new_flag_length(const char *argument)
{
    const size_t equals = tb_str_find_char(argument, 0, TB_STR_END, '=');
    return equals == TB_STR_NOT_FOUND ? tb_str_length(argument) : equals;
}

/* Whether two arguments give the same long flag. */
static bool tb_new_same_flag(const char *left, const char *right)
{
    const size_t length = tb_new_flag_length(left);

    if (tb_new_flag_length(right) != length)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        if (left[index] != right[index])
        {
            return false;
        }
    }
    return true;
}

/* A flag given twice, which is an error: each is given once. NULL for none. */
static const char *tb_new_repeated(const tb_command_call *call)
{
    for (size_t index = 1; index < call->count; index++)
    {
        const char *const argument = call->arguments[index];
        if (tb_str_equal(argument, "--"))
        {
            return NULL;
        }
        if (!tb_str_starts_with(argument, "--"))
        {
            continue;
        }
        for (size_t other = index + 1; other < call->count; other++)
        {
            if (tb_str_equal(call->arguments[other], "--"))
            {
                break;
            }
            if (tb_new_same_flag(argument, call->arguments[other]))
            {
                return argument;
            }
        }
    }
    return NULL;
}

/* Gives the plan what the command line gave; false with the error said. */
static bool tb_new_apply_flags(tb_new_run *run, const tb_new_flags *flags)
{
    /* The directory and the binary first: the name's rule looks at them. */
    static const tb_project_field order[] = {
        TB_PROJECT_FIELD_DIRECTORY,   TB_PROJECT_FIELD_BINARY,    TB_PROJECT_FIELD_NAME,
        TB_PROJECT_FIELD_TYPE,        TB_PROJECT_FIELD_LANGUAGE,  TB_PROJECT_FIELD_VERSION,
        TB_PROJECT_FIELD_DESCRIPTION, TB_PROJECT_FIELD_PUBLISHER, TB_PROJECT_FIELD_LICENSE,
        TB_PROJECT_FIELD_COPYRIGHT,   TB_PROJECT_FIELD_ID,        TB_PROJECT_FIELD_MODULE,
        TB_PROJECT_FIELD_VCS,         TB_PROJECT_FIELD_GITHUB,    TB_PROJECT_FIELD_CI,
        TB_PROJECT_FIELD_ENGINE,
    };
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    char line[TB_NEW_LINE_CAPACITY] = {0};

    for (size_t index = 0; index < sizeof(order) / sizeof(order[0]); index++)
    {
        const tb_project_field field = order[index];
        const char *const value = flags->values[field];
        if (value == NULL || tb_project_plan_set(run->plan, field, value, message, sizeof(message)))
        {
            continue;
        }
        if (message[0] == '"')
        {
            (void)tb_fmt_buffer(line, sizeof(line), "%s %s", tb_project_field_flag(field), message);
        }
        else
        {
            (void)tb_fmt_buffer(line, sizeof(line), "%s \"%s\": %s", tb_project_field_flag(field),
                                value, message);
        }
        tb_new_error(run, line);
        return false;
    }
    return true;
}

/* "./Weather-Report", or "here" for the current directory. */
static const char *tb_new_where(tb_new_run *run)
{
    const char *const directory = tb_project_plan_get(run->plan, TB_PROJECT_FIELD_DIRECTORY);
    return tb_str_equal(directory, ".") || tb_str_equal(directory, "./") ? "here" : directory;
}

static void tb_new_dry_run(tb_new_run *run)
{
    const char *names[TB_PROJECT_MOST_FILES] = {NULL};
    const size_t count = tb_project_plan_files(run->plan, names, TB_PROJECT_MOST_FILES);
    const bool here = tb_str_equal(tb_new_where(run), "here");
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    const tb_project_repository repository =
        tb_project_plan_repository(run->plan, message, sizeof(message));

    (void)tb_command_print(
        run->call, "Would create %s `%s` %s%s%s:\n",
        tb_project_plan_get(run->plan, TB_PROJECT_FIELD_TYPE),
        tb_project_plan_get(run->plan, TB_PROJECT_FIELD_BINARY), here ? "" : "in ",
        tb_new_where(run),
        tb_project_plan_examples(run->plan) ? "" : ", without the examples (--no-scaffold)");
    for (size_t index = 0; index < count; index++)
    {
        (void)tb_command_print(run->call, "  %s\n", names[index]);
    }
    if (repository == TB_PROJECT_REPOSITORY_MADE)
    {
        (void)tb_command_print(run->call, "and run `%s init`.\n",
                               tb_project_plan_get(run->plan, TB_PROJECT_FIELD_VCS));
    }
    else if (repository == TB_PROJECT_REPOSITORY_REUSED)
    {
        (void)tb_command_print(run->call, "in the existing %s repository.\n",
                               tb_project_plan_get(run->plan, TB_PROJECT_FIELD_VCS));
    }
    if (tb_new_on_github(run))
    {
        (void)tb_command_print(run->call, "Then make a %s repository of it on GitHub.\n",
                               tb_project_plan_get(run->plan, TB_PROJECT_FIELD_GITHUB));
    }
    tb_new_say_repository(run, repository, message);
}

/* What a person reads once it is made: the one line that makes it again
 * without questions, and what to do next. */
static void tb_new_next_steps(tb_new_run *run)
{
    (void)tb_command_print(run->call, "\n  To make the same project without questions:\n    "
                                      "badger new");
    for (size_t index = 0; index < TB_PROJECT_FIELD_COUNT; index++)
    {
        const tb_project_field field = (tb_project_field)index;
        if (!run->answered[field] && !tb_project_plan_given(run->plan, field))
        {
            continue;
        }
        if (!run->answered[field] && tb_project_field_asked(field))
        {
            continue;
        }
        (void)tb_command_print(run->call, " %s ", tb_project_field_flag(field));
        tb_new_print_argument(run, tb_project_plan_get(run->plan, field));
    }
    if (!tb_project_plan_examples(run->plan))
    {
        (void)tb_command_print(run->call, " --no-scaffold");
    }
    (void)tb_command_print(run->call, " --yes\n\nNext:\n");
    if (!tb_str_equal(tb_new_where(run), "here"))
    {
        const char *const directory = tb_project_plan_get(run->plan, TB_PROJECT_FIELD_DIRECTORY);
        (void)tb_command_print(run->call, "  cd ");
        tb_new_print_argument(run, tb_str_starts_with(directory, "./") ? directory + 2 : directory);
        (void)tb_command_print(run->call, "\n");
    }
    if (!tb_str_equal(tb_project_plan_get(run->plan, TB_PROJECT_FIELD_LANGUAGE), "ruby"))
    {
        const char *const type = tb_project_plan_get(run->plan, TB_PROJECT_FIELD_TYPE);
        const bool tool = tb_str_equal(type, "tool");
        if (tb_str_equal(type, "library"))
        {
            (void)tb_command_print(run->call,
                                   "  badger test     build it and run its tests\n"
                                   "  badger build    build it, and say where the library is\n"
                                   "  badger package  make what the programs that use it need\n");
            return;
        }
        (void)tb_command_print(run->call,
                               "  badger run%s    build it and run it\n"
                               "  badger test%s   build it and run its tests\n"
                               "  badger build%s  build it, and say where its program is\n",
                               tool ? " --args Seattle" : "", tool ? "               " : "",
                               tool ? "              " : "");
        return;
    }
    (void)tb_command_print(run->call,
                           "  badger run --args Seattle    run it, passing \"Seattle\" to "
                           "main(args)\n"
                           "  badger test                  run its tests\n"
                           "  badger build                 ship it as one program, in "
                           "out/dist\n");
}

/* Whether the plan writes a file of this name. */
static bool tb_new_writes(const tb_new_run *run, const char *name)
{
    const char *names[TB_PROJECT_MOST_FILES] = {NULL};
    const size_t count = tb_project_plan_files(run->plan, names, TB_PROJECT_MOST_FILES);
    bool found = false;

    for (size_t index = 0; index < count && !found; index++)
    {
        found = tb_str_equal(names[index], name);
    }
    return found;
}

/* "Created tool `Weather-Report` in ./Weather-Report", and the repository
 * it is in when that was there before. */
static void tb_new_say_created(tb_new_run *run, bool reused)
{
    const bool here = tb_str_equal(tb_new_where(run), "here");
    tb_new_styled(run, TB_COLOR_STYLE_SUCCESS, "Created");
    (void)tb_command_print(run->call, " %s `%s` %s%s",
                           tb_project_plan_get(run->plan, TB_PROJECT_FIELD_TYPE),
                           tb_project_plan_get(run->plan, TB_PROJECT_FIELD_BINARY),
                           here ? "" : "in ", tb_new_where(run));
    if (reused)
    {
        (void)tb_command_print(run->call, ", in the existing %s repository.\n",
                               tb_project_plan_get(run->plan, TB_PROJECT_FIELD_VCS));
        return;
    }
    (void)tb_command_print(run->call, "\n");
}

/* Puts the project that was made on GitHub; false, with the error said, when it is not
 * there. */
static bool tb_new_publish(tb_new_run *run)
{
    char message[TB_PROJECT_PUBLISH_CAPACITY] = {0};

    (void)tb_command_flush(run->call);
    if (tb_project_plan_publish(run->plan, message, sizeof(message)) != TB_PROJECT_PUBLISH_OK)
    {
        tb_new_error(run, message);
        return false;
    }
    if (run->verbosity >= 0)
    {
        tb_new_styled(run, TB_COLOR_STYLE_SUCCESS, "Pushed");
        (void)tb_command_print(run->call, " it to %s (%s)\n", message,
                               tb_project_plan_get(run->plan, TB_PROJECT_FIELD_GITHUB));
    }
    return true;
}

static int tb_new_create(tb_new_run *run)
{
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    char why[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    char failed[TB_NEW_LINE_CAPACITY] = {0};
    /* Asked before writing: once it is written, the project is its own
     * repository, or holds one. */
    const tb_project_repository repository =
        tb_project_plan_repository(run->plan, why, sizeof(why));
    const tb_project_write_result result =
        tb_project_plan_write(run->plan, message, sizeof(message));

    if (result == TB_PROJECT_WRITE_INVALID || result == TB_PROJECT_WRITE_TAKEN)
    {
        tb_new_error(run, message);
        return TB_CLI_EXIT_USAGE;
    }
    if (result == TB_PROJECT_WRITE_FAILED)
    {
        tb_new_error(run, message);
        return TB_NEW_FAILED;
    }
    if (run->verbosity >= 0)
    {
        tb_new_say_created(run, repository == TB_PROJECT_REPOSITORY_REUSED);
        if (!tb_new_writes(run, "LICENSE"))
        {
            tb_new_warning(run, "badger does not have the text of this license: add a LICENSE "
                                "file, which `badger package` ships");
        }
    }
    if (result == TB_PROJECT_WRITE_UNVERSIONED)
    {
        (void)tb_fmt_buffer(failed, sizeof(failed),
                            "%s\n  The project was made without a repository; run `%s init` "
                            "in it to make one.",
                            message, tb_project_plan_get(run->plan, TB_PROJECT_FIELD_VCS));
        tb_new_warning(run, failed);
    }
    tb_new_say_repository(run, repository, why);
    /* Without a repository there is nothing to push, which the warning says. */
    const bool published =
        !tb_new_on_github(run) || (result == TB_PROJECT_WRITE_OK && tb_new_publish(run));
    if (run->verbosity >= 0 && run->interactive)
    {
        tb_new_next_steps(run);
    }
    return published ? EXIT_SUCCESS : TB_NEW_FAILED;
}

/* Without a person to ask: every value from its flag or its default, each
 * checked, and the destination. */
static int tb_new_without_questions(tb_new_run *run, bool dry_run)
{
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};
    char line[TB_NEW_LINE_CAPACITY] = {0};

    for (size_t index = 0; index < TB_PROJECT_FIELD_COUNT; index++)
    {
        const tb_project_field field = (tb_project_field)index;
        if (!tb_project_plan_check(run->plan, field, message, sizeof(message)))
        {
            (void)tb_fmt_buffer(line, sizeof(line), "%s %s", tb_project_field_flag(field), message);
            tb_new_error(run, line);
            return TB_CLI_EXIT_USAGE;
        }
    }
    if (!tb_project_plan_check_destination(run->plan, message, sizeof(message)))
    {
        tb_new_error(run, message);
        return TB_CLI_EXIT_USAGE;
    }
    if (dry_run)
    {
        tb_new_dry_run(run);
        return EXIT_SUCCESS;
    }
    return tb_new_create(run);
}

static int tb_new_cancelled(tb_new_run *run)
{
    (void)tb_command_print(run->call, "\nCancelled. Nothing was created.\n");
    return TB_NEW_FAILED;
}

/* With a person to ask: each mandatory field not given, then the summary,
 * until it is accepted or cancelled. */
static int tb_new_with_questions(tb_new_run *run, bool dry_run)
{
    char answer[TB_NEW_LINE_CAPACITY] = {0};
    char message[TB_PROJECT_MESSAGE_CAPACITY] = {0};

    (void)tb_command_print(run->call, "\nLet's create a badger project.\n");
    for (size_t index = 0; index < TB_PROJECT_FIELD_COUNT; index++)
    {
        const tb_project_field field = (tb_project_field)index;
        if (tb_project_field_asked(field) && !tb_project_plan_given(run->plan, field) &&
            !tb_new_ask(run, field))
        {
            return tb_new_cancelled(run);
        }
    }
    for (;;)
    {
        tb_new_summary(run);
        for (size_t index = 0; index < TB_PROJECT_FIELD_COUNT; index++)
        {
            if (!tb_project_plan_check(run->plan, (tb_project_field)index, message,
                                       sizeof(message)))
            {
                char reason[TB_NEW_LINE_CAPACITY] = {0};
                (void)tb_fmt_buffer(reason, sizeof(reason), "%s %s",
                                    tb_project_field_flag((tb_project_field)index), message);
                tb_new_refused(run, reason);
            }
        }
        if (!tb_project_plan_check_destination(run->plan, message, sizeof(message)))
        {
            tb_new_refused(run, message);
        }
        if (dry_run)
        {
            tb_new_dry_run(run);
            return EXIT_SUCCESS;
        }
        (void)tb_command_print(run->call, "  Create this project?\n"
                                          "    Accept    Revise    Cancel\n"
                                          "  \xe2\x80\xba ");
        if (!tb_new_read(run, answer, sizeof(answer)))
        {
            return tb_new_cancelled(run);
        }
        if (answer[0] == '\0' || tb_new_same(answer, "y") || tb_new_same(answer, "yes") ||
            tb_new_same(answer, "accept") || tb_new_same(answer, "create"))
        {
            (void)tb_command_print(run->call, "\n");
            return tb_new_create(run);
        }
        if (tb_new_same(answer, "n") || tb_new_same(answer, "no") || tb_new_same(answer, "cancel"))
        {
            return tb_new_cancelled(run);
        }
        if ((tb_new_same(answer, "revise") || tb_new_same(answer, "edit") ||
             tb_new_same(answer, "change") || tb_new_same(answer, "change one")) &&
            !tb_new_edit(run))
        {
            return tb_new_cancelled(run);
        }
        else if (!tb_new_same(answer, "revise") && !tb_new_same(answer, "edit") &&
                 !tb_new_same(answer, "change") && !tb_new_same(answer, "change one"))
        {
            tb_new_refused(run, "Say Accept, Revise, or Cancel.");
        }
    }
}

/* How much to say, and whether in color: the command's own flags over
 * badger's. */
static void tb_new_style(tb_new_run *run, const tb_new_flags *flags)
{
    tb_command_style style = *run->call->style;
    tb_command_call call = *run->call;

    run->verbosity = style.verbosity;
    if (flags->quiet)
    {
        run->verbosity = -1;
    }
    else if (flags->verbose)
    {
        run->verbosity = 1;
    }
    if (flags->color_given)
    {
        /* It is badger's own --color given after the command, as Cargo
         * takes it: it holds for the whole process (decision 0019). */
        style.color = (tb_color_when)flags->color;
        tb_color_set_when(style.color);
    }
    call.style = &style;
    run->color_output = tb_command_colors(&call, TB_PROCESS_OUTPUT);
    run->color_error = tb_command_colors(&call, TB_PROCESS_ERROR);
}

/* The current year, for the copyright line. */
static int tb_new_year(void)
{
    int64_t days = tb_platform_utc_nanoseconds() / TB_NEW_NANOSECONDS_A_DAY;
    int year = TB_NEW_FIRST_YEAR;

    for (;;)
    {
        const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
        const int64_t length = leap ? 366 : 365;
        if (days < length)
        {
            return year;
        }
        days -= length;
        year++;
    }
}

int tb_host_command_new(const tb_command_call *call)
{
    tb_new_flags flags = TB_ZERO;
    const tb_cli_option options[] = {
        {.long_name = "name",
         .name = "TEXT",
         .help = "The display name, from which the others are derived. Default: My App, My "
                 "Game, My Tool or My Library, or the name of --directory.",
         .text = &flags.values[TB_PROJECT_FIELD_NAME]},
        {.long_name = "type",
         .name = "TYPE",
         .help = "The kind of project: app, a desktop application; game, a game or a multi-media "
                 "application; tool, a command-line program; or library, a shared library (plugin "
                 "comes later). Default: app.",
         .text = &flags.values[TB_PROJECT_FIELD_TYPE]},
        {.long_name = "language",
         .name = "LANGUAGE",
         .help = "What it is written in: c or cpp, or ruby for a tool. Default: c.",
         .text = &flags.values[TB_PROJECT_FIELD_LANGUAGE]},
        {.long_name = "version",
         .name = "SEMVER",
         .help = "The starting version, MAJOR.MINOR.PATCH. Default: 0.1.0.",
         .text = &flags.values[TB_PROJECT_FIELD_VERSION]},
        {.long_name = "description",
         .name = "TEXT",
         .help = "One line about it.",
         .text = &flags.values[TB_PROJECT_FIELD_DESCRIPTION]},
        {.long_name = "publisher",
         .name = "TEXT",
         .help = "The person or organization that publishes it. Default: git's user.name.",
         .text = &flags.values[TB_PROJECT_FIELD_PUBLISHER]},
        {.long_name = "license",
         .name = "SPDX",
         .help = "An SPDX license identifier, or proprietary. Default: MIT.",
         .text = &flags.values[TB_PROJECT_FIELD_LICENSE]},
        {.long_name = "binary",
         .name = "NAME",
         .help = "The program's file name, when it should differ from what --name gives.",
         .text = &flags.values[TB_PROJECT_FIELD_BINARY]},
        {.long_name = "copyright",
         .name = "TEXT",
         .help = "The copyright line. Default: Copyright <year> <publisher>.",
         .text = &flags.values[TB_PROJECT_FIELD_COPYRIGHT]},
        {.long_name = "id",
         .name = "REVERSE-DNS",
         .help = "The identifier of platform metadata and signatures. Default: "
                 "io.github.<handle>.<binary>.",
         .text = &flags.values[TB_PROJECT_FIELD_ID]},
        {.long_name = "module",
         .name = "PATH",
         .help = "The module path, for sharing and fetching. Default: "
                 "github.com/<handle>/<binary>.",
         .text = &flags.values[TB_PROJECT_FIELD_MODULE]},
        {.long_name = "directory",
         .name = "PATH",
         .help = "Where to create it; it must not exist, or must be empty. Default: ./<binary>.",
         .text = &flags.values[TB_PROJECT_FIELD_DIRECTORY]},
        {.long_name = "vcs",
         .name = "NAME",
         .help = "Version control: git or none. Default: git; none, with one line saying so, "
                 "inside an existing repository; and none, with a warning, when git is not "
                 "found. --vcs git without git is an error, and nothing is made.",
         .text = &flags.values[TB_PROJECT_FIELD_VCS]},
        {.long_name = "github",
         .name = "WHO",
         .help = "Put it on GitHub, for the people you let in (private) or for everyone "
                 "(public): commit it, make the repository that --module names, and push. "
                 "Alone it means private. It runs gh, GitHub's command line, as you are "
                 "signed in to it. Default: it stays on this computer.",
         .text = &flags.values[TB_PROJECT_FIELD_GITHUB],
         .alone = "private"},
        {.long_name = "ci",
         .name = "SERVICE",
         .help = "Write a workflow that builds, tests and packages it on Windows, macOS and "
                 "Linux after each push: github, for GitHub Actions. Default: none.",
         .text = &flags.values[TB_PROJECT_FIELD_CI]},
        {.long_name = "engine",
         .name = "ENGINE",
         .help = "The badger library it is built with, which the first build fetches: latest, "
                 "the newest release then, or one release, such as 0.14.0. badger upgrade "
                 "moves the project to another. Default: latest.",
         .text = &flags.values[TB_PROJECT_FIELD_ENGINE]},
        {.long_name = "yes", .help = "Accept every default; ask nothing.", .flag = &flags.yes},
        {.long_name = "dry-run",
         .help = "Show what would be created, and create nothing.",
         .flag = &flags.dry_run},
        {.long_name = "no-scaffold",
         .help = "Leave out the example code and its tests, which show how a project is "
                 "written. What is left still builds, and in C has one test.",
         .flag = &flags.no_scaffold},
        {.long_name = "quiet", .help = "Say nothing once it is made.", .flag = &flags.quiet},
        {.long_name = "verbose", .help = "Say more.", .flag = &flags.verbose},
        {.long_name = "color",
         .name = "WHEN",
         .help = "Color the output: auto, always or never; as badger's own --color.",
         .choice = &flags.color,
         .choices = tb_new_color_choices,
         .choice_count = TB_CLI_COUNT_OF(tb_new_color_choices),
         .given = &flags.color_given},
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Create a project: a desktop application, a game, a command-line tool or a shared "
            "library, in C unless "
            "--language says "
            "otherwise, that builds and passes its tests as it is. It has a manifest, a README, "
            "a repository and, unless --no-scaffold, example code to replace. Every value is a "
            "named flag. What is not given is asked "
            "for when a person is at the terminal, each with a default that Enter accepts, then "
            "shown in a summary that can be edited; nothing is written until it is accepted. "
            "With --yes, or with no terminal, nothing is asked.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger new\n"
                  "  badger new --name \"Weather Report\"\n"
                  "  badger new --name \"Weather Report\" --type tool --yes\n"
                  "  badger new --name \"Star Kit\" --type library\n"
                  "  badger new --language cpp\n"
                  "  badger new --type tool --language ruby\n"
                  "  badger new --name \"Star Road\" --github --ci github\n"
                  "  badger init --directory .\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char working_directory[TB_NEW_LINE_CAPACITY] = {0};
    tb_new_run run = {.call = call};
    int status = EXIT_SUCCESS;

    run.color_output = tb_command_colors(call, TB_PROCESS_OUTPUT);
    run.color_error = tb_command_colors(call, TB_PROCESS_ERROR);

    /* The parse first: help, wherever it is given, is all that is done. */
    const tb_cli_result parsed = tb_cli_parse(&command, call->count, call->arguments, &outcome);
    if (parsed == TB_CLI_HELP || parsed == TB_CLI_VERSION)
    {
        return tb_command_finish(call, &outcome);
    }
    const char *const repeated = tb_new_repeated(call);
    if (repeated != NULL)
    {
        char line[TB_NEW_LINE_CAPACITY] = {0};
        (void)tb_fmt_buffer(line, sizeof(line),
                            "%.*s is given more than once; give each flag once.",
                            (int)tb_new_flag_length(repeated), repeated);
        tb_new_error(&run, line);
        return TB_CLI_EXIT_USAGE;
    }
    if (parsed != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    tb_new_style(&run, &flags);
    const size_t length =
        tb_process_current_directory(working_directory, sizeof(working_directory));
    if (length == 0 || length >= sizeof(working_directory))
    {
        tb_new_error(&run, "the current directory could not be read.");
        return TB_NEW_FAILED;
    }
    tb_vcs_registry *const vcs = call->context != NULL ? NULL : tb_vcs_registry_create();
    const tb_project_plan_options plan_options = {
        .working_directory = working_directory,
        .vcs = vcs != NULL ? vcs : (const tb_vcs_registry *)call->context,
        .year = tb_new_year()};
    run.plan = tb_project_plan_create(&plan_options);
    run.interactive = call->io->interactive && !flags.yes;
    tb_project_plan_set_examples(run.plan, !flags.no_scaffold);
    if (!tb_new_apply_flags(&run, &flags))
    {
        status = TB_CLI_EXIT_USAGE;
    }
    else if (run.interactive)
    {
        status = tb_new_with_questions(&run, flags.dry_run);
    }
    else
    {
        status = tb_new_without_questions(&run, flags.dry_run);
    }
    tb_project_plan_destroy(run.plan);
    tb_vcs_registry_destroy(vcs);
    return status;
}
