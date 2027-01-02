/* The order a score is played in. The marks of form cut the score into
 * stretches. Each repeat becomes a section with the times it is played, each
 * jump learns where it goes, and a walk from cut to cut then finds what is
 * played. It is walked twice: to count the passages, and to keep them. */
#include "musicxml_internal.h"

#include "badger/allocator.h"
#include "badger/assert.h"

#include <string.h>

#define TB_MX_NOWHERE SIZE_MAX

/* The most marks of form that differ: each jump is held against each sign. */
#define TB_MX_MOST_STEPS ((size_t)16384)

/* A mark of form, on its cut. */
typedef struct tb_mx_step
{
    tb_musicxml_mark mark;
    size_t cut;
    size_t section;  /* Of a repeat's end: what it repeats. */
    size_t target;   /* Of a jump: the cut it goes to. */
    uint32_t visits; /* Of a jump: how often it has been come to. */
    bool is_taken;   /* Of a jump: it has been. */
} tb_mx_step;

/* A place in the score where the order may change. */
typedef struct tb_mx_cut
{
    tb_fraction time;
    size_t first_step; /* Its steps are together, in the order of tb_mx_rank(). */
    size_t step_count;
    size_t section; /* The first section that begins here; the rest follow by `next`. */
    size_t ending;  /* The ending that begins here. */
    uint32_t plays; /* How often the music from here to the next cut has been played. */
} tb_mx_cut;

/* Music that is played more than once. */
typedef struct tb_mx_section
{
    size_t start; /* Cuts. */
    size_t end;
    size_t next;      /* The next that begins at the same cut. */
    uint32_t passes;  /* How often it is played. */
    uint32_t pass;    /* Which time it is being played. */
    uint32_t endings; /* How many it has, */
    uint32_t highest; /* and the last time that one is for. */
    bool is_turned;   /* A repeat goes back to its start. */
    bool after_jump;  /* It is repeated after a da capo too. */
    bool is_started;  /* It has been played, if only in part. */
    bool is_seen;     /* It had been when the music last went back. */
} tb_mx_section;

typedef struct tb_mx_ending
{
    const tb_musicxml_mark *mark;
    size_t start;
    size_t end;
    size_t section;
    uint32_t position; /* In its section, from 1. */
} tb_mx_ending;

/* All that is worked with. Each array has room for as many as there are marks, and two cuts more.
 */
typedef struct tb_mx_plan
{
    const tb_xml_document *document;
    tb_musicxml_error *error;
    size_t room;
    tb_mx_step *steps;
    size_t step_count;
    tb_mx_cut *cuts;
    size_t cut_count;
    tb_mx_section *sections;
    size_t section_count;
    tb_mx_ending *endings;
    size_t ending_count;
    size_t *starts; /* The cuts of the repeat starts that no repeat has taken yet. */
    size_t start_count;
    size_t after;  /* The cut after the last repeat or ending: where one without a start begins. */
    size_t group;  /* The section that the last ending is of. */
    size_t joined; /* The cut where that section ended, as far as it is known. */
    bool has_gone_back; /* A da capo or a dal segno has been taken. */
} tb_mx_plan;

/* What a walk has found. */
typedef struct tb_mx_walk
{
    tb_musicxml_passage *passages; /* NULL while they are counted. */
    size_t count;
    size_t last;        /* The cut that the last passage reaches. */
    uint32_t last_time; /* Which time that passage is. */
    size_t stretches;
    tb_fraction played;
} tb_mx_walk;

static tb_musicxml_result tb_mx_fail_step(const tb_mx_plan *plan, const tb_musicxml_mark *mark,
                                          const char *reason)
{
    return tb_mx_fail_at(plan->error, plan->document, TB_MUSICXML_INVALID, TB_MUSICXML_FAULT_REPEAT,
                         mark->place.node, reason);
}

/* -------------------------------------------------------------------------
 * Steps and cuts.
 * ------------------------------------------------------------------------- */

