/* The Pike VM: a program (regex_compile.c) run over a text with every thread
 * in step, one character at a time.
 *
 * Each step holds at most one thread at each instruction, in order of
 * priority, so a step costs at most the size of the program, and a search the
 * length of the text times that, whatever the pattern and the text. A thread
 * carries the positions its groups were saved at. When a thread matches, the
 * threads of less priority are dropped, and those of more go on in case they
 * match later: that is leftmost-first, the match a backtracking matcher would
 * find first.
 *
 * A lookahead is run as a program of its own from the position it is at. Its
 * length is bounded when the pattern is compiled, and its answer at a
 * position is kept, so lookahead adds time in proportion to the text too.
 *
 * When no thread is alive, the search skips to where a match can begin:
 * the next occurrence of the bytes every match begins with, or the next byte
 * a match can begin with. */
#include "regex_internal.h"

#include "badger/assert.h"
#include "badger/size.h"
#include "memory_internal.h"

#include <string.h>

/* The threads of one step: a sparse set of instructions in order of
 * priority, each with its saved positions. */
typedef struct tb_regex_threads
{
    uint32_t *dense;
    uint32_t *sparse;
    size_t count;
    size_t *slots; /* `count` runs of the matcher's slot count */
} tb_regex_threads;

/* What adding a thread still has to do: follow an instruction, or put a
 * saved position back as it was. */
typedef struct tb_regex_frame
{
    uint32_t pc;
    uint32_t slot; /* TB_REGEX_NO_SLOT to follow `pc`. */
    size_t value;
} tb_regex_frame;

#define TB_REGEX_NO_SLOT UINT32_MAX

struct tb_regex_matcher
{
    tb_allocator allocator;
    const tb_regex *regex;
    tb_regex_threads threads[2];
    tb_regex_threads look_threads[2];
    tb_regex_frame *stack;
    tb_regex_frame *look_stack;
    size_t slot_capacity; /* Slots each thread has room for. */
    size_t *captures;     /* The slots of the thread being added. */
    size_t *matched;      /* The slots of the best match so far. */
    size_t *look_positions;
    bool *look_results;
};

/* One search: the matcher, the text, and how many slots threads carry. */
typedef struct tb_regex_run
{
    tb_regex_matcher *matcher;
    const tb_regex *regex;
    const unsigned char *bytes;
    size_t length;
    size_t slot_count;
} tb_regex_run;

/* ---------------------------------------------------------------------------
 * Characters, classes and assertions.
 * ------------------------------------------------------------------------- */

static bool tb_regex_is_continuation(unsigned char byte)
{
    return (byte & 0xC0u) == 0x80u;
}

uint32_t tb_regex_decode(const unsigned char *bytes, size_t length, size_t position, size_t *width)
{
    const unsigned char lead = bytes[position];
    const size_t remaining = length - position;

    *width = 1;
    if (lead < 0x80u)
    {
        return lead;
    }
    if (lead < 0xC2u || lead > 0xF4u)
    {
        return TB_REGEX_NO_CODE_POINT;
    }
    if (lead < 0xE0u)
    {
        if (remaining < 2 || !tb_regex_is_continuation(bytes[position + 1]))
        {
            return TB_REGEX_NO_CODE_POINT;
        }
        *width = 2;
        return ((uint32_t)(lead & 0x1Fu) << 6) | (uint32_t)(bytes[position + 1] & 0x3Fu);
    }
    /* The second byte's range rules out overlong forms, surrogates and values
     * above U+10FFFF (the Unicode Standard, table 3-7). */
    unsigned char low = 0x80u;
    unsigned char high = 0xBFu;
    if (lead == 0xE0u)
    {
        low = 0xA0u;
    }
    else if (lead == 0xEDu)
    {
        high = 0x9Fu;
    }
    else if (lead == 0xF0u)
    {
        low = 0x90u;
    }
    else if (lead == 0xF4u)
    {
        high = 0x8Fu;
    }
    if (remaining < 2 || bytes[position + 1] < low || bytes[position + 1] > high)
    {
        return TB_REGEX_NO_CODE_POINT;
    }
    if (lead < 0xF0u)
    {
        if (remaining < 3 || !tb_regex_is_continuation(bytes[position + 2]))
        {
            return TB_REGEX_NO_CODE_POINT;
        }
        *width = 3;
        return ((uint32_t)(lead & 0x0Fu) << 12) | ((uint32_t)(bytes[position + 1] & 0x3Fu) << 6) |
               (uint32_t)(bytes[position + 2] & 0x3Fu);
    }
    if (remaining < 4 || !tb_regex_is_continuation(bytes[position + 2]) ||
        !tb_regex_is_continuation(bytes[position + 3]))
    {
        return TB_REGEX_NO_CODE_POINT;
    }
    *width = 4;
    return ((uint32_t)(lead & 0x07u) << 18) | ((uint32_t)(bytes[position + 1] & 0x3Fu) << 12) |
           ((uint32_t)(bytes[position + 2] & 0x3Fu) << 6) | (uint32_t)(bytes[position + 3] & 0x3Fu);
}

