/* Turning a pattern's tree into a program for the Pike VM (regex_vm.c), and
 * working out what lets a search skip the text no match can begin in.
 *
 * The program is the classic one of Thompson's construction, as Pike and
 * RE2 run it: an instruction consumes a character, or splits a thread in two
 * (the first preferred), jumps, saves a position, or tests an assertion. A
 * repetition with counts is written out: `a{2,4}` is `aa(?:a(?:a)?)?`, which
 * the program limit bounds. */
#include "regex_internal.h"

#include "badger/assert.h"
#include "badger/utf8.h"

#include <string.h>

typedef struct tb_regex_compiler
{
    const tb_allocator *allocator;
    const tb_regex_parsed *parsed;
    tb_regex_vector program;    /* tb_regex_instruction */
    tb_regex_vector looks;      /* tb_regex_look, and below, the node of each */
    tb_regex_vector look_nodes; /* uint32_t */
    size_t limit;
    tb_regex_error *error;
    /* The outermost repetition being written out, which is what a program
     * too large is reported at. */
    const tb_regex_node *culprit;
} tb_regex_compiler;

static const tb_regex_node *tb_regex_compiler_node(const tb_regex_compiler *compiler,
                                                   uint32_t index)
{
    TB_ASSERT(index < compiler->parsed->nodes.length);
    return (const tb_regex_node *)compiler->parsed->nodes.data + index;
}

static uint32_t tb_regex_compiler_child(const tb_regex_compiler *compiler,
                                        const tb_regex_node *node, uint32_t child)
{
    TB_ASSERT(child < node->child_count);
    return ((const uint32_t *)compiler->parsed->children.data)[node->first_child + child];
}

static tb_regex_instruction *tb_regex_compiler_at(const tb_regex_compiler *compiler, uint32_t pc)
{
    TB_ASSERT(pc < compiler->program.length);
    return (tb_regex_instruction *)compiler->program.data + pc;
}

static uint32_t tb_regex_compiler_pc(const tb_regex_compiler *compiler)
{
    return (uint32_t)compiler->program.length;
}

/* Appends an instruction, or refuses when the program would pass its limit. */
static tb_regex_result tb_regex_emit(tb_regex_compiler *compiler, const tb_regex_node *node,
                                     tb_regex_op op, uint32_t x, uint32_t y, uint32_t *pc)
{
    if (compiler->program.length >= compiler->limit)
    {
        const tb_regex_node *const culprit = compiler->culprit != NULL ? compiler->culprit : node;

        return tb_regex_fail(compiler->error, TB_REGEX_TOO_LARGE, culprit->offset, culprit->length,
                             "the compiled pattern would pass its limit of %zu instructions: "
                             "repeat less, or raise tb_regex_options.program_limit",
                             compiler->limit);
    }
    tb_regex_instruction *const instruction =
        (tb_regex_instruction *)tb_regex_vector_push(compiler->allocator, &compiler->program);
    instruction->op = (uint32_t)op;
    instruction->x = x;
    instruction->y = y;
    if (pc != NULL)
    {
        *pc = (uint32_t)(compiler->program.length - 1);
    }
    return TB_REGEX_OK;
}

/* The lookahead of a node, made the first time it is met: a repetition
 * written out shares one. */
static uint32_t tb_regex_look_of(tb_regex_compiler *compiler, uint32_t node_index,
                                 const tb_regex_node *node)
{
    const uint32_t *const nodes = (const uint32_t *)compiler->look_nodes.data;

    for (size_t index = 0; index < compiler->look_nodes.length; index++)
    {
        if (nodes[index] == node_index)
        {
            return (uint32_t)index;
        }
    }
    tb_regex_look *const look =
        (tb_regex_look *)tb_regex_vector_push(compiler->allocator, &compiler->looks);
    look->negative = node->value != 0;
    *(uint32_t *)tb_regex_vector_push(compiler->allocator, &compiler->look_nodes) = node_index;
    return (uint32_t)(compiler->look_nodes.length - 1);
}

static tb_regex_result tb_regex_compile_node(tb_regex_compiler *compiler, uint32_t index);