/* The order of marks at one time: what ends there, what leaves, and what begins. */
static int tb_mx_rank(tb_musicxml_mark_kind kind)
{
    static const tb_musicxml_mark_kind kinds[] = {
        TB_MUSICXML_MARK_ENDING_END,  TB_MUSICXML_MARK_REPEAT_END, TB_MUSICXML_MARK_TO_CODA,
        TB_MUSICXML_MARK_FINE,        TB_MUSICXML_MARK_DAL_SEGNO,  TB_MUSICXML_MARK_DA_CAPO,
        TB_MUSICXML_MARK_SEGNO,       TB_MUSICXML_MARK_CODA,       TB_MUSICXML_MARK_ENDING_START,
        TB_MUSICXML_MARK_REPEAT_START};
    for (size_t rank = 0; rank < sizeof(kinds) / sizeof(kinds[0]); rank++)
    {
        if (kinds[rank] == kind)
        {
            return (int)rank;
        }
    }
    return -1;
}

static int tb_mx_compare_steps(const void *left, const void *right, void *context)
{
    const tb_musicxml_mark *const one = &((const tb_mx_step *)left)->mark;
    const tb_musicxml_mark *const other = &((const tb_mx_step *)right)->mark;
    int order = tb_fraction_compare(one->place.onset, other->place.onset);
    (void)context;
    if (order == 0)
    {
        order = tb_mx_rank(one->kind) - tb_mx_rank(other->kind);
    }
    if (order == 0)
    {
        order = tb_text_compare(one->text, other->text);
    }
    if (order == 0)
    {
        order = tb_text_compare(one->times, other->times);
    }
    return order != 0 ? order
                      : (int)(one->place.node > other->place.node) -
                            (int)(one->place.node < other->place.node);
}

/* Whether two marks that follow each other say one thing, as those of two parts do. */
static bool tb_mx_is_same_step(const tb_musicxml_mark *one, const tb_musicxml_mark *other)
{
    const bool is_barline =
        one->kind == TB_MUSICXML_MARK_REPEAT_START || one->kind == TB_MUSICXML_MARK_REPEAT_END ||
        one->kind == TB_MUSICXML_MARK_ENDING_START || one->kind == TB_MUSICXML_MARK_ENDING_END;
    return one->kind == other->kind &&
           tb_fraction_compare(one->place.onset, other->place.onset) == 0 &&
           (is_barline ||
            (tb_text_equal(one->text, other->text) && tb_text_equal(one->times, other->times)));
}

static bool tb_mx_is_form(const tb_musicxml_mark *mark)
{
    return tb_mx_rank(mark->kind) >= 0;
}

/* Gather the marks of form of every part, each once, within the score's time. */
static void tb_mx_gather_steps(tb_mx_plan *plan, const tb_musicxml_score *score, tb_fraction end)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    size_t kept = 0;
    for (size_t part = 0; part < score->part_count; part++)
    {
        const tb_musicxml_mark *const marks =
            (const tb_musicxml_mark *)score->parts[part].marks.items;
        for (size_t index = 0; index < score->parts[part].marks.count; index++)
        {
            if (tb_mx_is_form(&marks[index]))
            {
                tb_musicxml_mark *const mark = &plan->steps[plan->step_count].mark;
                *mark = marks[index];
                plan->step_count++;
                if (tb_fraction_compare(mark->place.onset, zero) < 0)
                {
                    mark->place.onset = zero;
                }
                else if (tb_fraction_compare(mark->place.onset, end) > 0)
                {
                    mark->place.onset = end;
                }
            }
        }
    }
    if (plan->step_count > 1)
    {
        tb_sort(plan->steps, plan->step_count, sizeof(*plan->steps), tb_mx_compare_steps, NULL);
    }
    for (size_t index = 0; index < plan->step_count; index++)
    {
        const tb_musicxml_mark *const mark = &plan->steps[index].mark;
        tb_musicxml_mark *const before = kept > 0 ? &plan->steps[kept - 1].mark : NULL;
        if (before == NULL || !tb_mx_is_same_step(before, mark))
        {
            plan->steps[kept] = plan->steps[index];
            kept++;
            continue;
        }
        before->count = mark->count > before->count ? mark->count : before->count;
        before->after_jump = before->after_jump || mark->after_jump;
    }
    plan->step_count = kept;
}

