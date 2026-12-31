/* Progress lines. A drawing is built whole in a buffer and given to the
 * sink in one call, so that a terminal never shows half of one. Every
 * amount is worked out in integers: the text is the same on every platform. */
#include "badger/progress.h"

#include "badger/assert.h"
#include "badger/platform.h"
#include "badger/str.h"

#include <string.h>

/* What ends a drawing on a terminal: erase from the cursor to the end of
 * the line, so that a shorter line leaves nothing of a longer one. */
#define TB_PROGRESS_ERASE "\x1b[K"

/* The cells of a bar, at the most and at the least: narrower than the
 * least, the bar is left out. */
#define TB_PROGRESS_BAR_MOST 30u
#define TB_PROGRESS_BAR_LEAST 5u

/* Room for an amount, a rate, a time, or everything after the bar. */
#define TB_PROGRESS_PART_CAPACITY 32
#define TB_PROGRESS_TAIL_CAPACITY 128

#define TB_PROGRESS_NANOSECONDS_PER_SECOND ((uint64_t)1000000000)
#define TB_PROGRESS_NANOSECONDS_PER_MILLISECOND ((uint64_t)1000000)
#define TB_PROGRESS_MILLISECONDS_PER_SECOND ((uint64_t)1000)
#define TB_PROGRESS_SECONDS_PER_MINUTE ((uint64_t)60)
#define TB_PROGRESS_SECONDS_PER_HOUR ((uint64_t)3600)

static uint64_t tb_progress_now(const tb_progress *progress)
{
    if (progress->options.clock != NULL)
    {
        return progress->options.clock(progress->options.clock_context);
    }
    return tb_platform_clock_nanoseconds();
}

/* An amount as text: a plain count, or bytes in the largest binary unit
 * that leaves at least one, with one digit after the point. */
static void tb_progress_format_amount(char *text, size_t capacity, uint64_t amount, bool bytes)
{
    static const char *const units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};
    const unsigned bits_per_unit = 10u;
    unsigned unit = 0;

    if (!bytes)
    {
        (void)tb_fmt_buffer(text, capacity, "%llu", (unsigned long long)amount);
        return;
    }
    while (unit + 1 < sizeof(units) / sizeof(units[0]) &&
           (amount >> (bits_per_unit * (unit + 1))) != 0)
    {
        unit += 1;
    }
    if (unit == 0)
    {
        (void)tb_fmt_buffer(text, capacity, "%llu B", (unsigned long long)amount);
        return;
    }
    const unsigned shift = bits_per_unit * unit;
    const uint64_t whole = amount >> shift;
    /* The ten bits below the unit, as tenths, rounded down. */
    const uint64_t below = (amount >> (shift - bits_per_unit)) & 1023u;
    const uint64_t tenths = below * 10u / 1024u;
    (void)tb_fmt_buffer(text, capacity, "%llu.%llu %s", (unsigned long long)whole,
                        (unsigned long long)tenths, units[unit]);
}

/* A length of time as "M:SS", or "H:MM:SS" from an hour up. */
static void tb_progress_format_time(char *text, size_t capacity, uint64_t seconds)
{
    const uint64_t hours = seconds / TB_PROGRESS_SECONDS_PER_HOUR;
    const uint64_t minutes =
        (seconds % TB_PROGRESS_SECONDS_PER_HOUR) / TB_PROGRESS_SECONDS_PER_MINUTE;
    const uint64_t rest = seconds % TB_PROGRESS_SECONDS_PER_MINUTE;
    if (hours > 0)
    {
        (void)tb_fmt_buffer(text, capacity, "%llu:%02llu:%02llu", (unsigned long long)hours,
                            (unsigned long long)minutes, (unsigned long long)rest);
        return;
    }
    (void)tb_fmt_buffer(text, capacity, "%llu:%02llu", (unsigned long long)minutes,
                        (unsigned long long)rest);
}

/* How much is done each second, from the start until now; 0 before a
 * millisecond has passed. */
static uint64_t tb_progress_rate(uint64_t done, uint64_t elapsed_nanoseconds)
{
    const uint64_t milliseconds = elapsed_nanoseconds / TB_PROGRESS_NANOSECONDS_PER_MILLISECOND;
    if (milliseconds == 0)
    {
        return 0;
    }
    if (done > UINT64_MAX / TB_PROGRESS_MILLISECONDS_PER_SECOND)
    {
        return done / milliseconds * TB_PROGRESS_MILLISECONDS_PER_SECOND;
    }
    return done * TB_PROGRESS_MILLISECONDS_PER_SECOND / milliseconds;
}

/* The hundredths of `total` that `done` is, from 0 to 100. */
static unsigned tb_progress_percent(uint64_t done, uint64_t total)
{
    const uint64_t hundred = 100;
    if (done >= total)
    {
        return (unsigned)hundred;
    }
    if (done > UINT64_MAX / hundred)
    {
        return (unsigned)(done / (total / hundred));
    }
    return (unsigned)(done * hundred / total);
}

/* What follows the label and the bar: the percentage, the amounts, the
 * rate, and the time left, each where it is known. Returns its length. */