static tb_regex_result tb_regex_compile_alternate(tb_regex_compiler *compiler,
                                                  const tb_regex_node *node)
{
    /* The jumps to the end, chained through their targets until patched. */
    uint32_t pending = TB_REGEX_NO_CODE_POINT;
    tb_regex_result result = TB_REGEX_OK;

    for (uint32_t child = 0; child < node->child_count; child++)
    {
        const bool last = child + 1 == node->child_count;
        uint32_t split = 0;
        uint32_t jump = 0;

        if (!last)
        {
            result = tb_regex_emit(compiler, node, TB_REGEX_OP_SPLIT, 0, 0, &split);
            if (result != TB_REGEX_OK)
            {
                return result;
            }
            tb_regex_compiler_at(compiler, split)->x = split + 1;
        }
        result = tb_regex_compile_node(compiler, tb_regex_compiler_child(compiler, node, child));
        if (result != TB_REGEX_OK)
        {
            return result;
        }
        if (!last)
        {
            result = tb_regex_emit(compiler, node, TB_REGEX_OP_JUMP, pending, 0, &jump);
            if (result != TB_REGEX_OK)
            {
                return result;
            }
            pending = jump;
            tb_regex_compiler_at(compiler, split)->y = tb_regex_compiler_pc(compiler);
        }
    }
    const uint32_t end = tb_regex_compiler_pc(compiler);
    while (pending != TB_REGEX_NO_CODE_POINT)
    {
        tb_regex_instruction *const jump = tb_regex_compiler_at(compiler, pending);

        pending = jump->x;
        jump->x = end;
    }
    return TB_REGEX_OK;
}

/* A split whose preferred way goes on to `next` for a greedy repetition, and
 * the other way for a lazy one. */
static void tb_regex_set_split(tb_regex_compiler *compiler, uint32_t split, bool greedy,
                               uint32_t again, uint32_t out)
{
    tb_regex_instruction *const instruction = tb_regex_compiler_at(compiler, split);

    if (greedy)
    {
        instruction->x = again;
        instruction->y = out;
        return;
    }
    instruction->x = out;
    instruction->y = again;
}

static tb_regex_result tb_regex_compile_repeat(tb_regex_compiler *compiler,
                                               const tb_regex_node *node)
{
    const uint32_t child = tb_regex_compiler_child(compiler, node, 0);
    const bool unbounded = node->maximum == TB_REGEX_UNBOUNDED_COUNT;
    const bool written_out = node->minimum > 1 || (!unbounded && node->maximum > 1);
    const tb_regex_node *const saved_culprit = compiler->culprit;
    tb_regex_result result = TB_REGEX_OK;
    uint32_t split = 0;

    if (written_out && compiler->culprit == NULL)
    {
        compiler->culprit = node;
    }
    if (unbounded && node->minimum == 0)
    {
        /* x* is (?:x+)?: split L, out; L: body; split L, out; out. The body is
         * entered once before the loop is tested, so that a body that matches
         * the empty text still sets its groups, as Perl's (a*)* does on "b". */
        uint32_t loop_split = 0;

        result = tb_regex_emit(compiler, node, TB_REGEX_OP_SPLIT, 0, 0, &split);
        if (result == TB_REGEX_OK)
        {
            result = tb_regex_compile_node(compiler, child);
        }
        if (result == TB_REGEX_OK)
        {
            result = tb_regex_emit(compiler, node, TB_REGEX_OP_SPLIT, 0, 0, &loop_split);
        }
        if (result == TB_REGEX_OK)
        {
            const uint32_t out = tb_regex_compiler_pc(compiler);

            tb_regex_set_split(compiler, split, node->greedy, split + 1, out);
            tb_regex_set_split(compiler, loop_split, node->greedy, split + 1, out);
        }
        compiler->culprit = saved_culprit;
        return result;
    }
    const uint32_t required = unbounded ? node->minimum - 1 : node->minimum;
    for (uint32_t copy = 0; copy < required && result == TB_REGEX_OK; copy++)
    {
        result = tb_regex_compile_node(compiler, child);
    }
    if (result != TB_REGEX_OK)
    {
        compiler->culprit = saved_culprit;
        return result;
    }
    if (unbounded)
    {
        /* L: body; split L, out; out: */
        const uint32_t loop = tb_regex_compiler_pc(compiler);

        result = tb_regex_compile_node(compiler, child);
        if (result == TB_REGEX_OK)
        {
            result = tb_regex_emit(compiler, node, TB_REGEX_OP_SPLIT, 0, 0, &split);
        }
        if (result == TB_REGEX_OK)
        {
            tb_regex_set_split(compiler, split, node->greedy, loop, split + 1);
        }
        compiler->culprit = saved_culprit;
        return result;
    }
    /* The optional copies, each tried only after the one before matched:
     * split body, out; body; split body, out; body; out: */
    uint32_t pending = TB_REGEX_NO_CODE_POINT;
    for (uint32_t copy = node->minimum; copy < node->maximum && result == TB_REGEX_OK; copy++)
    {
        result = tb_regex_emit(compiler, node, TB_REGEX_OP_SPLIT, 0, 0, &split);
        if (result == TB_REGEX_OK)
        {
            /* The way out is chained through until the end is known. */
            tb_regex_set_split(compiler, split, node->greedy, split + 1, pending);
            pending = split;
            result = tb_regex_compile_node(compiler, child);
        }
    }
    const uint32_t out = tb_regex_compiler_pc(compiler);
    while (result == TB_REGEX_OK && pending != TB_REGEX_NO_CODE_POINT)
    {
        tb_regex_instruction *const instruction = tb_regex_compiler_at(compiler, pending);
        uint32_t *const way_out = node->greedy ? &instruction->y : &instruction->x;

        pending = *way_out;
        *way_out = out;
    }
    compiler->culprit = saved_culprit;
    return result;
}

