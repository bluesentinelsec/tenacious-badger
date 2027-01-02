/* How loud a score is at each of its times: its dynamics, its hairpins, and what a file says to a
 * player besides. */
#include "score_internal.h"

#include "badger/language.h"

/* What a percentage of loudness is of: the velocity of a usual forte, of the most that MIDI has. */
#define FORTE (90.0 / 127.0)
#define USUAL (80.0 / 127.0)
/* What a hairpin comes to where nothing says. */
#define HAIRPIN_STEP 1.25
/* How far after a hairpin's end, in quarters, what it comes to may be written. */
#define HAIRPIN_REACH 1.0
#define HAIRPINS 17

typedef struct dynamic
{
    tb_text name;
    double level;  /* From here on; 0 for no change. */
    double struck; /* Of the note it is at; 0 for the same. */
} dynamic;

static const dynamic dynamics[] = {
    {TB_TEXT_INIT("pppppp"), 0.06, 0.0}, {TB_TEXT_INIT("ppppp"), 0.07, 0.0},
    {TB_TEXT_INIT("pppp"), 0.08, 0.0},   {TB_TEXT_INIT("ppp"), 0.13, 0.0},
    {TB_TEXT_INIT("pp"), 0.26, 0.0},     {TB_TEXT_INIT("p"), 0.39, 0.0},
    {TB_TEXT_INIT("mp"), 0.50, 0.0},     {TB_TEXT_INIT("mf"), USUAL, 0.0},
    {TB_TEXT_INIT("f"), 0.76, 0.0},      {TB_TEXT_INIT("ff"), 0.88, 0.0},
    {TB_TEXT_INIT("fff"), 0.96, 0.0},    {TB_TEXT_INIT("ffff"), 1.0, 0.0},
    {TB_TEXT_INIT("fffff"), 1.0, 0.0},   {TB_TEXT_INIT("ffffff"), 1.0, 0.0},
    {TB_TEXT_INIT("n"), 0.03, 0.0},      {TB_TEXT_INIT("sf"), 0.0, 0.88},
    {TB_TEXT_INIT("sfz"), 0.0, 0.88},    {TB_TEXT_INIT("sffz"), 0.0, 0.96},
    {TB_TEXT_INIT("fz"), 0.0, 0.88},     {TB_TEXT_INIT("rf"), 0.0, 0.82},
    {TB_TEXT_INIT("rfz"), 0.0, 0.82},    {TB_TEXT_INIT("fp"), 0.39, 0.76},
    {TB_TEXT_INIT("sfp"), 0.39, 0.88},   {TB_TEXT_INIT("sfpp"), 0.26, 0.88},
    {TB_TEXT_INIT("sfzp"), 0.39, 0.88},  {TB_TEXT_INIT("pf"), 0.76, 0.39},
};

bool tb_score_read_dynamic(tb_text name, double *level, double *struck)
{
    *struck = 0.0;
    for (size_t index = 0; index < sizeof(dynamics) / sizeof(dynamics[0]); index++)
    {
        if (tb_text_equal(dynamics[index].name, name))
        {
            *struck = dynamics[index].struck;
            *level = dynamics[index].level > 0.0 ? dynamics[index].level : *level;
            return dynamics[index].level > 0.0;
        }
    }
    return false;
}

/* What is being read. */
typedef struct level_reader
{
    const tb_musicxml_mark *marks;
    size_t count;
    tb_score_loudness made;
    double level;          /* Now. */
    size_t open[HAIRPINS]; /* The levels that hairpins began, and 1, by number; 0 for none. */
} level_reader;

static double time_of(const tb_musicxml_mark *mark)
{
    return tb_fraction_to_double(mark->place.onset);
}

static void add_level(level_reader *from, double at, double level, double struck)
{
    from->made.levels[from->made.count] = TB_LITERAL(tb_score_level){
        .at = at, .end = at, .from = level, .to = level, .struck = struck};
    from->made.count++;
    from->level = level;
}

/* Whether a file says how loud to play besides what it prints there: then that is what is meant. */
static bool has_loudness_at(const level_reader *from, size_t index)
{
    const double at = time_of(&from->marks[index]);
    for (size_t other = index; other > 0 && time_of(&from->marks[other - 1]) >= at; other--)
    {
        if (from->marks[other - 1].kind == TB_MUSICXML_MARK_LOUDNESS)
        {
            return true;
        }
    }
    for (size_t other = index + 1; other < from->count && time_of(&from->marks[other]) <= at;
         other++)
    {
        if (from->marks[other].kind == TB_MUSICXML_MARK_LOUDNESS)
        {
            return true;
        }
    }
    return false;
}

static double loudness_of(const tb_musicxml_mark *mark)
{
    const double level = tb_fraction_to_double(mark->loudness) / 100.0 * FORTE;
    return level < 1.0 ? level : 1.0;
}