static void tb_mx_add_cut(tb_mx_plan *plan, tb_fraction time)
{
    tb_mx_cut *const cut = &plan->cuts[plan->cut_count];
    cut->time = time;
    cut->section = TB_MX_NOWHERE;
    cut->ending = TB_MX_NOWHERE;
    plan->cut_count++;
}

static void tb_mx_make_cuts(tb_mx_plan *plan, tb_fraction end)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    tb_mx_add_cut(plan, zero);
    for (size_t index = 0; index < plan->step_count; index++)
    {
        tb_mx_step *const step = &plan->steps[index];
        tb_mx_cut *cut = &plan->cuts[plan->cut_count - 1];
        if (tb_fraction_compare(cut->time, step->mark.place.onset) != 0)
        {
            tb_mx_add_cut(plan, step->mark.place.onset);
            cut = &plan->cuts[plan->cut_count - 1];
        }
        if (cut->step_count == 0)
        {
            cut->first_step = index;
        }
        cut->step_count++;
        step->cut = plan->cut_count - 1;
        step->section = TB_MX_NOWHERE;
        step->target = TB_MX_NOWHERE;
    }
    if (tb_fraction_compare(plan->cuts[plan->cut_count - 1].time, end) != 0)
    {
        tb_mx_add_cut(plan, end);
    }
}

/* -------------------------------------------------------------------------
 * Sections and endings.
 * ------------------------------------------------------------------------- */

/* Begin a section at the last repeat start that is free, or where the last one ended. */
static size_t tb_mx_add_section(tb_mx_plan *plan, size_t end)
{
    const size_t added = plan->section_count;
    tb_mx_section *const section = &plan->sections[added];
    section->start = plan->after;
    if (plan->start_count > 0)
    {
        plan->start_count--;
        section->start = plan->starts[plan->start_count];
    }
    section->end = end;
    section->next = plan->cuts[section->start].section;
    plan->cuts[section->start].section = added;
    plan->section_count++;
    return added;
}

/* The last time that an ending is for; 0 when its number is not known. */
static uint32_t tb_mx_last_time(tb_text times)
{
    uint64_t last = 0;
    uint64_t number = 0;
    for (size_t index = 0; index < times.length; index++)
    {
        const char byte = times.bytes[index];
        if (byte >= '0' && byte <= '9')
        {
            number = number > UINT32_MAX ? number : number * 10 + (uint64_t)(byte - '0');
            last = number > last ? number : last;
        }
        else
        {
            number = 0;
        }
    }
    return last > UINT32_MAX ? UINT32_MAX : (uint32_t)last;
}

static tb_musicxml_result tb_mx_begin_ending(tb_mx_plan *plan, const tb_mx_step *step)
{
    const tb_musicxml_mark *const mark = &step->mark;
    const tb_mx_ending *const before =
        plan->ending_count > 0 ? &plan->endings[plan->ending_count - 1] : NULL;
    tb_mx_ending *const ending = &plan->endings[plan->ending_count];
    tb_mx_section *section = NULL;
    uint32_t last = tb_mx_last_time(mark->times);
    /* Room was made for as many as there are marks. */
    TB_ASSERT(plan->endings != NULL && plan->ending_count < plan->room);
    if (before != NULL && before->end == TB_MX_NOWHERE)
    {
        return tb_mx_fail_step(plan, mark, "the ending begins before the last one has ended");
    }
    /* One for the first time is never of the section before it. */
    if (plan->group == TB_MX_NOWHERE || plan->joined != step->cut ||
        (mark->times.length > 0 && tb_musicxml_is_for(mark->times, 1)))
    {
        plan->group = tb_mx_add_section(plan, step->cut);
    }
    section = &plan->sections[plan->group];
    section->endings++;
    last = last == 0 ? section->endings : last;
    section->highest = last > section->highest ? last : section->highest;
    ending->mark = mark;
    ending->start = step->cut;
    ending->end = TB_MX_NOWHERE;
    ending->section = plan->group;
    ending->position = section->endings;
    plan->cuts[step->cut].ending = plan->ending_count;
    plan->ending_count++;
    return TB_MUSICXML_OK;
}