static tb_regex_result tb_regex_compile_node(tb_regex_compiler *compiler, uint32_t index)
{
    const tb_regex_node *const node = tb_regex_compiler_node(compiler, index);
    tb_regex_result result = TB_REGEX_OK;

    switch (node->kind)
    {
    case TB_REGEX_NODE_EMPTY:
        return TB_REGEX_OK;
    case TB_REGEX_NODE_CHAR:
        return tb_regex_emit(compiler, node, TB_REGEX_OP_CHAR, node->value, 0, NULL);
    case TB_REGEX_NODE_CLASS:
        return tb_regex_emit(compiler, node, TB_REGEX_OP_CLASS, node->value, 0, NULL);
    case TB_REGEX_NODE_ANY:
        return tb_regex_emit(compiler, node, TB_REGEX_OP_ANY, 0, 0, NULL);
    case TB_REGEX_NODE_ANY_BUT_NEWLINE:
        return tb_regex_emit(compiler, node, TB_REGEX_OP_ANY_BUT_NEWLINE, 0, 0, NULL);
    case TB_REGEX_NODE_CONCAT:
        for (uint32_t child = 0; child < node->child_count && result == TB_REGEX_OK; child++)
        {
            result =
                tb_regex_compile_node(compiler, tb_regex_compiler_child(compiler, node, child));
        }
        return result;
    case TB_REGEX_NODE_ALTERNATE:
        return tb_regex_compile_alternate(compiler, node);
    case TB_REGEX_NODE_REPEAT:
        return tb_regex_compile_repeat(compiler, node);
    case TB_REGEX_NODE_CAPTURE:
        result = tb_regex_emit(compiler, node, TB_REGEX_OP_SAVE, node->value * 2, 0, NULL);
        if (result == TB_REGEX_OK)
        {
            result = tb_regex_compile_node(compiler, tb_regex_compiler_child(compiler, node, 0));
        }
        if (result == TB_REGEX_OK)
        {
            result = tb_regex_emit(compiler, node, TB_REGEX_OP_SAVE, node->value * 2 + 1, 0, NULL);
        }
        return result;
    case TB_REGEX_NODE_ASSERT:
        return tb_regex_emit(compiler, node, TB_REGEX_OP_ASSERT, node->value, 0, NULL);
    case TB_REGEX_NODE_LOOK:
        return tb_regex_emit(compiler, node, TB_REGEX_OP_LOOK,
                             tb_regex_look_of(compiler, index, node), 0, NULL);
    }
    return TB_REGEX_OK;
}