static void take_dynamic(level_reader *from, size_t index)
{
    const tb_musicxml_mark *const mark = &from->marks[index];
    double level = from->level;
    double struck = 0.0;
    (void)tb_score_read_dynamic(mark->text, &level, &struck);
    if (has_loudness_at(from, index))
    {
        level = from->level;
    }
    if (level != from->level || struck > 0.0)
    {
        add_level(from, time_of(mark), level, struck);
    }
}

/* What a hairpin that ends at a mark comes to: the first level written there or soon after, or a
 * step more or less. */
static double level_after(const level_reader *from, size_t index, double level, bool louder)
{
    const double end = time_of(&from->marks[index]);
    double target = level;
    size_t first = index;
    while (first > 0 && time_of(&from->marks[first - 1]) >= end)
    {
        first--;
    }
    for (size_t other = first; other < from->count; other++)
    {
        const tb_musicxml_mark *const mark = &from->marks[other];
        double struck = 0.0;
        if (time_of(mark) > end + HAIRPIN_REACH)
        {
            break;
        }
        if (mark->kind == TB_MUSICXML_MARK_LOUDNESS)
        {
            target = loudness_of(mark);
        }
        else if (mark->kind != TB_MUSICXML_MARK_DYNAMICS ||
                 !tb_score_read_dynamic(mark->text, &target, &struck))
        {
            continue;
        }
        if (louder ? target > level : target < level)
        {
            return target;
        }
        break;
    }
    target = louder ? level * HAIRPIN_STEP : level / HAIRPIN_STEP;
    return target < 1.0 ? target : 1.0;
}

static void take_hairpin(level_reader *from, size_t index)
{
    const tb_musicxml_mark *const mark = &from->marks[index];
    const uint32_t number = mark->number < HAIRPINS ? mark->number : 0;
    if (mark->end == TB_MUSICXML_END_START)
    {
        add_level(from, time_of(mark), from->level, 0.0);
        /* Which way it goes is kept where it will come to. */
        from->made.levels[from->made.count - 1].to =
            tb_text_equal(mark->text, TB_TEXT("crescendo")) ? 1.0 : 0.0;
        from->open[number] = from->made.count;
        return;
    }
    if (mark->end != TB_MUSICXML_END_STOP || from->open[number] == 0)
    {
        return;
    }
    tb_score_level *const began = &from->made.levels[from->open[number] - 1];
    const bool is_last = from->open[number] == from->made.count;
    began->to = level_after(from, index, began->from, began->to > 0.0);
    began->end = time_of(mark);
    from->open[number] = 0;
    /* One that something else was written within has said all it had to. */
    if (is_last)
    {
        add_level(from, began->end, began->to, 0.0);
    }
}

tb_score_loudness tb_score_read_loudness(const tb_musicxml_score *score, size_t part,
                                         tb_arena *arena)
{
    level_reader from = TB_ZERO;
    from.marks = tb_musicxml_marks(score, part, &from.count);
    from.level = USUAL;
    from.made.levels = (tb_score_level *)tb_arena_calloc(
        arena, from.count + 1, sizeof(tb_score_level), TB_ALIGN_OF(tb_score_level));
    add_level(&from, 0.0, USUAL, 0.0);
    for (size_t index = 0; index < from.count; index++)
    {
        const tb_musicxml_mark *const mark = &from.marks[index];
        if (mark->kind == TB_MUSICXML_MARK_LOUDNESS)
        {
            add_level(&from, time_of(mark), loudness_of(mark), 0.0);
        }
        else if (mark->kind == TB_MUSICXML_MARK_DYNAMICS)
        {
            take_dynamic(&from, index);
        }
        else if (mark->kind == TB_MUSICXML_MARK_WEDGE)
        {
            take_hairpin(&from, index);
        }
    }
    /* A hairpin that never ends says nothing. */
    for (size_t number = 0; number < HAIRPINS; number++)
    {
        if (from.open[number] > 0)
        {
            tb_score_level *const level = &from.made.levels[from.open[number] - 1];
            level->to = level->from;
        }
    }
    return from.made;
}

double tb_score_velocity_at(const tb_score_loudness *loudness, double time)
{
    size_t low = 0;
    size_t high = loudness->count;
    double struck = 0.0;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (loudness->levels[middle].at <= time)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    /* The first is at the beginning of time. */
    const tb_score_level *const level = &loudness->levels[low > 0 ? low - 1 : 0];
    for (size_t index = low; index > 0 && loudness->levels[index - 1].at >= time; index--)
    {
        struck = struck > 0.0 ? struck : loudness->levels[index - 1].struck;
    }
    if (struck > 0.0)
    {
        return struck;
    }
    if (time >= level->end || level->end <= level->at)
    {
        return level->to;
    }
    return level->from + (level->to - level->from) * (time - level->at) / (level->end - level->at);
}