static tb_musicxml_result tb_mx_end_ending(tb_mx_plan *plan, const tb_mx_step *step)
{
    tb_mx_ending *const ending =
        plan->ending_count > 0 ? &plan->endings[plan->ending_count - 1] : NULL;
    if (ending == NULL || ending->end != TB_MX_NOWHERE)
    {
        return tb_mx_fail_step(plan, &step->mark, "the ending ends, and has not begun");
    }
    ending->end = step->cut;
    plan->sections[ending->section].end = step->cut;
    plan->joined = step->cut;
    plan->after = step->cut;
    return TB_MUSICXML_OK;
}

static void tb_mx_end_repeat(tb_mx_plan *plan, tb_mx_step *step)
{
    const tb_mx_ending *const ending =
        plan->ending_count > 0 ? &plan->endings[plan->ending_count - 1] : NULL;
    tb_mx_section *section = NULL;
    if (ending != NULL && ending->end == step->cut)
    {
        step->section = ending->section;
    }
    else if (plan->start_count == 0 && plan->group != TB_MX_NOWHERE &&
             !plan->sections[plan->group].is_turned && ending != NULL &&
             ending->end != TB_MX_NOWHERE)
    {
        /* The music goes on between the ending and the repeat that it is of. */
        step->section = plan->group;
        plan->joined = step->cut;
    }
    else if (plan->start_count > 0 || plan->after < step->cut)
    {
        step->section = tb_mx_add_section(plan, step->cut);
    }
    else
    {
        /* There is no music to repeat. */
        return;
    }
    section = &plan->sections[step->section];
    if (ending == NULL || ending->end != step->cut)
    {
        section->passes = step->mark.count > section->passes ? step->mark.count : section->passes;
    }
    section->end = step->cut;
    section->is_turned = true;
    section->after_jump = section->after_jump || step->mark.after_jump;
    plan->after = step->cut;
}

/* Find what each repeat repeats, and which endings it has. */
static tb_musicxml_result tb_mx_find_sections(tb_mx_plan *plan)
{
    plan->group = TB_MX_NOWHERE;
    for (size_t index = 0; index < plan->step_count; index++)
    {
        tb_mx_step *const step = &plan->steps[index];
        tb_musicxml_result result = TB_MUSICXML_OK;
        switch ((int)step->mark.kind)
        {
        case TB_MUSICXML_MARK_REPEAT_START:
            plan->starts[plan->start_count] = step->cut;
            plan->start_count++;
            break;
        case TB_MUSICXML_MARK_REPEAT_END:
            tb_mx_end_repeat(plan, step);
            break;
        case TB_MUSICXML_MARK_ENDING_START:
            result = tb_mx_begin_ending(plan, step);
            break;
        case TB_MUSICXML_MARK_ENDING_END:
            result = tb_mx_end_ending(plan, step);
            break;
        default:
            break;
        }
        if (result != TB_MUSICXML_OK)
        {
            return result;
        }
    }
    if (plan->ending_count > 0 && plan->endings[plan->ending_count - 1].end == TB_MX_NOWHERE)
    {
        return tb_mx_fail_step(plan, plan->endings[plan->ending_count - 1].mark,
                               "the ending begins, and does not end");
    }
    for (size_t index = 0; index < plan->section_count; index++)
    {
        tb_mx_section *const section = &plan->sections[index];
        /* A first ending alone has a second without a bracket: the music after it. */
        const uint32_t last =
            section->highest +
            (section->endings == 1 && section->is_turned && section->highest < UINT32_MAX ? 1 : 0);
        section->passes = section->endings > 0 && last > section->passes ? last : section->passes;
    }
    return TB_MUSICXML_OK;
}

/* -------------------------------------------------------------------------
 * Jumps.
 * ------------------------------------------------------------------------- */

/* How well a sign suits a jump: by its name, by having one, or as one that is only drawn. */
static int tb_mx_sign_rank(const tb_mx_step *jump, const tb_mx_step *sign)
{
    if (sign->cut == jump->cut && sign->mark.text.length == 0)
    {
        /* The sign that is drawn with `To Coda` is not the coda. */
        return 0;
    }
    if (tb_text_equal(sign->mark.text, jump->mark.text))
    {
        return 3;
    }
    return sign->mark.text.length > 0 ? 2 : 1;
}