/* ---------------------------------------------------------------------------
 * What lets a search skip ahead.
 * ------------------------------------------------------------------------- */

/* The first node a match must go through, inside captures and sequences. */
static const tb_regex_node *tb_regex_first_node(const tb_regex_parsed *parsed, uint32_t index)
{
    const tb_regex_node *node = (const tb_regex_node *)parsed->nodes.data + index;

    while ((node->kind == TB_REGEX_NODE_CONCAT || node->kind == TB_REGEX_NODE_CAPTURE) &&
           node->child_count > 0)
    {
        const uint32_t child = ((const uint32_t *)parsed->children.data)[node->first_child];

        node = (const tb_regex_node *)parsed->nodes.data + child;
    }
    return node;
}

/* The characters a pattern made of characters alone matches: the pattern
 * itself, or the characters a sequence begins with. Appends their UTF-8 to
 * `bytes`, and says whether that is all the pattern is. */
static void tb_regex_literal_prefix(tb_regex_compiler *compiler, tb_regex_vector *bytes,
                                    bool *whole)
{
    const tb_regex_parsed *const parsed = compiler->parsed;
    const tb_regex_node *const root = (const tb_regex_node *)parsed->nodes.data + parsed->root;
    const uint32_t *children = &parsed->root;
    uint32_t count = 1;

    *whole = false;
    if (root->kind == TB_REGEX_NODE_CONCAT)
    {
        children = (const uint32_t *)parsed->children.data + root->first_child;
        count = root->child_count;
    }
    uint32_t taken = 0;
    while (taken < count)
    {
        const tb_regex_node *const node =
            (const tb_regex_node *)parsed->nodes.data + children[taken];
        char encoded[4] = {0};

        if (node->kind != TB_REGEX_NODE_CHAR)
        {
            break;
        }
        const size_t width = tb_utf8_encode(node->value, encoded, sizeof(encoded));
        for (size_t index = 0; index < width; index++)
        {
            *(char *)tb_regex_vector_push(compiler->allocator, bytes) = encoded[index];
        }
        taken++;
    }
    *whole = taken == count && taken > 0;
}

/* Marks the first bytes of the UTF-8 of every code point in a range. */
static void tb_regex_mark_lead_bytes(bool first_bytes[256], uint32_t first, uint32_t last)
{
    static const struct
    {
        uint32_t first;
        uint32_t last;
        unsigned shift;
        unsigned lead;
    } widths[] = {
        {0x0, 0x7F, 0, 0x00},
        {0x80, 0x7FF, 6, 0xC0},
        {0x800, 0xFFFF, 12, 0xE0},
        {0x10000, 0x10FFFF, 18, 0xF0},
    };

    for (size_t width = 0; width < sizeof(widths) / sizeof(widths[0]); width++)
    {
        const uint32_t low = first > widths[width].first ? first : widths[width].first;
        const uint32_t high = last < widths[width].last ? last : widths[width].last;

        if (low > high)
        {
            continue;
        }
        const unsigned low_lead = widths[width].lead | (unsigned)(low >> widths[width].shift);
        const unsigned high_lead = widths[width].lead | (unsigned)(high >> widths[width].shift);
        for (unsigned byte = low_lead; byte <= high_lead; byte++)
        {
            first_bytes[byte] = true;
        }
    }
}

/* Works out the bytes a match can begin with, from the instructions a
 * search's first step can reach. A pattern that can match the empty text
 * can begin anywhere, and has none. */