static size_t tb_progress_format_tail(const tb_progress *progress, uint64_t now, char *tail,
                                      size_t capacity)
{
    const tb_progress_options *options = &progress->options;
    const uint64_t done =
        options->total != 0 && progress->done > options->total ? options->total : progress->done;
    const uint64_t rate = tb_progress_rate(done, now - progress->started);
    char amount[TB_PROGRESS_PART_CAPACITY] = {0};
    char total[TB_PROGRESS_PART_CAPACITY] = {0};
    char speed[TB_PROGRESS_PART_CAPACITY] = {0};
    char left[TB_PROGRESS_PART_CAPACITY] = {0};
    size_t length = 0;

    tb_progress_format_amount(amount, sizeof(amount), done, options->bytes);
    if (options->total != 0)
    {
        tb_progress_format_amount(total, sizeof(total), options->total, options->bytes);
        length = tb_fmt_buffer(tail, capacity, "%3u%% %s/%s",
                               tb_progress_percent(done, options->total), amount, total);
    }
    else
    {
        length = tb_fmt_buffer(tail, capacity, "%s", amount);
    }
    if (rate != 0 && length < capacity)
    {
        tb_progress_format_amount(speed, sizeof(speed), rate, options->bytes);
        length += tb_fmt_buffer(tail + length, capacity - length, " %s/s", speed);
    }
    if (rate != 0 && options->total != 0 && length < capacity)
    {
        tb_progress_format_time(left, sizeof(left), (options->total - done) / rate);
        length += tb_fmt_buffer(tail + length, capacity - length, " %s", left);
    }
    return length < capacity ? length : capacity - 1;
}

/* The bytes of `text` that fit in `room`, ending between two characters of
 * UTF-8. */
static size_t tb_progress_fit(const char *text, size_t length, size_t room)
{
    if (length <= room)
    {
        return length;
    }
    size_t end = room;
    while (end > 0 && ((unsigned char)text[end] & 0xC0u) == 0x80u)
    {
        end -= 1;
    }
    return end;
}

typedef struct tb_progress_line
{
    char bytes[TB_PROGRESS_LINE_CAPACITY];
    size_t length;
    size_t room; /* The bytes the visible text may still take. */
} tb_progress_line;

/* Append text that takes columns, as much of it as the line has room for. */
static void tb_progress_line_add(tb_progress_line *line, const char *text, size_t length)
{
    const size_t fitted = tb_progress_fit(text, length, line->room);
    memcpy(line->bytes + line->length, text, fitted);
    line->length += fitted;
    line->room -= fitted;
}

/* Append a sequence that takes no column. The line keeps room for them. */
static void tb_progress_line_add_control(tb_progress_line *line, const char *text)
{
    const size_t length = tb_str_length(text);
    memcpy(line->bytes + line->length, text, length);
    line->length += length;
}

static void tb_progress_line_add_bar(tb_progress_line *line, size_t cells, unsigned percent)
{
    const size_t filled = cells * percent / 100u;
    tb_progress_line_add(line, "[", 1);
    for (size_t cell = 0; cell < cells; cell++)
    {
        tb_progress_line_add(line, cell < filled ? "#" : "-", 1);
    }
    tb_progress_line_add(line, "] ", 2);
}

/* The width the visible text of a drawing may take: one column less than
 * the terminal's, and never more than the buffer holds beside what frames
 * it. */
static size_t tb_progress_width(const tb_progress *progress)
{
    const size_t framing = sizeof("\r") - 1 + sizeof(TB_PROGRESS_ERASE) - 1 + sizeof("\n") - 1;
    const size_t most = TB_PROGRESS_LINE_CAPACITY - framing;
    const size_t columns = progress->options.columns;
    const size_t width = columns > 1 ? columns - 1 : 1;
    return width < most ? width : most;
}

static void tb_progress_draw(tb_progress *progress, uint64_t now)
{
    const tb_progress_options *options = &progress->options;
    const size_t label_length = options->label != NULL ? tb_str_length(options->label) : 0;
    char tail[TB_PROGRESS_TAIL_CAPACITY] = {0};
    const size_t tail_length = tb_progress_format_tail(progress, now, tail, sizeof(tail));
    tb_progress_line line = TB_ZERO;

    line.room = tb_progress_width(progress);
    if (options->mode == TB_PROGRESS_LINE)
    {
        tb_progress_line_add_control(&line, "\r");
    }
    if (label_length > 0)
    {
        tb_progress_line_add(&line, options->label, label_length);
        tb_progress_line_add(&line, options->mode == TB_PROGRESS_LINE ? " " : ": ",
                             options->mode == TB_PROGRESS_LINE ? 1 : 2);
    }
    if (options->mode == TB_PROGRESS_LINE && options->total != 0)
    {
        /* The bar takes what the rest leaves, between its bounds. */
        const size_t brackets = sizeof("[] ") - 1;
        const size_t spare =
            line.room > tail_length + brackets ? line.room - tail_length - brackets : 0;
        const size_t cells = spare > TB_PROGRESS_BAR_MOST ? TB_PROGRESS_BAR_MOST : spare;
        if (cells >= TB_PROGRESS_BAR_LEAST)
        {
            tb_progress_line_add_bar(&line, cells,
                                     tb_progress_percent(progress->done, options->total));
        }
    }
    tb_progress_line_add(&line, tail, tail_length);
    tb_progress_line_add_control(&line,
                                 options->mode == TB_PROGRESS_LINE ? TB_PROGRESS_ERASE : "\n");
    options->sink(options->sink_context, line.bytes, line.length);
    progress->drawn = true;
    progress->drawn_at = now;
}