/* Find the sign a jump goes to. One of its name is best. One of another name will do when it is the
 * only one that could be meant. */
static size_t tb_mx_find_sign(const tb_mx_plan *plan, const tb_mx_step *jump,
                              tb_musicxml_mark_kind kind)
{
    const bool is_forward = kind == TB_MUSICXML_MARK_CODA;
    size_t found = TB_MX_NOWHERE;
    size_t others = 0;
    int best = 0;
    for (size_t index = 0; index < plan->step_count; index++)
    {
        const tb_mx_step *const sign = &plan->steps[index];
        const int rank = sign->mark.kind == kind ? tb_mx_sign_rank(jump, sign) : 0;
        if (rank == 0 || rank < best)
        {
            continue;
        }
        if (rank > best)
        {
            best = rank;
            found = sign->cut;
            others = 0;
        }
        else if (sign->cut != found)
        {
            others++;
            /* Of several with one name, the last before a dal segno, and the first after a to
             * coda. */
            if (is_forward ? found <= jump->cut : sign->cut < jump->cut)
            {
                found = sign->cut;
            }
        }
    }
    return best == 3 || others == 0 ? found : TB_MX_NOWHERE;
}

static tb_musicxml_result tb_mx_find_targets(tb_mx_plan *plan)
{
    for (size_t index = 0; index < plan->step_count; index++)
    {
        tb_mx_step *const step = &plan->steps[index];
        if (step->mark.kind == TB_MUSICXML_MARK_DA_CAPO)
        {
            step->target = 0;
        }
        else if (step->mark.kind == TB_MUSICXML_MARK_DAL_SEGNO)
        {
            step->target = tb_mx_find_sign(plan, step, TB_MUSICXML_MARK_SEGNO);
            if (step->target == TB_MX_NOWHERE)
            {
                return tb_mx_fail_step(plan, &step->mark,
                                       "the music goes back to a segno that is not there");
            }
        }
        else if (step->mark.kind == TB_MUSICXML_MARK_TO_CODA)
        {
            step->target = tb_mx_find_sign(plan, step, TB_MUSICXML_MARK_CODA);
            if (step->target == TB_MX_NOWHERE)
            {
                return tb_mx_fail_step(plan, &step->mark,
                                       "the music goes on to a coda that is not there");
            }
        }
    }
    return TB_MUSICXML_OK;
}

/* -------------------------------------------------------------------------
 * The walk.
 * ------------------------------------------------------------------------- */

/* Which time a section is played next, when it is come to anew. */
static uint32_t tb_mx_first_pass(const tb_mx_plan *plan, const tb_mx_section *section)
{
    return plan->has_gone_back && section->is_seen && !section->after_jump && section->passes > 0
               ? section->passes
               : 1;
}

static void tb_mx_enter(const tb_mx_plan *plan, tb_mx_section *section)
{
    section->pass = tb_mx_first_pass(plan, section);
    section->is_started = true;
}

/* Begin to play at a cut, past the endings that are not for this time. `from` is the section whose
 * repeat went back here, or nowhere. Gives the cut to play from. */
static size_t tb_mx_open(tb_mx_plan *plan, size_t cut, size_t from)
{
    for (;;)
    {
        const size_t found = plan->cuts[cut].ending;
        const tb_mx_ending *const ending = found == TB_MX_NOWHERE ? NULL : &plan->endings[found];
        tb_mx_section *const section = ending == NULL ? NULL : &plan->sections[ending->section];
        if (ending == NULL)
        {
            break;
        }
        if (section->start == cut && ending->section != from)
        {
            tb_mx_enter(plan, section);
        }
        if (ending->mark->times.length > 0 ? tb_musicxml_is_for(ending->mark->times, section->pass)
                                           : ending->position == section->pass)
        {
            break;
        }
        cut = ending->end;
        from = TB_MX_NOWHERE;
    }
    for (size_t index = plan->cuts[cut].section; index != TB_MX_NOWHERE;
         index = plan->sections[index].next)
    {
        /* A repeat that went back begins what is inside of it anew, and not what it is in. */
        if (index != from &&
            (from == TB_MX_NOWHERE || plan->sections[index].end < plan->sections[from].end))
        {
            tb_mx_enter(plan, &plan->sections[index]);
        }
    }
    return cut;
}