static void tb_regex_find_first_bytes(const tb_allocator *allocator, tb_regex *regex)
{
    uint32_t *stack = (uint32_t *)tb_allocator_alloc(
        allocator, regex->program_length * sizeof(uint32_t) * 2 + sizeof(uint32_t),
        TB_ALIGN_OF(uint32_t));
    bool *visited = (bool *)tb_allocator_calloc(allocator, regex->program_length, sizeof(bool),
                                                TB_ALIGN_OF(bool));
    size_t depth = 0;
    bool known = true;

    memset(regex->first_bytes, 0, sizeof(regex->first_bytes));
    stack[depth++] = 0;
    while (depth > 0 && known)
    {
        const uint32_t pc = stack[--depth];

        if (visited[pc])
        {
            continue;
        }
        visited[pc] = true;
        const tb_regex_instruction instruction = regex->program[pc];
        switch ((tb_regex_op)instruction.op)
        {
        case TB_REGEX_OP_CHAR:
            tb_regex_mark_lead_bytes(regex->first_bytes, instruction.x, instruction.x);
            break;
        case TB_REGEX_OP_CLASS: {
            const tb_regex_class *const class_entry = &regex->classes[instruction.x];

            for (uint32_t range = 0; range < class_entry->range_count; range++)
            {
                const tb_unicode_range r = regex->ranges[class_entry->first_range + range];

                tb_regex_mark_lead_bytes(regex->first_bytes, r.first, r.last);
            }
            break;
        }
        case TB_REGEX_OP_ANY:
        case TB_REGEX_OP_ANY_BUT_NEWLINE:
            tb_regex_mark_lead_bytes(regex->first_bytes, 0, TB_REGEX_MAX_CODE_POINT);
            if (instruction.op == TB_REGEX_OP_ANY_BUT_NEWLINE)
            {
                regex->first_bytes['\n'] = false;
            }
            break;
        case TB_REGEX_OP_SPLIT:
            stack[depth++] = instruction.y;
            stack[depth++] = instruction.x;
            break;
        case TB_REGEX_OP_JUMP:
            stack[depth++] = instruction.x;
            break;
        case TB_REGEX_OP_SAVE:
        case TB_REGEX_OP_ASSERT:
        case TB_REGEX_OP_LOOK:
            stack[depth++] = pc + 1;
            break;
        case TB_REGEX_OP_MATCH:
            known = false;
            break;
        }
    }
    regex->first_bytes_known = known;
    regex->first_byte_count = 0;
    for (size_t byte = 0; byte < 256 && known; byte++)
    {
        if (regex->first_bytes[byte])
        {
            regex->first_byte = (unsigned char)byte;
            regex->first_byte_count++;
        }
    }
    tb_allocator_free(allocator, visited, regex->program_length * sizeof(bool), TB_ALIGN_OF(bool));
    tb_allocator_free(allocator, stack,
                      regex->program_length * sizeof(uint32_t) * 2 + sizeof(uint32_t),
                      TB_ALIGN_OF(uint32_t));
}

/* ---------------------------------------------------------------------------
 * The whole.
 * ------------------------------------------------------------------------- */

/* Copies a vector's elements into an allocation of their exact size, or
 * returns NULL for none. */
static void *tb_regex_exact_copy(const tb_allocator *allocator, const tb_regex_vector *vector)
{
    void *copy = NULL;

    if (vector->length == 0)
    {
        return NULL;
    }
    copy = tb_allocator_alloc(allocator, vector->length * vector->element_size, TB_REGEX_ALIGNMENT);
    memcpy(copy, vector->data, vector->length * vector->element_size);
    return copy;
}

static void tb_regex_make_classes(const tb_regex_parsed *parsed, tb_regex *regex)
{
    const tb_regex_class_ranges *const classes =
        (const tb_regex_class_ranges *)parsed->classes.data;

    regex->class_count = parsed->classes.length;
    if (regex->class_count == 0)
    {
        return;
    }
    regex->classes = (tb_regex_class *)tb_allocator_calloc(
        &regex->allocator, regex->class_count, sizeof(tb_regex_class), TB_ALIGN_OF(tb_regex_class));
    for (size_t index = 0; index < regex->class_count; index++)
    {
        tb_regex_class *const class_entry = &regex->classes[index];

        class_entry->first_range = classes[index].first_range;
        class_entry->range_count = classes[index].range_count;
        for (uint32_t range = 0; range < class_entry->range_count; range++)
        {
            const tb_unicode_range r = regex->ranges[class_entry->first_range + range];

            for (uint32_t code_point = r.first; code_point <= r.last && code_point < 128;
                 code_point++)
            {
                class_entry->ascii[code_point / 32] |= UINT32_C(1) << (code_point % 32);
            }
        }
    }
}