bool tb_regex_inside_character(tb_text input, size_t position)
{
    const unsigned char *const bytes = (const unsigned char *)input.bytes;

    for (size_t back = 1; back <= 3 && back <= position; back++)
    {
        size_t width = 0;

        if (tb_regex_decode(bytes, input.length, position - back, &width) !=
                TB_REGEX_NO_CODE_POINT &&
            width > back)
        {
            return true;
        }
    }
    return false;
}

bool tb_regex_class_contains(const tb_regex *regex, uint32_t class_index, uint32_t code_point)
{
    const tb_regex_class *const class_entry = &regex->classes[class_index];

    if (code_point < 128)
    {
        return ((class_entry->ascii[code_point / 32] >> (code_point % 32)) & 1u) != 0;
    }
    return tb_unicode_ranges_contain(regex->ranges + class_entry->first_range,
                                     class_entry->range_count, code_point);
}

static bool tb_regex_is_ascii_word(unsigned char byte)
{
    return byte == '_' || (byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'z') ||
           (byte >= 'A' && byte <= 'Z');
}

/* Whether the character at `position` is a Unicode word character. */
static bool tb_regex_unicode_word_at(const tb_regex_run *run, size_t position)
{
    size_t width = 0;

    if (position >= run->length)
    {
        return false;
    }
    const uint32_t code_point = tb_regex_decode(run->bytes, run->length, position, &width);
    return code_point != TB_REGEX_NO_CODE_POINT &&
           tb_regex_class_contains(run->regex, run->regex->word_class, code_point);
}

/* Whether the character that ends at `position` is a Unicode word
 * character: the one that begins at most four bytes before and ends there. */
static bool tb_regex_unicode_word_before(const tb_regex_run *run, size_t position)
{
    size_t start = position;
    size_t width = 0;

    if (position == 0)
    {
        return false;
    }
    start = position - 1;
    while (start > 0 && position - start < 4 && tb_regex_is_continuation(run->bytes[start]))
    {
        start--;
    }
    const uint32_t code_point = tb_regex_decode(run->bytes, run->length, start, &width);
    return code_point != TB_REGEX_NO_CODE_POINT && start + width == position &&
           tb_regex_class_contains(run->regex, run->regex->word_class, code_point);
}