/* Play from a cut to the next. */
static tb_musicxml_result tb_mx_play(tb_mx_plan *plan, tb_mx_walk *walk, size_t cut)
{
    tb_mx_cut *const from = &plan->cuts[cut];
    const tb_mx_cut *const to = from + 1;
    tb_fraction length = TB_FRACTION_ZERO;
    from->plays++;
    walk->stretches++;
    if (walk->stretches > TB_MUSICXML_MOST_PLAYED)
    {
        return tb_mx_fail_at(plan->error, plan->document, TB_MUSICXML_TOO_LARGE,
                             TB_MUSICXML_FAULT_LIMIT, tb_xml_root(plan->document),
                             "the repeats make the score too long to play");
    }
    if (walk->count == 0 || walk->last != cut || walk->last_time != from->plays)
    {
        if (walk->passages != NULL)
        {
            walk->passages[walk->count].start = from->time;
            walk->passages[walk->count].played = walk->played;
            walk->passages[walk->count].time = from->plays;
        }
        walk->count++;
    }
    if (walk->passages != NULL)
    {
        walk->passages[walk->count - 1].end = to->time;
    }
    walk->last = cut + 1;
    walk->last_time = from->plays;
    return tb_fraction_subtract(to->time, from->time, &length) &&
                   tb_fraction_add(walk->played, length, &walk->played)
               ? TB_MUSICXML_OK
               : tb_mx_fail_at(plan->error, plan->document, TB_MUSICXML_TOO_LARGE,
                               TB_MUSICXML_FAULT_RANGE, tb_xml_root(plan->document),
                               "the repeats make the score too long to hold");
}

/* Whether a jump is taken, now that it is come to. */
static bool tb_mx_is_jump_taken(const tb_mx_plan *plan, const tb_mx_step *step)
{
    const bool goes_back = step->mark.kind == TB_MUSICXML_MARK_DA_CAPO ||
                           step->mark.kind == TB_MUSICXML_MARK_DAL_SEGNO;
    if (step->mark.times.length > 0)
    {
        return tb_musicxml_is_for(step->mark.times, step->visits);
    }
    return !step->is_taken && (goes_back || plan->has_gone_back);
}

/* Go back by a da capo or a dal segno: what was repeated before is now played once. */
static void tb_mx_go_back(tb_mx_plan *plan, size_t target)
{
    plan->has_gone_back = true;
    for (size_t index = 0; index < plan->section_count; index++)
    {
        tb_mx_section *const section = &plan->sections[index];
        section->is_seen = section->is_started;
        if (section->start < target && target < section->end)
        {
            tb_mx_enter(plan, section);
        }
    }
}

/* Come to a cut by playing: find where the music goes on, and whether a section went back there.
 * Nowhere at a fine. */
static size_t tb_mx_close(tb_mx_plan *plan, size_t cut, size_t *from)
{
    size_t target = cut;
    bool has_left = false;
    for (size_t index = 0; index < plan->cuts[cut].step_count; index++)
    {
        tb_mx_step *const step = &plan->steps[plan->cuts[cut].first_step + index];
        if (step->mark.kind == TB_MUSICXML_MARK_REPEAT_END && step->section != TB_MX_NOWHERE)
        {
            tb_mx_section *const section = &plan->sections[step->section];
            if (section->pass < section->passes)
            {
                section->pass++;
                *from = step->section;
                target = section->start;
                has_left = true;
            }
        }
        else if (step->target != TB_MX_NOWHERE || step->mark.kind == TB_MUSICXML_MARK_FINE)
        {
            /* One that a repeat leaves behind is come to all the same. */
            step->visits++;
            if (has_left || !tb_mx_is_jump_taken(plan, step))
            {
                continue;
            }
            step->is_taken = true;
            has_left = true;
            target = step->target;
            if (step->mark.kind == TB_MUSICXML_MARK_DA_CAPO ||
                step->mark.kind == TB_MUSICXML_MARK_DAL_SEGNO)
            {
                tb_mx_go_back(plan, target);
            }
        }
    }
    return target;
}