tb_regex_result tb_regex_compile_program(const tb_regex_parsed *parsed, size_t limit,
                                         tb_regex *regex, tb_regex_error *error)
{
    const tb_regex_node *first = NULL;
    tb_regex_compiler compiler = {0};
    tb_regex_vector prefix = {0};
    bool literal = false;
    tb_regex_result result = TB_REGEX_OK;

    TB_ASSERT(parsed != NULL && regex != NULL);
    compiler.allocator = &regex->allocator;
    compiler.parsed = parsed;
    compiler.program.element_size = sizeof(tb_regex_instruction);
    compiler.looks.element_size = sizeof(tb_regex_look);
    compiler.look_nodes.element_size = sizeof(uint32_t);
    compiler.limit = limit;
    compiler.error = error;
    prefix.element_size = 1;

    /* save 0; the pattern; save 1; match; then each lookahead and a match. */
    result = tb_regex_emit(&compiler, tb_regex_compiler_node(&compiler, parsed->root),
                           TB_REGEX_OP_SAVE, 0, 0, NULL);
    if (result == TB_REGEX_OK)
    {
        result = tb_regex_compile_node(&compiler, parsed->root);
    }
    if (result == TB_REGEX_OK)
    {
        result = tb_regex_emit(&compiler, tb_regex_compiler_node(&compiler, parsed->root),
                               TB_REGEX_OP_SAVE, 1, 0, NULL);
    }
    if (result == TB_REGEX_OK)
    {
        result = tb_regex_emit(&compiler, tb_regex_compiler_node(&compiler, parsed->root),
                               TB_REGEX_OP_MATCH, 0, 0, NULL);
    }
    /* Lookaheads are compiled after the pattern, so a lookahead met while
     * compiling one is added to the end of the list as it goes. */
    for (size_t look = 0; look < compiler.looks.length && result == TB_REGEX_OK; look++)
    {
        const uint32_t node_index = ((const uint32_t *)compiler.look_nodes.data)[look];
        const tb_regex_node *const node = tb_regex_compiler_node(&compiler, node_index);

        ((tb_regex_look *)compiler.looks.data)[look].start = tb_regex_compiler_pc(&compiler);
        result = tb_regex_compile_node(&compiler, tb_regex_compiler_child(&compiler, node, 0));
        if (result == TB_REGEX_OK)
        {
            result = tb_regex_emit(&compiler, node, TB_REGEX_OP_MATCH, 0, 0, NULL);
        }
    }
    if (result != TB_REGEX_OK)
    {
        goto cleanup;
    }

    regex->program_length = compiler.program.length;
    regex->program =
        (tb_regex_instruction *)tb_regex_exact_copy(&regex->allocator, &compiler.program);
    regex->range_count = parsed->ranges.length;
    regex->ranges = (tb_unicode_range *)tb_regex_exact_copy(&regex->allocator, &parsed->ranges);
    tb_regex_make_classes(parsed, regex);
    regex->look_count = compiler.looks.length;
    regex->looks = (tb_regex_look *)tb_regex_exact_copy(&regex->allocator, &compiler.looks);
    regex->word_class = parsed->word_class;

    first = tb_regex_first_node(parsed, parsed->root);
    regex->anchored =
        first->kind == TB_REGEX_NODE_ASSERT && first->value == (uint32_t)TB_REGEX_ASSERT_TEXT_START;
    tb_regex_literal_prefix(&compiler, &prefix, &literal);
    regex->literal = literal && parsed->group_count == 1;
    regex->prefix_length = prefix.length;
    regex->prefix = (char *)tb_regex_exact_copy(&regex->allocator, &prefix);
    tb_regex_find_first_bytes(&regex->allocator, regex);

cleanup:
    tb_regex_vector_release(&regex->allocator, &prefix);
    tb_regex_vector_release(&regex->allocator, &compiler.program);
    tb_regex_vector_release(&regex->allocator, &compiler.looks);
    tb_regex_vector_release(&regex->allocator, &compiler.look_nodes);
    return result;
}