static bool tb_regex_assertion_holds(const tb_regex_run *run, tb_regex_assertion assertion,
                                     size_t position)
{
    const bool at_start = position == 0;
    const bool at_end = position == run->length;

    switch (assertion)
    {
    case TB_REGEX_ASSERT_TEXT_START:
        return at_start;
    case TB_REGEX_ASSERT_TEXT_END:
        return at_end;
    case TB_REGEX_ASSERT_LINE_START:
        return at_start || run->bytes[position - 1] == '\n';
    case TB_REGEX_ASSERT_LINE_END:
        return at_end || run->bytes[position] == '\n';
    case TB_REGEX_ASSERT_WORD_BOUNDARY:
    case TB_REGEX_ASSERT_NOT_WORD_BOUNDARY: {
        const bool before = !at_start && tb_regex_is_ascii_word(run->bytes[position - 1]);
        const bool after = !at_end && tb_regex_is_ascii_word(run->bytes[position]);

        return (before != after) == (assertion == TB_REGEX_ASSERT_WORD_BOUNDARY);
    }
    case TB_REGEX_ASSERT_UNICODE_WORD_BOUNDARY:
    case TB_REGEX_ASSERT_NOT_UNICODE_WORD_BOUNDARY: {
        const bool before = tb_regex_unicode_word_before(run, position);
        const bool after = tb_regex_unicode_word_at(run, position);

        return (before != after) == (assertion == TB_REGEX_ASSERT_UNICODE_WORD_BOUNDARY);
    }
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * Threads.
 * ------------------------------------------------------------------------- */

static bool tb_regex_threads_have(const tb_regex_threads *threads, uint32_t pc)
{
    const uint32_t index = threads->sparse[pc];

    return index < threads->count && threads->dense[index] == pc;
}

static size_t tb_regex_threads_insert(tb_regex_threads *threads, uint32_t pc)
{
    const size_t index = threads->count;

    threads->dense[index] = pc;
    threads->sparse[pc] = (uint32_t)index;
    threads->count++;
    return index;
}

static bool tb_regex_look_matches(const tb_regex_run *run, uint32_t look, size_t position);

/* Adds a thread at `start`, following every instruction that consumes no
 * character, in order of priority, to the threads that wait on a character
 * or have matched. `captures` holds the thread's slots, and is as it was
 * when this returns. */
static void tb_regex_add_thread(const tb_regex_run *run, tb_regex_threads *threads,
                                tb_regex_frame *stack, size_t slot_count, uint32_t start,
                                size_t position, size_t *captures)
{
    const tb_regex_instruction *const program = run->regex->program;
    size_t depth = 0;

    stack[depth++] = TB_LITERAL(tb_regex_frame){start, TB_REGEX_NO_SLOT, 0};
    while (depth > 0)
    {
        const tb_regex_frame frame = stack[--depth];
        uint32_t pc = frame.pc;
        bool following = true;

        if (frame.slot != TB_REGEX_NO_SLOT)
        {
            captures[frame.slot] = frame.value;
            continue;
        }
        while (following && !tb_regex_threads_have(threads, pc))
        {
            const size_t index = tb_regex_threads_insert(threads, pc);
            const tb_regex_instruction instruction = program[pc];

            switch ((tb_regex_op)instruction.op)
            {
            case TB_REGEX_OP_JUMP:
                pc = instruction.x;
                break;
            case TB_REGEX_OP_SPLIT:
                stack[depth++] = TB_LITERAL(tb_regex_frame){instruction.y, TB_REGEX_NO_SLOT, 0};
                pc = instruction.x;
                break;
            case TB_REGEX_OP_SAVE:
                if (instruction.x < slot_count)
                {
                    stack[depth++] =
                        TB_LITERAL(tb_regex_frame){0, instruction.x, captures[instruction.x]};
                    captures[instruction.x] = position;
                }
                pc++;
                break;
            case TB_REGEX_OP_ASSERT:
                following =
                    tb_regex_assertion_holds(run, (tb_regex_assertion)instruction.x, position);
                pc++;
                break;
            case TB_REGEX_OP_LOOK:
                following = tb_regex_look_matches(run, instruction.x, position) !=
                            run->regex->looks[instruction.x].negative;
                pc++;
                break;
            case TB_REGEX_OP_CHAR:
            case TB_REGEX_OP_CLASS:
            case TB_REGEX_OP_ANY:
            case TB_REGEX_OP_ANY_BUT_NEWLINE:
            case TB_REGEX_OP_MATCH:
                if (slot_count > 0)
                {
                    memcpy(threads->slots + index * slot_count, captures,
                           slot_count * sizeof(size_t));
                }
                following = false;
                break;
            }
        }
    }
}

/* Whether a thread at an instruction that consumes a character goes on past
 * the character `code_point`. */
static bool tb_regex_consumes(const tb_regex *regex, tb_regex_instruction instruction,
                              uint32_t code_point)
{
    if (code_point == TB_REGEX_NO_CODE_POINT)
    {
        return false;
    }
    switch ((tb_regex_op)instruction.op)
    {
    case TB_REGEX_OP_CHAR:
        return code_point == instruction.x;
    case TB_REGEX_OP_CLASS:
        return tb_regex_class_contains(regex, instruction.x, code_point);
    case TB_REGEX_OP_ANY:
        return true;
    case TB_REGEX_OP_ANY_BUT_NEWLINE:
        return code_point != '\n';
    case TB_REGEX_OP_SPLIT:
    case TB_REGEX_OP_JUMP:
    case TB_REGEX_OP_SAVE:
    case TB_REGEX_OP_ASSERT:
    case TB_REGEX_OP_LOOK:
    case TB_REGEX_OP_MATCH:
        return false;
    }
    return false;
}

/* Whether a lookahead's program matches at a position, from the matcher's
 * memory of the last position it was asked at, or by running it. */
static bool tb_regex_look_matches(const tb_regex_run *run, uint32_t look, size_t position)
{
    tb_regex_matcher *const matcher = run->matcher;
    tb_regex_threads *current = &matcher->look_threads[0];
    tb_regex_threads *next = &matcher->look_threads[1];
    size_t at = position;
    bool found = false;

    if (matcher->look_positions[look] == position)
    {
        return matcher->look_results[look];
    }
    current->count = 0;
    tb_regex_add_thread(run, current, matcher->look_stack, 0, run->regex->looks[look].start,
                        position, NULL);
    while (current->count > 0 && !found)
    {
        size_t width = 0;
        uint32_t code_point = TB_REGEX_NO_CODE_POINT;

        if (at < run->length)
        {
            code_point = tb_regex_decode(run->bytes, run->length, at, &width);
        }
        next->count = 0;
        for (size_t index = 0; index < current->count; index++)
        {
            const uint32_t pc = current->dense[index];
            const tb_regex_instruction instruction = run->regex->program[pc];

            if (instruction.op == TB_REGEX_OP_MATCH)
            {
                found = true;
                break;
            }
            if (tb_regex_consumes(run->regex, instruction, code_point))
            {
                tb_regex_add_thread(run, next, matcher->look_stack, 0, pc + 1, at + width, NULL);
            }
        }
        if (at >= run->length)
        {
            break;
        }
        at += width;
        tb_regex_threads *const swap = current;
        current = next;
        next = swap;
    }
    matcher->look_positions[look] = position;
    matcher->look_results[look] = found;
    return found;
}

/* ---------------------------------------------------------------------------
 * Skipping ahead.
 * ------------------------------------------------------------------------- */

/* The first position at or after `position` where a match can begin, or
 * TB_TEXT_NOT_FOUND. */
static size_t tb_regex_next_candidate(const tb_regex_run *run, size_t position)
{
    const tb_regex *const regex = run->regex;

    if (regex->prefix_length > 0)
    {
        const tb_text text = tb_text_make((const char *)run->bytes, run->length);

        return tb_text_find(text, position, TB_TEXT_END,
                            tb_text_make(regex->prefix, regex->prefix_length));
    }
    if (!regex->first_bytes_known)
    {
        return position;
    }
    if (regex->first_byte_count == 1)
    {
        const tb_text text = tb_text_make((const char *)run->bytes, run->length);

        return tb_text_find_char(text, position, TB_TEXT_END, (char)regex->first_byte);
    }
    for (size_t at = position; at < run->length; at++)
    {
        if (regex->first_bytes[run->bytes[at]])
        {
            return at;
        }
    }
    return TB_TEXT_NOT_FOUND;
}

/* ---------------------------------------------------------------------------
 * The search.
 * ------------------------------------------------------------------------- */

static void tb_regex_clear_slots(size_t *slots, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        slots[index] = TB_REGEX_NO_MATCH;
    }
}

/* Searches with a matcher whose slots have room for `slot_count`. On a match,
 * the matcher's `matched` slots hold its positions. `any` stops at the first
 * match found, of whatever priority, for a caller that asks only whether
 * there is one. */
static bool tb_regex_vm_search(tb_regex_matcher *matcher, tb_text input, size_t start,
                               size_t slot_count, bool any)
{
    const tb_regex *const regex = matcher->regex;
    const tb_regex_run run = {matcher, regex, (const unsigned char *)input.bytes, input.length,
                              slot_count};
    tb_regex_threads *current = &matcher->threads[0];
    tb_regex_threads *next = &matcher->threads[1];
    size_t position = start;
    bool matched = false;

    for (size_t look = 0; look < regex->look_count; look++)
    {
        matcher->look_positions[look] = TB_REGEX_NO_MATCH;
    }
    current->count = 0;
    for (;;)
    {
        if (!matched)
        {
            const bool may_start = !regex->anchored || position == 0;

            if (current->count == 0)
            {
                if (!may_start)
                {
                    break;
                }
                position = tb_regex_next_candidate(&run, position);
                if (position == TB_TEXT_NOT_FOUND)
                {
                    break;
                }
            }
            if (may_start)
            {
                tb_regex_clear_slots(matcher->captures, slot_count);
                tb_regex_add_thread(&run, current, matcher->stack, slot_count, 0, position,
                                    matcher->captures);
            }
        }
        if (current->count == 0)
        {
            break;
        }
        size_t width = 0;
        uint32_t code_point = TB_REGEX_NO_CODE_POINT;
        if (position < input.length)
        {
            code_point = tb_regex_decode(run.bytes, input.length, position, &width);
        }
        next->count = 0;
        for (size_t index = 0; index < current->count; index++)
        {
            const uint32_t pc = current->dense[index];
            const tb_regex_instruction instruction = regex->program[pc];

            if (instruction.op == TB_REGEX_OP_MATCH)
            {
                if (slot_count > 0)
                {
                    memcpy(matcher->matched, current->slots + index * slot_count,
                           slot_count * sizeof(size_t));
                }
                matched = true;
                if (any)
                {
                    return true;
                }
                /* Threads of less priority than this match are dropped. */
                break;
            }
            if (!tb_regex_consumes(regex, instruction, code_point))
            {
                continue;
            }
            if (slot_count > 0)
            {
                memcpy(matcher->captures, current->slots + index * slot_count,
                       slot_count * sizeof(size_t));
            }
            tb_regex_add_thread(&run, next, matcher->stack, slot_count, pc + 1, position + width,
                                matcher->captures);
        }
        if (position >= input.length)
        {
            break;
        }
        position += width;
        tb_regex_threads *const swap = current;
        current = next;
        next = swap;
    }
    return matched;
}

/* ---------------------------------------------------------------------------
 * The matcher.
 * ------------------------------------------------------------------------- */

static void tb_regex_threads_make(const tb_allocator *allocator, tb_regex_threads *threads,
                                  size_t program_length)
{
    threads->dense = (uint32_t *)tb_allocator_calloc(allocator, program_length, sizeof(uint32_t),
                                                     TB_ALIGN_OF(uint32_t));
    threads->sparse = (uint32_t *)tb_allocator_calloc(allocator, program_length, sizeof(uint32_t),
                                                      TB_ALIGN_OF(uint32_t));
}

static void tb_regex_threads_release(const tb_allocator *allocator, tb_regex_threads *threads,
                                     size_t program_length, size_t slot_capacity)
{
    tb_allocator_free(allocator, threads->dense, program_length * sizeof(uint32_t),
                      TB_ALIGN_OF(uint32_t));
    tb_allocator_free(allocator, threads->sparse, program_length * sizeof(uint32_t),
                      TB_ALIGN_OF(uint32_t));
    if (threads->slots != NULL)
    {
        tb_allocator_free(allocator, threads->slots,
                          program_length * slot_capacity * sizeof(size_t), TB_ALIGN_OF(size_t));
    }
}

/* Gives the matcher's threads room for `slot_count` slots each. */
static void tb_regex_matcher_reserve(tb_regex_matcher *matcher, size_t slot_count)
{
    const size_t program_length = matcher->regex->program_length;
    const size_t old_capacity = matcher->slot_capacity;
    size_t bytes = 0;

    if (slot_count <= old_capacity)
    {
        return;
    }
    if (!tb_size_multiply(program_length, slot_count, &bytes) ||
        !tb_size_multiply(bytes, sizeof(size_t), &bytes))
    {
        tb_memory_fail(program_length, slot_count * sizeof(size_t), TB_ALIGN_OF(size_t));
    }
    for (size_t list = 0; list < 2; list++)
    {
        tb_regex_threads *const threads = &matcher->threads[list];

        threads->slots = (size_t *)tb_allocator_realloc(
            &matcher->allocator, threads->slots, program_length * old_capacity * sizeof(size_t),
            bytes, TB_ALIGN_OF(size_t));
    }
    matcher->captures = (size_t *)tb_allocator_realloc(
        &matcher->allocator, matcher->captures, old_capacity * sizeof(size_t),
        slot_count * sizeof(size_t), TB_ALIGN_OF(size_t));
    matcher->matched = (size_t *)tb_allocator_realloc(
        &matcher->allocator, matcher->matched, old_capacity * sizeof(size_t),
        slot_count * sizeof(size_t), TB_ALIGN_OF(size_t));
    matcher->slot_capacity = slot_count;
}

tb_regex_matcher *tb_regex_matcher_create(const tb_allocator *allocator, const tb_regex *regex)
{
    TB_ASSERT_MSG(regex != NULL, "a matcher is made for a compiled pattern");
    const tb_allocator resolved = tb_allocator_resolve(allocator);
    tb_regex_matcher *const matcher = (tb_regex_matcher *)tb_allocator_calloc(
        &resolved, 1, sizeof(tb_regex_matcher), TB_ALIGN_OF(tb_regex_matcher));
    const size_t program_length = regex->program_length;

    matcher->allocator = resolved;
    matcher->regex = regex;
    for (size_t list = 0; list < 2; list++)
    {
        tb_regex_threads_make(&resolved, &matcher->threads[list], program_length);
        tb_regex_threads_make(&resolved, &matcher->look_threads[list], program_length);
    }
    /* Each instruction followed pushes at most one frame. */
    matcher->stack = (tb_regex_frame *)tb_allocator_calloc(
        &resolved, program_length + 1, sizeof(tb_regex_frame), TB_ALIGN_OF(tb_regex_frame));
    matcher->look_stack = (tb_regex_frame *)tb_allocator_calloc(
        &resolved, program_length + 1, sizeof(tb_regex_frame), TB_ALIGN_OF(tb_regex_frame));
    if (regex->look_count > 0)
    {
        matcher->look_positions = (size_t *)tb_allocator_calloc(
            &resolved, regex->look_count, sizeof(size_t), TB_ALIGN_OF(size_t));
        matcher->look_results = (bool *)tb_allocator_calloc(&resolved, regex->look_count,
                                                            sizeof(bool), TB_ALIGN_OF(bool));
    }
    /* The whole match, which nearly every search asks for. */
    tb_regex_matcher_reserve(matcher, 2);
    return matcher;
}

const tb_regex *tb_regex_matcher_regex(const tb_regex_matcher *matcher)
{
    TB_ASSERT(matcher != NULL);
    return matcher->regex;
}

void tb_regex_matcher_destroy(tb_regex_matcher *matcher)
{
    if (matcher == NULL)
    {
        return;
    }
    const tb_allocator allocator = matcher->allocator;
    const size_t program_length = matcher->regex->program_length;
    const size_t capacity = matcher->slot_capacity;

    for (size_t list = 0; list < 2; list++)
    {
        tb_regex_threads_release(&allocator, &matcher->threads[list], program_length, capacity);
        tb_regex_threads_release(&allocator, &matcher->look_threads[list], program_length, 0);
    }
    tb_allocator_free(&allocator, matcher->stack, (program_length + 1) * sizeof(tb_regex_frame),
                      TB_ALIGN_OF(tb_regex_frame));
    tb_allocator_free(&allocator, matcher->look_stack,
                      (program_length + 1) * sizeof(tb_regex_frame), TB_ALIGN_OF(tb_regex_frame));
    tb_allocator_free(&allocator, matcher->captures, capacity * sizeof(size_t),
                      TB_ALIGN_OF(size_t));
    tb_allocator_free(&allocator, matcher->matched, capacity * sizeof(size_t), TB_ALIGN_OF(size_t));
    if (matcher->look_positions != NULL)
    {
        tb_allocator_free(&allocator, matcher->look_positions,
                          matcher->regex->look_count * sizeof(size_t), TB_ALIGN_OF(size_t));
        tb_allocator_free(&allocator, matcher->look_results,
                          matcher->regex->look_count * sizeof(bool), TB_ALIGN_OF(bool));
    }
    tb_allocator_free(&allocator, matcher, sizeof(tb_regex_matcher), TB_ALIGN_OF(tb_regex_matcher));
}

bool tb_regex_find(tb_regex_matcher *matcher, tb_text input, size_t start, tb_regex_span *groups,
                   size_t group_count)
{
    TB_ASSERT_MSG(matcher != NULL, "a search needs a matcher");
    TB_ASSERT_MSG(input.bytes != NULL || input.length == 0, "a text with a length must have bytes");
    TB_ASSERT_MSG(start <= input.length, "a search begins within its text");
    TB_ASSERT_MSG(!tb_regex_inside_character(input, start),
                  "a search begins at the start of a character, not inside one");
    TB_ASSERT_MSG(groups != NULL || group_count == 0, "groups are required when counted");
    const tb_regex *const regex = matcher->regex;
    const size_t asked = group_count < regex->group_count ? group_count : regex->group_count;
    const size_t slot_count = asked * 2;
    bool found = false;

    if (regex->anchored && start > 0)
    {
        return false;
    }
    if (regex->literal)
    {
        /* The pattern is its own bytes: the string library finds them. */
        const size_t at = tb_text_find(input, start, TB_TEXT_END,
                                       tb_text_make(regex->prefix, regex->prefix_length));

        if (at == TB_TEXT_NOT_FOUND)
        {
            return false;
        }
        for (size_t group = 0; group < group_count; group++)
        {
            groups[group] = TB_LITERAL(tb_regex_span){TB_REGEX_NO_MATCH, TB_REGEX_NO_MATCH};
        }
        if (group_count > 0)
        {
            groups[0] = TB_LITERAL(tb_regex_span){at, at + regex->prefix_length};
        }
        return true;
    }
    tb_regex_matcher_reserve(matcher, slot_count);
    found = tb_regex_vm_search(matcher, input, start, slot_count, group_count == 0);
    if (!found)
    {
        return false;
    }
    for (size_t group = 0; group < group_count; group++)
    {
        tb_regex_span span = {TB_REGEX_NO_MATCH, TB_REGEX_NO_MATCH};

        if (group < asked)
        {
            const size_t begin = matcher->matched[group * 2];
            const size_t end = matcher->matched[group * 2 + 1];

            if (begin != TB_REGEX_NO_MATCH && end != TB_REGEX_NO_MATCH)
            {
                span = TB_LITERAL(tb_regex_span){begin, end};
            }
        }
        groups[group] = span;
    }
    return true;
}