static tb_musicxml_result tb_mx_follow(tb_mx_plan *plan, tb_mx_walk *walk)
{
    const size_t last = plan->cut_count - 1;
    size_t from = TB_MX_NOWHERE;
    size_t cut = tb_mx_open(plan, 0, from);
    while (cut < last)
    {
        const tb_musicxml_result result = tb_mx_play(plan, walk, cut);
        if (result != TB_MUSICXML_OK)
        {
            return result;
        }
        from = TB_MX_NOWHERE;
        cut = tb_mx_close(plan, cut + 1, &from);
        if (cut == TB_MX_NOWHERE)
        {
            break;
        }
        cut = tb_mx_open(plan, cut, from);
    }
    return TB_MUSICXML_OK;
}

/* Forget a walk, for another. */
static void tb_mx_rewind(tb_mx_plan *plan)
{
    plan->has_gone_back = false;
    for (size_t index = 0; index < plan->cut_count; index++)
    {
        plan->cuts[index].plays = 0;
    }
    for (size_t index = 0; index < plan->step_count; index++)
    {
        plan->steps[index].visits = 0;
        plan->steps[index].is_taken = false;
    }
    for (size_t index = 0; index < plan->section_count; index++)
    {
        plan->sections[index].pass = 0;
        plan->sections[index].is_started = false;
        plan->sections[index].is_seen = false;
    }
}

/* -------------------------------------------------------------------------
 * The order.
 * ------------------------------------------------------------------------- */

static bool tb_mx_make_plan(tb_mx_plan *plan, const tb_allocator *memory)
{
    plan->steps = (tb_mx_step *)tb_allocator_try_calloc(memory, plan->room, sizeof(tb_mx_step),
                                                        TB_ALIGN_OF(tb_mx_step));
    plan->cuts = (tb_mx_cut *)tb_allocator_try_calloc(memory, plan->room, sizeof(tb_mx_cut),
                                                      TB_ALIGN_OF(tb_mx_cut));
    plan->sections = (tb_mx_section *)tb_allocator_try_calloc(
        memory, plan->room, sizeof(tb_mx_section), TB_ALIGN_OF(tb_mx_section));
    plan->endings = (tb_mx_ending *)tb_allocator_try_calloc(
        memory, plan->room, sizeof(tb_mx_ending), TB_ALIGN_OF(tb_mx_ending));
    plan->starts =
        (size_t *)tb_allocator_try_calloc(memory, plan->room, sizeof(size_t), TB_ALIGN_OF(size_t));
    return plan->steps != NULL && plan->cuts != NULL && plan->sections != NULL &&
           plan->endings != NULL && plan->starts != NULL;
}

static void tb_mx_free_plan(tb_mx_plan *plan, const tb_allocator *memory)
{
    tb_allocator_free_array(memory, plan->steps, plan->room, sizeof(tb_mx_step),
                            TB_ALIGN_OF(tb_mx_step));
    tb_allocator_free_array(memory, plan->cuts, plan->room, sizeof(tb_mx_cut),
                            TB_ALIGN_OF(tb_mx_cut));
    tb_allocator_free_array(memory, plan->sections, plan->room, sizeof(tb_mx_section),
                            TB_ALIGN_OF(tb_mx_section));
    tb_allocator_free_array(memory, plan->endings, plan->room, sizeof(tb_mx_ending),
                            TB_ALIGN_OF(tb_mx_ending));
    tb_allocator_free_array(memory, plan->starts, plan->room, sizeof(size_t), TB_ALIGN_OF(size_t));
}

/* Walk a plan that is ready, and keep what it finds. */
static tb_musicxml_result tb_mx_keep_order(tb_mx_plan *plan, tb_arena *arena,
                                           tb_musicxml_order *order)
{
    const tb_fraction zero = TB_FRACTION_ZERO;
    tb_mx_walk walk = TB_ZERO;
    tb_musicxml_result result = TB_MUSICXML_OK;
    size_t count = 0;
    walk.played = zero;
    result = tb_mx_follow(plan, &walk);
    if (result != TB_MUSICXML_OK || walk.count == 0)
    {
        return result;
    }
    count = walk.count;
    memset(&walk, 0, sizeof(walk));
    walk.played = zero;
    walk.passages = (tb_musicxml_passage *)tb_arena_try_calloc(
        arena, count, sizeof(tb_musicxml_passage), TB_ALIGN_OF(tb_musicxml_passage));
    if (walk.passages == NULL)
    {
        return tb_mx_fail_memory_of(plan->error);
    }
    tb_mx_rewind(plan);
    result = tb_mx_follow(plan, &walk);
    TB_ASSERT(result != TB_MUSICXML_OK || walk.count == count);
    order->passages = walk.passages;
    order->passage_count = walk.count;
    order->length = walk.played;
    return result;
}