void tb_progress_begin(tb_progress *progress, const tb_progress_options *options)
{
    TB_ASSERT(progress != NULL && options != NULL);
    TB_ASSERT_MSG(!progress->active, "the progress is not begun twice");
    TB_ASSERT_MSG(options->mode == TB_PROGRESS_SILENT || options->sink != NULL,
                  "progress that is shown has a sink");
    progress->options = *options;
    if (progress->options.interval_nanoseconds == 0)
    {
        progress->options.interval_nanoseconds = options->mode == TB_PROGRESS_PLAIN
                                                     ? TB_PROGRESS_PLAIN_INTERVAL_NANOSECONDS
                                                     : TB_PROGRESS_LINE_INTERVAL_NANOSECONDS;
    }
    if (progress->options.columns == 0)
    {
        progress->options.columns = TB_PROGRESS_DEFAULT_COLUMNS;
    }
    progress->started = tb_progress_now(progress);
    progress->drawn_at = progress->started;
    progress->done = 0;
    progress->drawn = false;
    progress->active = true;
}

static void tb_progress_write_output(void *context, const char *bytes, size_t length)
{
    (void)context;
    (void)tb_process_write(TB_PROCESS_OUTPUT, bytes, length);
}

static void tb_progress_write_error(void *context, const char *bytes, size_t length)
{
    (void)context;
    (void)tb_process_write(TB_PROCESS_ERROR, bytes, length);
}

tb_progress_mode tb_progress_begin_standard(tb_progress *progress,
                                            const tb_progress_options *options,
                                            tb_process_stream stream, tb_progress_mode otherwise)
{
    TB_ASSERT(progress != NULL && options != NULL);
    tb_progress_options chosen = *options;
    chosen.sink = stream == TB_PROCESS_ERROR ? tb_progress_write_error : tb_progress_write_output;
    chosen.sink_context = NULL;
    chosen.mode = tb_process_enable_escapes(stream) ? TB_PROGRESS_LINE : otherwise;
    tb_progress_begin(progress, &chosen);
    return chosen.mode;
}

void tb_progress_update(tb_progress *progress, uint64_t done)
{
    TB_ASSERT(progress != NULL);
    TB_ASSERT_MSG(progress->active, "the progress is begun before it is updated");
    progress->done = done;
    if (progress->options.mode == TB_PROGRESS_SILENT)
    {
        return;
    }
    const uint64_t now = tb_progress_now(progress);
    if (progress->drawn && now - progress->drawn_at < progress->options.interval_nanoseconds)
    {
        return;
    }
    tb_progress_draw(progress, now);
}

/* Take a drawn line off a terminal, leaving the cursor at its start. */
static void tb_progress_erase(tb_progress *progress)
{
    static const char erase[] = "\r" TB_PROGRESS_ERASE;
    if (progress->options.mode == TB_PROGRESS_LINE && progress->drawn)
    {
        progress->options.sink(progress->options.sink_context, erase, sizeof(erase) - 1);
    }
}

void tb_progress_finish(tb_progress *progress)
{
    TB_ASSERT(progress != NULL);
    if (!progress->active)
    {
        return;
    }
    tb_progress_erase(progress);
    if (progress->options.mode == TB_PROGRESS_PLAIN)
    {
        const tb_progress_options *options = &progress->options;
        const uint64_t seconds =
            (tb_progress_now(progress) - progress->started) / TB_PROGRESS_NANOSECONDS_PER_SECOND;
        char amount[TB_PROGRESS_PART_CAPACITY] = {0};
        char took[TB_PROGRESS_PART_CAPACITY] = {0};
        char line[TB_PROGRESS_LINE_CAPACITY] = {0};
        size_t length = 0;

        tb_progress_format_amount(amount, sizeof(amount), progress->done, options->bytes);
        tb_progress_format_time(took, sizeof(took), seconds);
        if (options->label != NULL)
        {
            length = tb_fmt_buffer(line, sizeof(line), "%.128s: %s in %s\n", options->label, amount,
                                   took);
        }
        else
        {
            length = tb_fmt_buffer(line, sizeof(line), "%s in %s\n", amount, took);
        }
        options->sink(options->sink_context, line, length);
    }
    progress->active = false;
}

void tb_progress_cancel(tb_progress *progress)
{
    TB_ASSERT(progress != NULL);
    if (!progress->active)
    {
        return;
    }
    tb_progress_erase(progress);
    progress->active = false;
}