static tb_musicxml_result tb_mx_make_order(tb_mx_plan *plan, const tb_musicxml_score *score,
                                           tb_fraction end, tb_arena *arena,
                                           tb_musicxml_order *order)
{
    tb_musicxml_result result = TB_MUSICXML_OK;
    tb_mx_gather_steps(plan, score, end);
    if (plan->step_count > TB_MX_MOST_STEPS)
    {
        return tb_mx_fail_at(plan->error, plan->document, TB_MUSICXML_TOO_LARGE,
                             TB_MUSICXML_FAULT_LIMIT, tb_xml_root(plan->document),
                             "the score has more repeats and jumps than can be followed");
    }
    tb_mx_make_cuts(plan, end);
    result = tb_mx_find_sections(plan);
    if (result == TB_MUSICXML_OK)
    {
        result = tb_mx_find_targets(plan);
    }
    return result == TB_MUSICXML_OK ? tb_mx_keep_order(plan, arena, order) : result;
}

tb_musicxml_result tb_musicxml_unfold(const tb_musicxml_score *score, const tb_allocator *allocator,
                                      tb_arena *arena, tb_musicxml_order *order,
                                      tb_musicxml_error *error)
{
    const tb_allocator memory = tb_allocator_resolve(allocator);
    const tb_fraction zero = TB_FRACTION_ZERO;
    tb_mx_plan plan = TB_ZERO;
    tb_musicxml_error found = TB_ZERO;
    tb_musicxml_result result = TB_MUSICXML_OK;
    tb_fraction end = TB_FRACTION_ZERO;
    TB_ASSERT(score != NULL && arena != NULL && order != NULL);
    memset(order, 0, sizeof(*order));
    order->length = zero;
    found.reason = "";
    plan.document = score->document;
    plan.error = &found;
    /* The cuts at the beginning and the end have no mark. */
    plan.room = 2;
    for (size_t part = 0; part < score->part_count; part++)
    {
        plan.room += score->parts[part].marks.count;
    }
    if (score->measure_count > 0 &&
        !tb_fraction_add(score->times[score->measure_count - 1].start,
                         score->times[score->measure_count - 1].length, &end))
    {
        result =
            tb_mx_fail_at(&found, score->document, TB_MUSICXML_TOO_LARGE, TB_MUSICXML_FAULT_RANGE,
                          tb_xml_root(score->document), "the score is too long to hold");
    }
    else if (!tb_mx_make_plan(&plan, &memory))
    {
        result = tb_mx_fail_memory_of(&found);
    }
    else
    {
        result = tb_mx_make_order(&plan, score, end, arena, order);
    }
    tb_mx_free_plan(&plan, &memory);
    if (error != NULL)
    {
        *error = found;
    }
    return result;
}

const tb_musicxml_passage *tb_musicxml_passage_at(const tb_musicxml_order *order,
                                                  tb_fraction played, tb_fraction *written)
{
    const tb_musicxml_passage *passage = NULL;
    tb_fraction time = TB_FRACTION_ZERO;
    size_t low = 0;
    size_t high = 0;
    TB_ASSERT(order != NULL);
    high = order->passage_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;
        if (tb_fraction_compare(order->passages[middle].played, played) <= 0)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    if (low == 0 || tb_fraction_compare(played, order->length) >= 0)
    {
        return NULL;
    }
    passage = &order->passages[low - 1];
    if (written != NULL && tb_fraction_subtract(played, passage->played, &time) &&
        tb_fraction_add(passage->start, time, &time))
    {
        *written = time;
    }
    return passage;
}
