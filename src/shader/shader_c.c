#include "shader_c.h"

#include "shader_c_text.h"
#include "shader_intrinsics.h"
#include "shader_methods.h"
#include "shader_uniform.h"

#include "badger/fmt.h"
#include "badger/str.h"

#include <string.h>

/* Every lane. */
#define ALL_LANES TB_C_NONE
/* The registers a draw's constants are at: b0, its push constants, and b1 and b2. */
#define CONSTANT_BUFFERS 3u
/* The most resources and samplers one shader takes from the heaps. */
#define MAX_SLOTS 32u
#define ONE 0x3f800000u
#define INFINITE 0x7f800000u
#define REGISTER_BYTES 16u

/* A local, a static global or a function's result: its leaves, which are the
 * scalars it is made of, a matrix's row by row. */
typedef struct storage
{
    uint32_t type;
    uint32_t count;
    uint32_t array;      /* the array that holds them, where an index is computed; else NONE */
    uint32_t *variables; /* else one each */
    uint32_t *known;     /* the value each has now, where that is one in scope; else NONE */
} storage;

/* Where a pointer points: to leaves of a storage, or into a constant buffer. */
typedef struct place
{
    storage *in; /* NULL for a constant buffer */
    uint32_t leaf;
    uint32_t moved; /* leaves, or bytes, further, computed; NONE for none */
    /* A constant buffer's. */
    const tb_shader_constant_buffer *buffer;
    uint32_t slot;
    uint32_t bytes;
    size_t variable; /* the layout's variable, or SIZE_MAX for the whole buffer */
    uint32_t step;   /* bytes from one component of a vector to the next */
} place;

/* What an expression is: a value's leaves, or a place. */
typedef struct result
{
    uint32_t *leaves;
    place *at;
} result;

/* A loop being written: the lanes that left it, and those done with this turn. */
typedef struct loop
{
    struct loop *outer;
    uint32_t broke;
    uint32_t continued;
} loop;

/* A function being written, where it is called. */
typedef struct frame
{
    struct frame *caller;
    const tb_shader_form_function *function;
    result *results;   /* of its expressions */
    result *arguments; /* what it is passed */
    storage *locals;
    storage returns;
    uint32_t returned; /* the lanes that returned; NONE where that is only at its end */
    struct loop *loop;
} frame;

/* A leaf whose known value was found since some point. */
typedef struct change
{
    storage *in;
    uint32_t leaf;
} change;

typedef struct heap_slot
{
    bool sampler;
    uint32_t buffer;
    uint32_t offset;
} heap_slot;

typedef struct writer
{
    const tb_shader_form *form;
    tb_shader_hlsl_request request; /* what tb_shader_uniform_index() reads */
    tb_allocator allocator;
    tb_c_text text;
    storage *globals;
    struct frame *frame;
    uint32_t mask; /* the lanes that run */
    uint32_t discarded;
    tb_array *changes; /* change */
    heap_slot slots[MAX_SLOTS];
    uint32_t slot_count;
    tb_shader_location location;
    const char *reason;
} writer;

/* Lanes of zeros, which is also a set of no lanes. */
static const tb_c_expression no_lanes = {"tb_lanes_bits(0u)", {0}, 0};

static void fail(writer *w, const char *reason)
{
    if (w->reason == NULL)
    {
        w->reason = reason;
    }
}

static void *make(writer *w, size_t count, size_t size)
{
    return tb_allocator_calloc(&w->allocator, count == 0 ? 1 : count, size, TB_ALIGN_OF(uint64_t));
}

static const tb_shader_form_type *type_at(const writer *w, uint32_t type)
{
    return tb_shader_form_type_at(w->form, type);
}

static const tb_shader_form_expression *expression_at(const writer *w, uint32_t index)
{
    return tb_shader_form_expression_at(w->frame->function, index);
}

static const tb_shader_form_type *type_of(const writer *w, uint32_t expression)
{
    return type_at(w, expression_at(w, expression)->type);
}

static uint32_t operand(const writer *w, uint32_t first, uint32_t index)
{
    return tb_shader_form_operand_at(w->frame->function, first + index);
}

/* The leaves of operand `index` of an operand list. */
static const uint32_t *operand_leaves(const writer *w, uint32_t first, uint32_t index)
{
    return w->frame->results[operand(w, first, index)].leaves;
}

/* How many scalars a value of a type is. */
static uint32_t leaves_of(const writer *w, uint32_t index)
{
    const tb_shader_form_type *const type = type_at(w, index);
    uint32_t count = 0;

    switch (type->kind)
    {
    case TB_SHADER_FORM_SCALAR:
    case TB_SHADER_FORM_RESOURCE:
        return 1;
    case TB_SHADER_FORM_VECTOR:
        return type->columns;
    case TB_SHADER_FORM_MATRIX:
        return type->rows * type->columns;
    case TB_SHADER_FORM_ARRAY:
        return type->length * leaves_of(w, type->element);
    case TB_SHADER_FORM_STRUCT:
        for (uint32_t member = 0; member < type->member_count; member++)
        {
            count +=
                leaves_of(w, tb_shader_form_member_at(w->form, type->first_member + member)->type);
        }
        return count;
    case TB_SHADER_FORM_VOID:
    case TB_SHADER_FORM_STRING:
    default:
        return 0;
    }
}

/* The leaf an element or a member of a type begins at. */
static uint32_t leaf_of(const writer *w, uint32_t whole, uint32_t index)
{
    const tb_shader_form_type *const type = type_at(w, whole);
    uint32_t leaf = 0;

    if (type->kind == TB_SHADER_FORM_STRUCT)
    {
        for (uint32_t member = 0; member < index; member++)
        {
            leaf +=
                leaves_of(w, tb_shader_form_member_at(w->form, type->first_member + member)->type);
        }
        return leaf;
    }
    if (type->kind == TB_SHADER_FORM_ARRAY)
    {
        return index * leaves_of(w, type->element);
    }
    return index * (type->kind == TB_SHADER_FORM_MATRIX ? type->columns : 1u);
}

/* How many elements a type is indexed by. */
static uint32_t length_of_type(const tb_shader_form_type *type)
{
    if (type->kind == TB_SHADER_FORM_ARRAY)
    {
        return type->length;
    }
    return type->kind == TB_SHADER_FORM_MATRIX ? type->rows : type->columns;
}

/* What a component is to arithmetic: 'f', 'i', 'u' or 'b'; fails for one of
 * another size than 32 bits. */
static char letter_of(writer *w, const tb_shader_form_type *type)
{
    switch (type->scalar)
    {
    case TB_SHADER_SCALAR_FLOAT:
        return 'f';
    case TB_SHADER_SCALAR_INT:
        return 'i';
    case TB_SHADER_SCALAR_UINT:
        return 'u';
    case TB_SHADER_SCALAR_BOOL:
        return 'b';
    case TB_SHADER_SCALAR_INT16:
    case TB_SHADER_SCALAR_UINT16:
    case TB_SHADER_SCALAR_INT64:
    case TB_SHADER_SCALAR_UINT64:
    case TB_SHADER_SCALAR_MIN16INT:
    case TB_SHADER_SCALAR_MIN16UINT:
    case TB_SHADER_SCALAR_MIN16FLOAT:
    case TB_SHADER_SCALAR_HALF:
    case TB_SHADER_SCALAR_DOUBLE:
    case TB_SHADER_SCALAR_LITERAL_INT:
    case TB_SHADER_SCALAR_LITERAL_FLOAT:
    default:
        fail(w, "C output has values of 32 bits only");
        return 'f';
    }
}

/* ---------------------------------------------------------------------------
 * Arithmetic on lanes.
 * ------------------------------------------------------------------------- */

static uint32_t constant(writer *w, float number)
{
    uint32_t bits = 0;

    memcpy(&bits, &number, sizeof(bits));
    return tb_c_literal(&w->text, bits);
}

static uint32_t zero(writer *w)
{
    return tb_c_literal(&w->text, 0);
}

static uint32_t call1(writer *w, const char *name, uint32_t a)
{
    return tb_c_call(&w->text, name, &a, 1);
}

static uint32_t call2(writer *w, const char *name, uint32_t a, uint32_t b)
{
    const uint32_t given[] = {a, b};
    return tb_c_call(&w->text, name, given, 2);
}

static uint32_t call3(writer *w, const char *name, uint32_t a, uint32_t b, uint32_t c)
{
    const uint32_t given[] = {a, b, c};
    return tb_c_call(&w->text, name, given, 3);
}

/* A lane operation of a kind of component: `tb_lanes_add_f`. */
static const char *lane_name(writer *w, const char *operation, char letter)
{
    return tb_fmt_string(&w->allocator, "tb_lanes_%s_%c", operation, letter);
}

static uint32_t add(writer *w, uint32_t a, uint32_t b)
{
    return call2(w, "tb_lanes_add_f", a, b);
}

static uint32_t subtract(writer *w, uint32_t a, uint32_t b)
{
    return call2(w, "tb_lanes_sub_f", a, b);
}

static uint32_t multiply(writer *w, uint32_t a, uint32_t b)
{
    return call2(w, "tb_lanes_mul_f", a, b);
}

static uint32_t invert(writer *w, uint32_t bits)
{
    return call1(w, "tb_lanes_not", bits);
}

/* The lanes of two sets. */
static uint32_t both(writer *w, uint32_t a, uint32_t b)
{
    return a == ALL_LANES ? b : call2(w, "tb_lanes_and", a, b);
}

/* Whether each lane is not zero. */
static uint32_t is_set(writer *w, char letter, uint32_t value)
{
    if (letter == 'b')
    {
        return value;
    }
    return call2(w, letter == 'f' ? "tb_lanes_ne_f" : "tb_lanes_ne_i", value, zero(w));
}

/* The sum of the products of two lists of leaves, the second's `step` apart. */
static uint32_t dot(writer *w, const uint32_t *a, const uint32_t *b, uint32_t step, uint32_t count)
{
    uint32_t sum = multiply(w, a[0], b[0]);

    for (uint32_t index = 1; index < count; index++)
    {
        sum = add(w, sum, multiply(w, a[index], b[(size_t)index * step]));
    }
    return sum;
}

/* The lanes that run, as a value. */
static uint32_t running_lanes(writer *w)
{
    return w->mask == ALL_LANES ? tb_c_literal(&w->text, UINT32_MAX) : w->mask;
}

/* ---------------------------------------------------------------------------
 * Storage.
 * ------------------------------------------------------------------------- */

static void storage_init(writer *w, storage *made, uint32_t type, bool indexed)
{
    made->type = type;
    made->count = leaves_of(w, type);
    made->array = indexed ? tb_c_variable(&w->text, made->count) : TB_C_NONE;
    made->variables = (uint32_t *)make(w, made->count, sizeof(uint32_t));
    made->known = (uint32_t *)make(w, made->count, sizeof(uint32_t));
    for (uint32_t leaf = 0; leaf < made->count; leaf++)
    {
        made->variables[leaf] = indexed ? TB_C_NONE : tb_c_variable(&w->text, 0);
        made->known[leaf] = TB_C_NONE;
    }
}

/* Whether what is stored is a resource, which no variable holds: it is known as
 * the shader is compiled, or not at all. */
static bool holds_resource(const writer *w, uint32_t type)
{
    return type_at(w, type)->kind == TB_SHADER_FORM_RESOURCE;
}

/* Keep the value a leaf has now. */
static void know(writer *w, storage *in, uint32_t leaf, uint32_t value)
{
    const change made = {in, leaf};

    in->known[leaf] = value;
    (void)tb_array_push(w->changes, &made);
}

/* Forget each value found since `mark`: it is of a block that ended, or not what
 * lanes that came another way have. */
static void forget_since(const writer *w, size_t mark)
{
    for (size_t index = mark; index < tb_array_length(w->changes); index++)
    {
        const change *const made = TB_ARRAY_AT(w->changes, change, index);
        made->in->known[made->leaf] = TB_C_NONE;
    }
}

static void forget(const storage *in)
{
    for (uint32_t leaf = 0; leaf < in->count; leaf++)
    {
        in->known[leaf] = TB_C_NONE;
    }
}

static uint32_t read_leaf(writer *w, storage *from, uint32_t leaf)
{
    const uint32_t variable = from->variables[leaf];

    if (from->known[leaf] == TB_C_NONE)
    {
        const tb_c_expression says = {tb_c_name(&w->text, variable), {variable}, 1};
        know(w, from, leaf, tb_c_define(&w->text, &says));
    }
    return from->known[leaf];
}

static uint32_t read_indexed(writer *w, const storage *from, uint32_t leaf, uint32_t moved)
{
    tb_c_expression says = {.uses = {from->array, moved}, .use_count = 1};
    const char *const name = tb_c_name(&w->text, from->array);

    if (moved == TB_C_NONE)
    {
        says.text = tb_fmt_string(&w->allocator, "%s[%u]", name, leaf);
        return tb_c_define(&w->text, &says);
    }
    says.use_count = 2;
    says.text = tb_fmt_string(&w->allocator, "tb_lanes_pick(%s + %u, %uu, %s)", name, leaf,
                              from->count - leaf, tb_c_name(&w->text, moved));
    return tb_c_define(&w->text, &says);
}

/* Give a leaf a value in the lanes that run. */
static void write_leaf(writer *w, storage *to, uint32_t leaf, uint32_t value)
{
    const uint32_t mixed =
        w->mask == ALL_LANES ? value
                             : call3(w, "tb_lanes_select", w->mask, value, read_leaf(w, to, leaf));
    const tb_c_expression says = {tb_c_name(&w->text, mixed), {mixed}, 1};

    tb_c_assign(&w->text, to->variables[leaf], &says);
    know(w, to, leaf, mixed);
}

static void write_indexed(writer *w, const storage *to, uint32_t leaf, uint32_t moved,
                          uint32_t value)
{
    const char *const name = tb_c_name(&w->text, to->array);
    tb_c_expression says = {.uses = {value}, .use_count = 1};

    if (moved == TB_C_NONE && w->mask == ALL_LANES)
    {
        says.text =
            tb_fmt_string(&w->allocator, "%s[%u] = %s", name, leaf, tb_c_name(&w->text, value));
        tb_c_assign(&w->text, to->array, &says);
        return;
    }
    says.uses[1] = moved == TB_C_NONE ? zero(w) : moved;
    says.uses[2] = running_lanes(w);
    says.use_count = 3;
    says.text = tb_fmt_string(&w->allocator, "tb_lanes_put(%s + %u, %uu, %s, %s, %s)", name, leaf,
                              to->count - leaf, tb_c_name(&w->text, says.uses[1]),
                              tb_c_name(&w->text, says.uses[2]), tb_c_name(&w->text, value));
    tb_c_assign(&w->text, to->array, &says);
}

static void store(writer *w, const place *to, uint32_t type, const uint32_t *leaves)
{
    const uint32_t count = leaves_of(w, type);

    if (to->in == NULL)
    {
        fail(w, "C output cannot write to a constant buffer");
        return;
    }
    for (uint32_t index = 0; index < count; index++)
    {
        const uint32_t leaf = to->leaf + index;
        if (holds_resource(w, type))
        {
            know(w, to->in, leaf, leaves[index]);
        }
        else if (to->in->array != TB_C_NONE)
        {
            write_indexed(w, to->in, leaf, to->moved, leaves[index]);
        }
        else
        {
            write_leaf(w, to->in, leaf, leaves[index]);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Constant buffers.
 * ------------------------------------------------------------------------- */

static uint32_t read_constant(writer *w, const place *from, uint32_t bytes)
{
    tb_c_expression says = {.uses = {from->moved}};

    if (from->moved == TB_C_NONE)
    {
        says.text =
            tb_fmt_string(&w->allocator, "tb_soft_constant(context, %u, %u)", from->slot, bytes);
        return tb_c_define(&w->text, &says);
    }
    says.use_count = 1;
    says.text = tb_fmt_string(&w->allocator, "tb_soft_constant_at(context, %u, %u, %s)", from->slot,
                              bytes, tb_c_name(&w->text, from->moved));
    return tb_c_define(&w->text, &says);
}

/* Step into member or element `index` of the type at a place in a constant buffer. */
static place constant_part(const writer *w, const place *whole, uint32_t whole_type, uint32_t index)
{
    const tb_shader_form_type *const type = type_at(w, whole_type);
    const bool named = whole->variable != SIZE_MAX;
    const tb_shader_variable *const layout =
        named ? &whole->buffer->variables[whole->variable] : NULL;
    place part = *whole;

    if (type->kind == TB_SHADER_FORM_STRUCT)
    {
        /* A struct's members are laid out for its first element: offsets from
         * where that element starts carry to any. */
        part.variable = named ? (size_t)layout->first_member + index : index;
        part.bytes += part.buffer->variables[part.variable].offset;
        part.bytes -= named ? layout->offset : 0u;
    }
    else if (type->kind == TB_SHADER_FORM_ARRAY && named)
    {
        part.bytes += index * layout->stride;
    }
    else if (type->kind == TB_SHADER_FORM_MATRIX && named)
    {
        const bool rows = layout->variable_class == TB_SHADER_VARIABLE_MATRIX_ROWS;
        part.bytes += index * (rows ? REGISTER_BYTES : 4u);
        part.step = rows ? 4u : REGISTER_BYTES;
    }
    else
    {
        part.bytes += index * part.step;
    }
    return part;
}

/* Read all the leaves of a type at a place in a constant buffer; returns where the
 * next go. */
static uint32_t *load_constants(writer *w, const place *from, uint32_t type, uint32_t *into)
{
    const tb_shader_form_type *const what = type_at(w, type);
    uint32_t parts = 0;

    if (what->kind == TB_SHADER_FORM_SCALAR || what->kind == TB_SHADER_FORM_VECTOR)
    {
        const char letter = letter_of(w, what);
        for (uint32_t column = 0; column < leaves_of(w, type); column++)
        {
            const uint32_t bits = read_constant(w, from, from->bytes + column * from->step);
            /* A buffer's bool is any number but 0. */
            into[column] = letter == 'b' ? is_set(w, 'u', bits) : bits;
        }
        return into + leaves_of(w, type);
    }
    if (what->kind == TB_SHADER_FORM_MATRIX)
    {
        for (uint32_t row = 0; row < what->rows; row++)
        {
            const place at = constant_part(w, from, type, row);
            for (uint32_t column = 0; column < what->columns; column++)
            {
                *into = read_constant(w, &at, at.bytes + column * at.step);
                into++;
            }
        }
        return into;
    }
    parts = what->kind == TB_SHADER_FORM_STRUCT ? what->member_count : what->length;
    for (uint32_t index = 0; index < parts; index++)
    {
        const place at = constant_part(w, from, type, index);
        const uint32_t inner =
            what->kind == TB_SHADER_FORM_STRUCT
                ? tb_shader_form_member_at(w->form, what->first_member + index)->type
                : what->element;
        into = load_constants(w, &at, inner, into);
    }
    return into;
}

/* ---------------------------------------------------------------------------
 * Places.
 * ------------------------------------------------------------------------- */

static result load(writer *w, const place *from, uint32_t type)
{
    const uint32_t count = leaves_of(w, type);
    const result loaded = {.leaves = (uint32_t *)make(w, count, sizeof(uint32_t))};

    if (from->in == NULL)
    {
        (void)load_constants(w, from, type, loaded.leaves);
        return loaded;
    }
    for (uint32_t index = 0; index < count; index++)
    {
        const uint32_t leaf = from->leaf + index;
        if (from->in->array != TB_C_NONE)
        {
            loaded.leaves[index] = read_indexed(w, from->in, leaf, from->moved);
        }
        else if (holds_resource(w, type) && from->in->known[leaf] == TB_C_NONE)
        {
            fail(w, "C output needs each resource known when it is compiled");
            loaded.leaves[index] = zero(w);
        }
        else
        {
            loaded.leaves[index] = read_leaf(w, from->in, leaf);
        }
    }
    return loaded;
}

static place global_place(writer *w, uint32_t index)
{
    const tb_shader_form_global *const global =
        TB_ARRAY_AT(w->form->globals, tb_shader_form_global, index);
    const tb_shader_reflection *const reflection = w->request.reflection;
    const tb_shader_binding *const binding = tb_shader_binding_named(reflection, global->name);
    place at = {.moved = TB_C_NONE, .variable = SIZE_MAX, .step = 4};

    if (global->space == TB_SHADER_FORM_PRIVATE)
    {
        at.in = &w->globals[index];
        return at;
    }
    for (size_t buffer = 0; buffer < reflection->buffer_count; buffer++)
    {
        if (tb_str_equal(reflection->buffers[buffer].name, global->name))
        {
            at.buffer = &reflection->buffers[buffer];
        }
    }
    if (global->space != TB_SHADER_FORM_UNIFORM || binding == NULL || at.buffer == NULL ||
        binding->space != 0 || binding->register_index >= CONSTANT_BUFFERS)
    {
        fail(w, "C output needs its resources from the descriptor heaps, and constants at b0 to "
                "b2");
        return at;
    }
    at.slot = binding->register_index;
    at.variable = global->typed_buffer ? 0 : SIZE_MAX;
    return at;
}

/* Where an element whose index is computed is; the index is kept within its type. */
static place moved_place(writer *w, const place *whole, uint32_t whole_type, uint32_t index)
{
    const uint32_t length = length_of_type(type_at(w, whole_type));
    uint32_t unit = leaf_of(w, whole_type, 1);
    place at = *whole;

    if (at.in == NULL)
    {
        at = constant_part(w, whole, whole_type, 0);
        unit = constant_part(w, whole, whole_type, 1).bytes - at.bytes;
    }
    const uint32_t kept =
        call2(w, "tb_lanes_min_u", index, tb_c_literal(&w->text, length == 0 ? 0 : length - 1));
    const uint32_t moved = call2(w, "tb_lanes_mul_i", kept, tb_c_literal(&w->text, unit));
    at.moved = at.moved == TB_C_NONE ? moved : call2(w, "tb_lanes_add_i", at.moved, moved);
    return at;
}

/* An element of a value by an index computed in lanes: the value is put in an
 * array first. */
static result pick_element(writer *w, const uint32_t *leaves, uint32_t whole_type, uint32_t index,
                           uint32_t type)
{
    storage *const held = (storage *)make(w, 1, sizeof(storage));
    const uint32_t mask = w->mask;
    const place start = {.in = held, .moved = TB_C_NONE};

    storage_init(w, held, whole_type, true);
    w->mask = ALL_LANES;
    for (uint32_t leaf = 0; leaf < held->count; leaf++)
    {
        write_indexed(w, held, leaf, TB_C_NONE, leaves[leaf]);
    }
    w->mask = mask;
    const place at = moved_place(w, &start, whole_type, index);
    return load(w, &at, type);
}

/* ACCESS and ACCESS_INDEX, of a place or of a value. */
static result element(writer *w, const tb_shader_form_expression *expression)
{
    const result whole = w->frame->results[expression->operands[0]];
    const uint32_t whole_type = expression_at(w, expression->operands[0])->type;
    uint32_t in_lanes = TB_C_NONE;
    uint32_t index = expression->index;
    result found = {0};

    if (expression->kind == TB_SHADER_FORM_ACCESS)
    {
        const uint32_t asked = w->frame->results[expression->operands[1]].leaves[0];
        in_lanes = tb_c_is_literal(&w->text, asked, &index) ? TB_C_NONE : asked;
    }
    if (in_lanes == TB_C_NONE && type_at(w, whole_type)->kind != TB_SHADER_FORM_STRUCT &&
        index >= length_of_type(type_at(w, whole_type)))
    {
        fail(w, "this index is past the end");
        index = 0;
    }
    if (whole.at == NULL)
    {
        if (in_lanes != TB_C_NONE)
        {
            return pick_element(w, whole.leaves, whole_type, in_lanes, expression->type);
        }
        found.leaves = whole.leaves + leaf_of(w, whole_type, index);
        return found;
    }
    found.at = (place *)make(w, 1, sizeof(place));
    if (in_lanes != TB_C_NONE)
    {
        *found.at = moved_place(w, whole.at, whole_type, in_lanes);
    }
    else if (whole.at->in == NULL)
    {
        *found.at = constant_part(w, whole.at, whole_type, index);
    }
    else
    {
        *found.at = *whole.at;
        found.at->leaf += leaf_of(w, whole_type, index);
    }
    return found;
}

/* ---------------------------------------------------------------------------
 * Resources.
 * ------------------------------------------------------------------------- */

/* The resource an index of a heap names. A draw's constants say which, so that
 * each is found once a draw. */
static uint32_t take_resource(writer *w, const tb_shader_form_expression *expression)
{
    heap_slot wanted = {.sampler = expression->index == TB_SHADER_FORM_HEAP_SAMPLER};
    uint32_t slot = 0;

    if (!tb_shader_uniform_index(&w->request, w->frame->function, expression->operands[0],
                                 &wanted.buffer, &wanted.offset))
    {
        fail(w, "C output needs resource indices that are a draw's constants");
        return zero(w);
    }
    while (slot < w->slot_count &&
           (w->slots[slot].sampler != wanted.sampler || w->slots[slot].buffer != wanted.buffer ||
            w->slots[slot].offset != wanted.offset))
    {
        slot++;
    }
    if (slot == MAX_SLOTS)
    {
        fail(w, "C output takes at most 32 resources in one shader");
        return zero(w);
    }
    w->slots[slot] = wanted;
    w->slot_count = slot == w->slot_count ? slot + 1u : w->slot_count;
    return tb_c_named(&w->text, tb_fmt_string(&w->allocator, "&context->slots[%u]", slot), true);
}

/* `buffer.Load<T>(offset)`, and Load2 to Load4: words from a byte offset. */
static void load_bytes(writer *w, uint32_t buffer, uint32_t offset, uint32_t count,
                       uint32_t *leaves)
{
    for (uint32_t first = 0; first < count; first += 4)
    {
        uint32_t words[4] = {0};
        const uint32_t at =
            first == 0 ? offset
                       : call2(w, "tb_lanes_add_i", offset, tb_c_literal(&w->text, first * 4u));
        const uint32_t where[] = {buffer, at};
        tb_c_call4(&w->text, "tb_soft_load", where, 2, words);
        for (uint32_t index = 0; index < 4 && first + index < count; index++)
        {
            leaves[first + index] = words[index];
        }
    }
}

static void sample(writer *w, const tb_shader_form_expression *expression, bool cube,
                   uint32_t values[4])
{
    static const char *const functions[2][2] = {
        {"tb_soft_sample", "tb_soft_sample_level"},
        {"tb_soft_sample_cube", "tb_soft_sample_cube_level"}};
    const uint32_t first = expression->first_operand;
    const uint32_t *const at = operand_leaves(w, first, 2);
    const bool level = expression->method == TB_SHADER_METHOD_SAMPLE_LEVEL;
    const uint32_t axes = cube ? 3u : 2u;
    uint32_t operands[8] = {operand_leaves(w, first, 0)[0], operand_leaves(w, first, 1)[0]};

    memcpy(&operands[2], at, axes * sizeof(uint32_t));
    if (expression->method == TB_SHADER_METHOD_SAMPLE_GRAD)
    {
        memcpy(&operands[4], operand_leaves(w, first, 3), 2 * sizeof(uint32_t));
        memcpy(&operands[6], operand_leaves(w, first, 4), 2 * sizeof(uint32_t));
        tb_c_call4(&w->text, "tb_soft_sample_grad", operands, 8, values);
        return;
    }
    /* A level, or how many levels to add to the one the derivatives give. */
    operands[2u + axes] = expression->operand_count == 4 ? operand_leaves(w, first, 3)[0] : zero(w);
    tb_c_call4(&w->text, functions[cube][level], operands, 3u + axes, values);
}

static result resource_method(writer *w, const tb_shader_form_expression *expression)
{
    const uint32_t first = expression->first_operand;
    const uint32_t method = expression->method;
    const uint32_t operands = expression->operand_count;
    const tb_shader_object object = type_of(w, operand(w, first, 0))->object;
    const uint32_t count = leaves_of(w, expression->type);
    const result given = {.leaves = (uint32_t *)make(w, count < 4 ? 4 : count, sizeof(uint32_t))};
    const bool flat = object == TB_SHADER_OBJECT_TEXTURE2D;
    const bool samples = (method == TB_SHADER_METHOD_SAMPLE && operands == 3) ||
                         (method == TB_SHADER_METHOD_SAMPLE_BIAS && operands == 4) ||
                         (method == TB_SHADER_METHOD_SAMPLE_LEVEL && operands == 4);
    const bool loads = method == TB_SHADER_METHOD_LOAD_BYTES || method == TB_SHADER_METHOD_LOAD2 ||
                       method == TB_SHADER_METHOD_LOAD3 || method == TB_SHADER_METHOD_LOAD4;

    if (method == TB_SHADER_METHOD_SAMPLE_GRAD && flat && operands == 5)
    {
        sample(w, expression, false, given.leaves);
        return given;
    }
    if (samples && (flat || object == TB_SHADER_OBJECT_TEXTURE_CUBE))
    {
        sample(w, expression, !flat, given.leaves);
        return given;
    }
    if (method == TB_SHADER_METHOD_LOAD_MIP && flat && operands == 2)
    {
        const uint32_t *const at = operand_leaves(w, first, 1);
        const uint32_t where[] = {operand_leaves(w, first, 0)[0], at[0], at[1], at[2]};
        tb_c_call4(&w->text, "tb_soft_texel", where, 4, given.leaves);
        return given;
    }
    if (loads && object == TB_SHADER_OBJECT_BYTE_ADDRESS_BUFFER && operands == 2 &&
        type_at(w, expression->type)->kind != TB_SHADER_FORM_MATRIX)
    {
        load_bytes(w, operand_leaves(w, first, 0)[0], operand_leaves(w, first, 1)[0], count,
                   given.leaves);
        return given;
    }
    fail(w, tb_fmt_string(&w->allocator, "C output does not support %s of this resource",
                          tb_shader_method_info_of((tb_shader_method)method)->name));
    return given;
}

/* ---------------------------------------------------------------------------
 * Intrinsics.
 * ------------------------------------------------------------------------- */

/* Those that are one operation on each component, by the name the renderer's
 * lanes have for it. A typed one has a form for each kind of component. */
static const struct
{
    tb_shader_intrinsic intrinsic;
    const char *name;
    bool typed;
} plain_intrinsics[] = {
    {TB_SHADER_INTRINSIC_ABS, "abs", true},         {TB_SHADER_INTRINSIC_MIN, "min", true},
    {TB_SHADER_INTRINSIC_MAX, "max", true},         {TB_SHADER_INTRINSIC_SQRT, "sqrt", false},
    {TB_SHADER_INTRINSIC_RSQRT, "rsqrt", false},    {TB_SHADER_INTRINSIC_RCP, "rcp", false},
    {TB_SHADER_INTRINSIC_EXP, "exp", false},        {TB_SHADER_INTRINSIC_EXP2, "exp2", false},
    {TB_SHADER_INTRINSIC_LOG, "log", false},        {TB_SHADER_INTRINSIC_LOG2, "log2", false},
    {TB_SHADER_INTRINSIC_POW, "pow", false},        {TB_SHADER_INTRINSIC_FLOOR, "floor", false},
    {TB_SHADER_INTRINSIC_CEIL, "ceil", false},      {TB_SHADER_INTRINSIC_ROUND, "round", false},
    {TB_SHADER_INTRINSIC_TRUNC, "trunc", false},    {TB_SHADER_INTRINSIC_FRAC, "frac", false},
    {TB_SHADER_INTRINSIC_FMOD, "rem", false},       {TB_SHADER_INTRINSIC_SIN, "sin", false},
    {TB_SHADER_INTRINSIC_COS, "cos", false},        {TB_SHADER_INTRINSIC_TAN, "tan", false},
    {TB_SHADER_INTRINSIC_ASIN, "asin", false},      {TB_SHADER_INTRINSIC_ACOS, "acos", false},
    {TB_SHADER_INTRINSIC_ATAN, "atan", false},      {TB_SHADER_INTRINSIC_ATAN2, "atan2", false},
    {TB_SHADER_INTRINSIC_DDX, "ddx", false},        {TB_SHADER_INTRINSIC_DDY, "ddy", false},
    {TB_SHADER_INTRINSIC_DDX_FINE, "ddx", false},   {TB_SHADER_INTRINSIC_DDY_FINE, "ddy", false},
    {TB_SHADER_INTRINSIC_DDX_COARSE, "ddx", false}, {TB_SHADER_INTRINSIC_DDY_COARSE, "ddy", false}};

static uint32_t clamp(writer *w, char letter, uint32_t value, uint32_t low, uint32_t high)
{
    const uint32_t raised = call2(w, lane_name(w, "max", letter), value, low);

    return call2(w, lane_name(w, "min", letter), raised, high);
}

static uint32_t saturate(writer *w, uint32_t value)
{
    const uint32_t none = zero(w);
    const uint32_t one = tb_c_literal(&w->text, ONE);

    return clamp(w, 'f', value, none, one);
}

/* Values are numbered as they are made, so what is made for a call is made in
 * statements of its own: a compiler takes a call's arguments in any order, and the
 * C written is to be the same wherever it is written. */

/* `smoothstep(low, high, value)`. */
static uint32_t smoothstep(writer *w, const uint32_t *a)
{
    const uint32_t along = subtract(w, a[2], a[0]);
    const uint32_t ratio = saturate(w, call2(w, "tb_lanes_div_f", along, subtract(w, a[1], a[0])));
    const uint32_t three = constant(w, 3.0f);
    const uint32_t two = constant(w, 2.0f);
    const uint32_t falling = subtract(w, three, multiply(w, two, ratio));

    return multiply(w, multiply(w, ratio, ratio), falling);
}

/* `sign`: a mask is -1, so that it is one mask less the other. */
static uint32_t sign_of(writer *w, char letter, uint32_t value)
{
    const char *const less = lane_name(w, "lt", letter);
    const uint32_t none = zero(w);
    const uint32_t below = call2(w, less, value, none);
    const uint32_t above = call2(w, less, none, value);

    return call2(w, "tb_lanes_sub_i", below, above);
}

/* `fwidth`: how far a value goes across and down a quad, together. */
static uint32_t width_of(writer *w, uint32_t value)
{
    const uint32_t across = call1(w, "tb_lanes_abs_f", call1(w, "tb_lanes_ddx_f", value));
    const uint32_t down = call1(w, "tb_lanes_abs_f", call1(w, "tb_lanes_ddy_f", value));

    return add(w, across, down);
}

/* Whether a number's size compares so to infinity's. */
static uint32_t against_infinity(writer *w, const char *compare, uint32_t value)
{
    const uint32_t infinite = tb_c_literal(&w->text, INFINITE);

    return call2(w, compare, call1(w, "tb_lanes_abs_f", value), infinite);
}

/* One component of an intrinsic that is a few operations on each; NONE for another. */
static uint32_t componentwise(writer *w, tb_shader_intrinsic intrinsic, char letter,
                              const uint32_t *a)
{
    const char bits = letter == 'f' ? 'f' : 'i';
    const uint32_t one = tb_c_literal(&w->text, ONE);

    switch ((int)intrinsic)
    {
    case TB_SHADER_INTRINSIC_SATURATE:
        return saturate(w, a[0]);
    case TB_SHADER_INTRINSIC_CLAMP:
        return clamp(w, letter, a[0], a[1], a[2]);
    case TB_SHADER_INTRINSIC_MAD:
        return call2(w, lane_name(w, "add", bits), call2(w, lane_name(w, "mul", bits), a[0], a[1]),
                     a[2]);
    case TB_SHADER_INTRINSIC_LERP:
        return add(w, a[0], multiply(w, a[2], subtract(w, a[1], a[0])));
    case TB_SHADER_INTRINSIC_STEP:
        return call2(w, "tb_lanes_and", call2(w, "tb_lanes_le_f", a[0], a[1]), one);
    case TB_SHADER_INTRINSIC_SMOOTHSTEP:
        return smoothstep(w, a);
    case TB_SHADER_INTRINSIC_FWIDTH:
        return width_of(w, a[0]);
    case TB_SHADER_INTRINSIC_SELECT:
        return call3(w, "tb_lanes_select", a[0], a[1], a[2]);
    case TB_SHADER_INTRINSIC_AND:
        return call2(w, "tb_lanes_and", a[0], a[1]);
    case TB_SHADER_INTRINSIC_OR:
        return call2(w, "tb_lanes_or", a[0], a[1]);
    case TB_SHADER_INTRINSIC_ISNAN:
        return invert(w, call2(w, "tb_lanes_eq_f", a[0], a[0]));
    case TB_SHADER_INTRINSIC_ISINF:
        return against_infinity(w, "tb_lanes_eq_f", a[0]);
    case TB_SHADER_INTRINSIC_ISFINITE:
        return against_infinity(w, "tb_lanes_lt_f", a[0]);
    case TB_SHADER_INTRINSIC_SIGN:
        return sign_of(w, letter, a[0]);
    case TB_SHADER_INTRINSIC_DEGREES:
        return multiply(w, a[0], constant(w, 57.2957795f));
    case TB_SHADER_INTRINSIC_RADIANS:
        return multiply(w, a[0], constant(w, 0.0174532925f));
    case TB_SHADER_INTRINSIC_FIRSTBITLOW:
        return call1(w, "tb_lanes_first_bit", a[0]);
    case TB_SHADER_INTRINSIC_COUNTBITS:
        return call1(w, "tb_lanes_count_bits", a[0]);
    case TB_SHADER_INTRINSIC_ASFLOAT:
    case TB_SHADER_INTRINSIC_ASINT:
    case TB_SHADER_INTRINSIC_ASUINT:
    case TB_SHADER_INTRINSIC_NON_UNIFORM_RESOURCE_INDEX:
        return a[0];
    default:
        return TB_C_NONE;
    }
}

static uint32_t length_of(writer *w, const uint32_t *vector, uint32_t count)
{
    return call1(w, "tb_lanes_sqrt_f", dot(w, vector, vector, 1, count));
}

/* `mul`, of matrices, vectors and scalars; a matrix's leaves are its rows. */
static void multiply_shapes(writer *w, uint32_t left, uint32_t right, uint32_t *into)
{
    const tb_shader_form_type *const a = type_of(w, left);
    const tb_shader_form_type *const b = type_of(w, right);
    const uint32_t *const lhs = w->frame->results[left].leaves;
    const uint32_t *const rhs = w->frame->results[right].leaves;
    const uint32_t a_count = leaves_of(w, expression_at(w, left)->type);
    const uint32_t b_count = leaves_of(w, expression_at(w, right)->type);
    /* A vector is a row on the left and a column on the right. */
    const uint32_t rows = a->kind == TB_SHADER_FORM_MATRIX ? a->rows : 1u;
    const uint32_t columns = b->kind == TB_SHADER_FORM_MATRIX ? b->columns : 1u;

    if (letter_of(w, a) != 'f')
    {
        fail(w, "C output multiplies matrices and vectors of floats only");
        memcpy(into, lhs, sizeof(*into));
        return;
    }
    if (a->kind == TB_SHADER_FORM_SCALAR || b->kind == TB_SHADER_FORM_SCALAR)
    {
        for (uint32_t index = 0; index < (a_count > b_count ? a_count : b_count); index++)
        {
            into[index] = multiply(w, lhs[a_count == 1 ? 0 : index], rhs[b_count == 1 ? 0 : index]);
        }
        return;
    }
    for (uint32_t row = 0; row < rows; row++)
    {
        for (uint32_t column = 0; column < columns; column++)
        {
            into[row * columns + column] =
                dot(w, lhs + (size_t)row * a->columns, rhs + column, columns, a->columns);
        }
    }
}

/* `all` and `any`. */
static uint32_t reduce(writer *w, const char *operation, char letter, const uint32_t *a,
                       uint32_t count)
{
    uint32_t is = is_set(w, letter, a[0]);

    for (uint32_t index = 1; index < count; index++)
    {
        is = call2(w, operation, is, is_set(w, letter, a[index]));
    }
    return is;
}

/* Those that take their arguments whole; false for another. */
static bool whole_intrinsic(writer *w, const tb_shader_form_expression *expression, uint32_t *into)
{
    const uint32_t left = operand(w, expression->first_operand, 0);
    const uint32_t right =
        expression->operand_count > 1 ? operand(w, expression->first_operand, 1) : left;
    const uint32_t *const a = w->frame->results[left].leaves;
    const uint32_t *const b = w->frame->results[right].leaves;
    const uint32_t count = leaves_of(w, expression_at(w, left)->type);
    const tb_shader_form_type *const type = type_of(w, left);
    uint32_t apart[4] = {0};
    uint32_t scale = 0;

    switch ((int)expression->intrinsic)
    {
    case TB_SHADER_INTRINSIC_DOT:
        if (letter_of(w, type) != 'f')
        {
            return false;
        }
        into[0] = dot(w, a, b, 1, count);
        return true;
    case TB_SHADER_INTRINSIC_CROSS:
        for (uint32_t index = 0; index < 3; index++)
        {
            const uint32_t next = (index + 1) % 3;
            const uint32_t last = (index + 2) % 3;
            const uint32_t ahead = multiply(w, a[next], b[last]);
            const uint32_t behind = multiply(w, a[last], b[next]);
            into[index] = subtract(w, ahead, behind);
        }
        return true;
    case TB_SHADER_INTRINSIC_LENGTH:
        into[0] = length_of(w, a, count);
        return true;
    case TB_SHADER_INTRINSIC_DISTANCE:
        for (uint32_t index = 0; index < count; index++)
        {
            apart[index] = subtract(w, a[index], b[index]);
        }
        into[0] = length_of(w, apart, count);
        return true;
    case TB_SHADER_INTRINSIC_NORMALIZE:
        scale = call1(w, "tb_lanes_rsqrt_f", dot(w, a, a, 1, count));
        for (uint32_t index = 0; index < count; index++)
        {
            into[index] = multiply(w, a[index], scale);
        }
        return true;
    case TB_SHADER_INTRINSIC_REFLECT:
        scale = constant(w, 2.0f);
        scale = multiply(w, scale, dot(w, a, b, 1, count));
        for (uint32_t index = 0; index < count; index++)
        {
            into[index] = subtract(w, a[index], multiply(w, scale, b[index]));
        }
        return true;
    case TB_SHADER_INTRINSIC_TRANSPOSE:
        for (uint32_t index = 0; index < count; index++)
        {
            const uint32_t row = index / type->columns;
            into[(index % type->columns) * type->rows + row] = a[index];
        }
        return true;
    case TB_SHADER_INTRINSIC_ALL:
        into[0] = reduce(w, "tb_lanes_and", letter_of(w, type), a, count);
        return true;
    case TB_SHADER_INTRINSIC_ANY:
        into[0] = reduce(w, "tb_lanes_or", letter_of(w, type), a, count);
        return true;
    case TB_SHADER_INTRINSIC_MUL:
        multiply_shapes(w, left, right, into);
        return true;
    default:
        return false;
    }
}

/* What the lanes call a plain intrinsic of a kind of component; NULL for another. */
static const char *plain_name(writer *w, tb_shader_intrinsic id, char letter)
{
    for (size_t index = 0; index < sizeof(plain_intrinsics) / sizeof(plain_intrinsics[0]); index++)
    {
        if (plain_intrinsics[index].intrinsic == id &&
            (plain_intrinsics[index].typed || letter == 'f'))
        {
            return lane_name(w, plain_intrinsics[index].name, letter);
        }
    }
    return NULL;
}

static result intrinsic(writer *w, const tb_shader_form_expression *expression)
{
    const uint32_t first = expression->first_operand;
    const uint32_t count = leaves_of(w, expression->type);
    const tb_shader_intrinsic id = (tb_shader_intrinsic)expression->intrinsic;
    const result given = {.leaves = (uint32_t *)make(w, count, sizeof(uint32_t))};
    const char *name = NULL;
    char letter = 'f';

    if (expression->operand_count == 0 || expression->operand_count > 3)
    {
        fail(w, tb_fmt_string(&w->allocator, "C output does not support %s",
                              tb_shader_intrinsic_info_of(id)->name));
        return given;
    }
    if (whole_intrinsic(w, expression, given.leaves))
    {
        return given;
    }
    letter = letter_of(w, type_of(w, operand(w, first, 0)));
    name = plain_name(w, id, letter);
    for (uint32_t leaf = 0; leaf < count; leaf++)
    {
        uint32_t a[3] = {0};
        for (uint32_t index = 0; index < expression->operand_count; index++)
        {
            const bool single = leaves_of(w, expression_at(w, operand(w, first, index))->type) == 1;
            a[index] = operand_leaves(w, first, index)[single ? 0 : leaf];
        }
        given.leaves[leaf] = name != NULL ? tb_c_call(&w->text, name, a, expression->operand_count)
                                          : componentwise(w, id, letter, a);
        if (given.leaves[leaf] == TB_C_NONE)
        {
            fail(w, tb_fmt_string(&w->allocator, "C output does not support %s",
                                  tb_shader_intrinsic_info_of(id)->name));
            given.leaves[leaf] = a[0];
        }
    }
    return given;
}

/* ---------------------------------------------------------------------------
 * Expressions.
 * ------------------------------------------------------------------------- */

static uint32_t literal(writer *w, const tb_shader_form_expression *expression)
{
    const char letter = letter_of(w, type_at(w, expression->type));
    const uint32_t bits = (uint32_t)expression->value.bits;

    if (letter == 'f')
    {
        return constant(w, (float)expression->value.value);
    }
    return tb_c_literal(&w->text, letter == 'b' && bits != 0 ? UINT32_MAX : bits);
}

/* One component made another kind of. */
static uint32_t convert(writer *w, char from, char to, uint32_t value)
{
    if (to == 'b')
    {
        return is_set(w, from, value);
    }
    if (from == 'b')
    {
        return call2(w, "tb_lanes_and", value, tb_c_literal(&w->text, to == 'f' ? ONE : 1u));
    }
    if ((from == 'f') == (to == 'f'))
    {
        return value; /* the same, or an integer whose sign is read otherwise */
    }
    if (from == 'f')
    {
        return call1(w, to == 'i' ? "tb_lanes_f_to_i" : "tb_lanes_f_to_u", value);
    }
    return call1(w, from == 'i' ? "tb_lanes_i_to_f" : "tb_lanes_u_to_f", value);
}

static uint32_t unary(writer *w, tb_shader_form_op op, char letter, uint32_t value)
{
    if (op != TB_SHADER_FORM_OP_NEGATE)
    {
        return invert(w, value);
    }
    return letter == 'f' ? call1(w, "tb_lanes_neg_f", value)
                         : call2(w, "tb_lanes_sub_i", zero(w), value);
}

/* Whether a is less than b, or as much where `or_equal`. */
static uint32_t less(writer *w, char letter, bool or_equal, uint32_t a, uint32_t b)
{
    if (!or_equal)
    {
        return call2(w, lane_name(w, "lt", letter), a, b);
    }
    /* Of numbers only: neither is so of what is not a number. */
    return letter == 'f' ? call2(w, "tb_lanes_le_f", a, b)
                         : invert(w, call2(w, lane_name(w, "lt", letter), b, a));
}

static uint32_t binary(writer *w, tb_shader_form_op op, char letter, uint32_t a, uint32_t b)
{
    /* Adding, multiplying and comparing for equality do not ask for a sign. */
    const char bits = letter == 'f' ? 'f' : 'i';

    switch (op)
    {
    case TB_SHADER_FORM_OP_ADD:
        return call2(w, lane_name(w, "add", bits), a, b);
    case TB_SHADER_FORM_OP_SUBTRACT:
        return call2(w, lane_name(w, "sub", bits), a, b);
    case TB_SHADER_FORM_OP_MULTIPLY:
        return call2(w, lane_name(w, "mul", bits), a, b);
    case TB_SHADER_FORM_OP_DIVIDE:
        return call2(w, lane_name(w, "div", letter), a, b);
    case TB_SHADER_FORM_OP_REMAINDER:
        return call2(w, lane_name(w, "rem", letter), a, b);
    case TB_SHADER_FORM_OP_SHIFT_LEFT:
        return call2(w, "tb_lanes_shift_left", a, b);
    case TB_SHADER_FORM_OP_SHIFT_RIGHT:
        return call2(w, lane_name(w, "shift_right", letter), a, b);
    case TB_SHADER_FORM_OP_BIT_AND:
    case TB_SHADER_FORM_OP_AND:
        return call2(w, "tb_lanes_and", a, b);
    case TB_SHADER_FORM_OP_BIT_OR:
    case TB_SHADER_FORM_OP_OR:
        return call2(w, "tb_lanes_or", a, b);
    case TB_SHADER_FORM_OP_BIT_XOR:
        return call2(w, "tb_lanes_xor", a, b);
    case TB_SHADER_FORM_OP_EQUAL:
        return call2(w, lane_name(w, "eq", bits), a, b);
    case TB_SHADER_FORM_OP_NOT_EQUAL:
        return call2(w, lane_name(w, "ne", bits), a, b);
    case TB_SHADER_FORM_OP_LESS:
        return less(w, letter, false, a, b);
    case TB_SHADER_FORM_OP_GREATER:
        return less(w, letter, false, b, a);
    case TB_SHADER_FORM_OP_LESS_EQUAL:
        return less(w, letter, true, a, b);
    case TB_SHADER_FORM_OP_GREATER_EQUAL:
        return less(w, letter, true, b, a);
    case TB_SHADER_FORM_OP_NONE:
    case TB_SHADER_FORM_OP_NEGATE:
    case TB_SHADER_FORM_OP_NOT:
    case TB_SHADER_FORM_OP_BIT_NOT:
    default:
        fail(w, "C output does not support this operator");
        return a;
    }
}

/* An expression that is computed component by component from its operands. */
static result by_component(writer *w, const tb_shader_form_expression *expression)
{
    const uint32_t count = leaves_of(w, expression->type);
    const result *const results = w->frame->results;
    const uint32_t *const a = results[expression->operands[0]].leaves;
    const char letter = letter_of(w, type_of(w, expression->operands[0]));
    const result given = {.leaves = (uint32_t *)make(w, count, sizeof(uint32_t))};

    for (uint32_t leaf = 0; leaf < count; leaf++)
    {
        if (expression->kind == TB_SHADER_FORM_UNARY)
        {
            given.leaves[leaf] = unary(w, expression->op, letter, a[leaf]);
        }
        else if (expression->kind == TB_SHADER_FORM_BINARY)
        {
            given.leaves[leaf] = binary(w, expression->op, letter, a[leaf],
                                        results[expression->operands[1]].leaves[leaf]);
        }
        else if (expression->kind == TB_SHADER_FORM_CONVERT)
        {
            given.leaves[leaf] =
                convert(w, letter, letter_of(w, type_at(w, expression->type)), a[leaf]);
        }
        else
        {
            given.leaves[leaf] =
                call3(w, "tb_lanes_select", a[0], results[expression->operands[1]].leaves[leaf],
                      results[expression->operands[2]].leaves[leaf]);
        }
    }
    return given;
}

static result compose(writer *w, const tb_shader_form_expression *expression)
{
    const result whole = {
        .leaves = (uint32_t *)make(w, leaves_of(w, expression->type), sizeof(uint32_t))};
    uint32_t at = 0;

    for (uint32_t index = 0; index < expression->operand_count; index++)
    {
        const uint32_t part = operand(w, expression->first_operand, index);
        const uint32_t count = leaves_of(w, expression_at(w, part)->type);
        memcpy(whole.leaves + at, w->frame->results[part].leaves, count * sizeof(uint32_t));
        at += count;
    }
    return whole;
}

/* A choice of leaves of an operand: a swizzle, or one for all. */
static result choose(writer *w, const tb_shader_form_expression *expression)
{
    const uint32_t count = leaves_of(w, expression->type);
    const uint32_t *const from = w->frame->results[expression->operands[0]].leaves;
    const result chosen = {.leaves = (uint32_t *)make(w, count, sizeof(uint32_t))};

    for (uint32_t leaf = 0; leaf < count; leaf++)
    {
        chosen.leaves[leaf] =
            from[expression->kind == TB_SHADER_FORM_SWIZZLE ? expression->swizzle[leaf] : 0];
    }
    return chosen;
}

static result at_place(writer *w, place where)
{
    const result found = {.at = (place *)make(w, 1, sizeof(place))};

    *found.at = where;
    return found;
}

/* A value that is one leaf. */
static result one_leaf(writer *w, uint32_t value)
{
    const result made = {.leaves = (uint32_t *)make(w, 1, sizeof(uint32_t))};

    made.leaves[0] = value;
    return made;
}

static result evaluate(writer *w, const tb_shader_form_expression *expression)
{
    switch (expression->kind)
    {
    case TB_SHADER_FORM_LITERAL:
        return one_leaf(w, literal(w, expression));
    case TB_SHADER_FORM_ARGUMENT:
        return w->frame->arguments[expression->index];
    case TB_SHADER_FORM_LOCAL:
        return at_place(
            w, TB_LITERAL(place){.in = &w->frame->locals[expression->index], .moved = TB_C_NONE});
    case TB_SHADER_FORM_GLOBAL:
        return at_place(w, global_place(w, expression->index));
    case TB_SHADER_FORM_LOAD:
        return load(w, w->frame->results[expression->operands[0]].at, expression->type);
    case TB_SHADER_FORM_ACCESS:
    case TB_SHADER_FORM_ACCESS_INDEX:
        return element(w, expression);
    case TB_SHADER_FORM_SWIZZLE:
    case TB_SHADER_FORM_SPLAT:
        return choose(w, expression);
    case TB_SHADER_FORM_COMPOSE:
        return compose(w, expression);
    case TB_SHADER_FORM_UNARY:
    case TB_SHADER_FORM_BINARY:
    case TB_SHADER_FORM_SELECT:
    case TB_SHADER_FORM_CONVERT:
        return by_component(w, expression);
    case TB_SHADER_FORM_INTRINSIC:
        return expression->method != 0 ? resource_method(w, expression) : intrinsic(w, expression);
    case TB_SHADER_FORM_HEAP:
        return one_leaf(w, take_resource(w, expression));
    case TB_SHADER_FORM_CALL_RESULT:
    case TB_SHADER_FORM_STRING_LITERAL:
    case TB_SHADER_FORM_TEXEL:
    default:
        fail(w, "C output does not support this expression");
        return one_leaf(w, zero(w));
    }
}

/* ---------------------------------------------------------------------------
 * Statements.
 * ------------------------------------------------------------------------- */

/* The ways a statement may stop lanes that run before it from running after. */
#define JUMP_RETURN 1u
#define JUMP_BREAK 2u
#define JUMP_CONTINUE 4u

static uint32_t jumps_in_block(const tb_shader_form_function *function, uint32_t block);

static uint32_t jumps_of(const tb_shader_form_function *function, uint32_t index)
{
    const tb_shader_form_statement *const statement = tb_shader_form_statement_at(function, index);

    switch (statement->kind)
    {
    case TB_SHADER_FORM_RETURN:
        return JUMP_RETURN;
    case TB_SHADER_FORM_BREAK:
        return JUMP_BREAK;
    case TB_SHADER_FORM_CONTINUE:
        return JUMP_CONTINUE;
    case TB_SHADER_FORM_BLOCK:
        return jumps_in_block(function, index);
    case TB_SHADER_FORM_IF:
        return jumps_in_block(function, statement->accept) |
               jumps_in_block(function, statement->reject);
    case TB_SHADER_FORM_LOOP:
        return jumps_in_block(function, statement->body) & JUMP_RETURN;
    case TB_SHADER_FORM_EMIT:
    case TB_SHADER_FORM_SWITCH:
    case TB_SHADER_FORM_CASE:
    case TB_SHADER_FORM_DISCARD:
    case TB_SHADER_FORM_STORE:
    case TB_SHADER_FORM_CALL:
    default:
        return 0;
    }
}

static uint32_t jumps_in_block(const tb_shader_form_function *function, uint32_t block)
{
    uint32_t jumps = 0;

    if (block == TB_SHADER_FORM_NONE)
    {
        return 0;
    }
    for (uint32_t at = tb_shader_form_statement_at(function, block)->first;
         at != TB_SHADER_FORM_NONE; at = tb_shader_form_statement_at(function, at)->next)
    {
        jumps |= jumps_of(function, at);
    }
    return jumps;
}

/* Whether a function returns anywhere but at its end. */
static bool returns_early(const tb_shader_form_function *function)
{
    for (uint32_t at = tb_shader_form_statement_at(function, function->body)->first;
         at != TB_SHADER_FORM_NONE; at = tb_shader_form_statement_at(function, at)->next)
    {
        if (tb_shader_form_statement_at(function, at)->kind != TB_SHADER_FORM_RETURN &&
            (jumps_of(function, at) & JUMP_RETURN) != 0)
        {
            return true;
        }
    }
    return false;
}

/* Add the lanes that run to a variable that keeps a set of them. */
static void join_lanes(writer *w, uint32_t variable)
{
    const uint32_t lanes = running_lanes(w);
    const tb_c_expression says = {tb_fmt_string(&w->allocator, "tb_lanes_or(%s, %s)",
                                                tb_c_name(&w->text, variable),
                                                tb_c_name(&w->text, lanes)),
                                  {variable, lanes},
                                  2};

    tb_c_assign(&w->text, variable, &says);
}

/* The lanes of a set that the set in a variable does not have now. */
static uint32_t without(writer *w, uint32_t lanes, uint32_t variable)
{
    return both(w, lanes, invert(w, variable));
}

/* The lanes of a set that have not returned from the function. */
static uint32_t not_returned(writer *w, uint32_t lanes)
{
    return w->frame->returned == TB_C_NONE ? lanes : without(w, lanes, w->frame->returned);
}

static void open_if_any(writer *w, uint32_t lanes, bool optional)
{
    const tb_c_expression says = {
        tb_fmt_string(&w->allocator, "tb_lanes_any(%s)", tb_c_name(&w->text, lanes)), {lanes}, 1};

    tb_c_open_if(&w->text, &says, optional);
}

static void close_block(writer *w, size_t mark)
{
    tb_c_close(&w->text);
    forget_since(w, mark);
}

static void write_block(writer *w, uint32_t block);

/* One side of a branch, which the lanes of `taken` take. */
static void write_side(writer *w, uint32_t block, uint32_t taken)
{
    const uint32_t outside = w->mask;
    const size_t mark = tb_array_length(w->changes);
    /* Lanes that all go one way need no set of their own. */
    const bool parts = !tb_c_is_uniform(&w->text, taken);

    if (block == TB_SHADER_FORM_NONE)
    {
        return;
    }
    w->mask = parts ? both(w, outside, taken) : outside;
    open_if_any(w, parts ? w->mask : taken, parts);
    write_block(w, block);
    close_block(w, mark);
    w->mask = outside;
}

static void forget_stored(writer *w, uint32_t block);

/* Forget what an expression that is a pointer points into. */
static void forget_place(const writer *w, uint32_t expression)
{
    const tb_shader_form_expression *to = expression_at(w, expression);

    while (to->kind == TB_SHADER_FORM_ACCESS || to->kind == TB_SHADER_FORM_ACCESS_INDEX)
    {
        to = expression_at(w, to->operands[0]);
    }
    if (to->kind == TB_SHADER_FORM_LOCAL)
    {
        forget(&w->frame->locals[to->index]);
    }
    if (to->kind == TB_SHADER_FORM_ARGUMENT && w->frame->arguments[to->index].at != NULL &&
        w->frame->arguments[to->index].at->in != NULL)
    {
        forget(w->frame->arguments[to->index].at->in);
    }
}

static void forget_stored_by(writer *w, uint32_t index)
{
    const tb_shader_form_statement *const statement =
        tb_shader_form_statement_at(w->frame->function, index);

    if (statement->kind == TB_SHADER_FORM_BLOCK)
    {
        forget_stored(w, index);
    }
    if (statement->kind == TB_SHADER_FORM_IF)
    {
        forget_stored(w, statement->accept);
        forget_stored(w, statement->reject);
    }
    if (statement->kind == TB_SHADER_FORM_LOOP)
    {
        forget_stored(w, statement->body);
        forget_stored(w, statement->continuing);
    }
    if (statement->kind == TB_SHADER_FORM_STORE)
    {
        forget_place(w, statement->operands[0]);
    }
    if (statement->kind == TB_SHADER_FORM_CALL)
    {
        for (uint32_t at = 0; at < statement->operand_count; at++)
        {
            forget_place(w, operand(w, statement->first_operand, at));
        }
    }
}

/* Forget each place a block stores to: a loop comes back to its start with what
 * its end stored. */
static void forget_stored(writer *w, uint32_t block)
{
    if (block == TB_SHADER_FORM_NONE)
    {
        return;
    }
    for (uint32_t at = tb_shader_form_statement_at(w->frame->function, block)->first;
         at != TB_SHADER_FORM_NONE; at = tb_shader_form_statement_at(w->frame->function, at)->next)
    {
        forget_stored_by(w, at);
    }
}

/* Forget the static globals, which any function called may store to. */
static void forget_globals(const writer *w)
{
    for (size_t index = 0; index < tb_array_length(w->form->globals); index++)
    {
        forget(&w->globals[index]);
    }
}

static void write_loop(writer *w, const tb_shader_form_statement *statement)
{
    const uint32_t outside = w->mask;
    const size_t mark = tb_array_length(w->changes);
    loop inner = {.outer = w->frame->loop};
    uint32_t running = 0;

    inner.broke = tb_c_variable(&w->text, 0);
    inner.continued = tb_c_variable(&w->text, 0);
    tb_c_assign(&w->text, inner.broke, &no_lanes);
    forget_stored(w, statement->body);
    forget_stored(w, statement->continuing);
    forget_globals(w);
    tb_c_open_loop(&w->text);
    w->frame->loop = &inner;
    running = not_returned(w, without(w, outside, inner.broke));
    const tb_c_expression done = {
        tb_fmt_string(&w->allocator, "!tb_lanes_any(%s)", tb_c_name(&w->text, running)),
        {running},
        1};
    tb_c_break_if(&w->text, &done);
    tb_c_assign(&w->text, inner.continued, &no_lanes);
    w->mask = running;
    write_block(w, statement->body);
    if ((jumps_in_block(w->frame->function, statement->body) & (JUMP_BREAK | JUMP_RETURN)) != 0)
    {
        w->mask = not_returned(w, without(w, running, inner.broke));
    }
    write_block(w, statement->continuing);
    if (statement->operands[0] != TB_SHADER_FORM_NONE && w->reason == NULL)
    {
        w->mask = both(w, w->mask, w->frame->results[statement->operands[0]].leaves[0]);
        join_lanes(w, inner.broke);
    }
    w->frame->loop = inner.outer;
    close_block(w, mark);
    w->mask = outside;
}

static result write_function(writer *w, uint32_t index, result *arguments);

/* `clip`: discard where a component is below zero. */
static void write_clip(writer *w, uint32_t given)
{
    const uint32_t *const leaves = w->frame->results[given].leaves;
    const uint32_t count = leaves_of(w, expression_at(w, given)->type);
    const uint32_t outside = w->mask;
    uint32_t below = call2(w, "tb_lanes_lt_f", leaves[0], zero(w));

    for (uint32_t index = 1; index < count; index++)
    {
        below = call2(w, "tb_lanes_or", below, call2(w, "tb_lanes_lt_f", leaves[index], zero(w)));
    }
    w->mask = both(w, w->mask, below);
    join_lanes(w, w->discarded);
    w->mask = outside;
}

static void write_call(writer *w, const tb_shader_form_statement *statement)
{
    const uint32_t count = statement->operand_count;
    result *const arguments = (result *)make(w, count, sizeof(result));

    if (statement->function == TB_SHADER_FORM_NONE &&
        statement->intrinsic == TB_SHADER_INTRINSIC_CLIP)
    {
        write_clip(w, operand(w, statement->first_operand, 0));
        return;
    }
    if (statement->function == TB_SHADER_FORM_NONE)
    {
        fail(w, statement->intrinsic == 0
                    ? "C output does not support this method"
                    : tb_fmt_string(
                          &w->allocator, "C output does not support %s",
                          tb_shader_intrinsic_info_of((tb_shader_intrinsic)statement->intrinsic)
                              ->name));
        return;
    }
    for (uint32_t index = 0; index < count; index++)
    {
        arguments[index] = w->frame->results[operand(w, statement->first_operand, index)];
    }
    const result given = write_function(w, statement->function, arguments);
    if (statement->result != TB_SHADER_FORM_NONE)
    {
        w->frame->results[statement->result] = given;
    }
}

/* The lanes that go on after a statement that may have stopped some. */
static void drop_jumped(writer *w, uint32_t jumps)
{
    if ((jumps & JUMP_RETURN) != 0)
    {
        w->mask = without(w, w->mask, w->frame->returned);
    }
    if ((jumps & JUMP_BREAK) != 0)
    {
        w->mask = without(w, w->mask, w->frame->loop->broke);
    }
    if ((jumps & JUMP_CONTINUE) != 0)
    {
        w->mask = without(w, w->mask, w->frame->loop->continued);
    }
}

static void write_emit(writer *w, const tb_shader_form_statement *statement)
{
    for (uint32_t index = statement->operands[0];
         index < statement->operands[1] && w->reason == NULL; index++)
    {
        const tb_shader_form_expression *const expression = expression_at(w, index);
        if (tb_shader_form_is_emitted(expression->kind))
        {
            w->location = expression->location;
            w->frame->results[index] = evaluate(w, expression);
        }
    }
}

static void write_return(writer *w, const tb_shader_form_statement *statement)
{
    const place to = {.in = &w->frame->returns, .moved = TB_C_NONE};

    if (statement->operands[0] != TB_SHADER_FORM_NONE)
    {
        store(w, &to, w->frame->returns.type, w->frame->results[statement->operands[0]].leaves);
    }
    if (w->frame->returned != TB_C_NONE)
    {
        join_lanes(w, w->frame->returned);
    }
}

static void write_store(writer *w, const tb_shader_form_statement *statement)
{
    const place *const to = w->frame->results[statement->operands[0]].at;

    if (to == NULL)
    {
        fail(w, "C output cannot write to a resource");
        return;
    }
    store(w, to, expression_at(w, statement->operands[0])->type,
          w->frame->results[statement->operands[1]].leaves);
}

/* One statement; false when nothing of its block runs after it. */
static bool write_statement(writer *w, uint32_t index)
{
    const tb_shader_form_statement *const statement =
        tb_shader_form_statement_at(w->frame->function, index);
    uint32_t taken = 0;

    w->location = statement->location;
    switch (statement->kind)
    {
    case TB_SHADER_FORM_EMIT:
        write_emit(w, statement);
        return true;
    case TB_SHADER_FORM_STORE:
        write_store(w, statement);
        return true;
    case TB_SHADER_FORM_BLOCK:
        write_block(w, index);
        return true;
    case TB_SHADER_FORM_IF:
        taken = w->frame->results[statement->operands[0]].leaves[0];
        write_side(w, statement->accept, taken);
        write_side(w, statement->reject, invert(w, taken));
        return true;
    case TB_SHADER_FORM_LOOP:
        write_loop(w, statement);
        return true;
    case TB_SHADER_FORM_BREAK:
        join_lanes(w, w->frame->loop->broke);
        return false;
    case TB_SHADER_FORM_CONTINUE:
        join_lanes(w, w->frame->loop->continued);
        return false;
    case TB_SHADER_FORM_RETURN:
        write_return(w, statement);
        return false;
    case TB_SHADER_FORM_DISCARD:
        join_lanes(w, w->discarded);
        return true;
    case TB_SHADER_FORM_CALL:
        write_call(w, statement);
        return true;
    case TB_SHADER_FORM_SWITCH:
    case TB_SHADER_FORM_CASE:
    default:
        fail(w, "C output does not support switch");
        return false;
    }
}

/* A block's statements. Once some lanes have left it, the rest is inside a block
 * of C of its own, which is passed over where none is left. */
static void write_block(writer *w, uint32_t block)
{
    const tb_shader_form_function *const function = w->frame->function;
    const uint32_t outside = w->mask;
    const size_t mark = tb_array_length(w->changes);
    uint32_t opened = 0;
    bool goes_on = true;

    for (uint32_t at = tb_shader_form_statement_at(function, block)->first;
         at != TB_SHADER_FORM_NONE && goes_on && w->reason == NULL;
         at = tb_shader_form_statement_at(function, at)->next)
    {
        const uint32_t jumps = jumps_of(function, at);
        goes_on = write_statement(w, at);
        if (jumps != 0 && goes_on && w->reason == NULL &&
            tb_shader_form_statement_at(function, at)->next != TB_SHADER_FORM_NONE)
        {
            drop_jumped(w, jumps);
            open_if_any(w, w->mask, true);
            opened++;
        }
    }
    for (uint32_t index = 0; index < opened; index++)
    {
        close_block(w, mark);
    }
    w->mask = outside;
}

/* Whether a function takes an element of a local, an argument or a global by an
 * index it computes. */
static bool is_indexed(const tb_shader_form_function *function, tb_shader_form_expression_kind kind,
                       uint32_t which)
{
    for (size_t index = 0; index < tb_shader_form_expression_count(function); index++)
    {
        const tb_shader_form_expression *to =
            tb_shader_form_expression_at(function, (uint32_t)index);
        bool computes = false;
        if (to->space == TB_SHADER_FORM_VALUE)
        {
            continue;
        }
        while (to->kind == TB_SHADER_FORM_ACCESS || to->kind == TB_SHADER_FORM_ACCESS_INDEX)
        {
            if (to->kind == TB_SHADER_FORM_ACCESS &&
                tb_shader_form_expression_at(function, to->operands[1])->kind !=
                    TB_SHADER_FORM_LITERAL)
            {
                computes = true;
            }
            to = tb_shader_form_expression_at(function, to->operands[0]);
        }
        if (computes && to->kind == kind && to->index == which)
        {
            return true;
        }
    }
    return false;
}

static void begin_frame(writer *w, frame *inner)
{
    const tb_shader_form_function *const function = inner->function;
    const size_t expressions = tb_shader_form_expression_count(function);
    const size_t locals = tb_array_length(function->locals);

    inner->results = (result *)make(w, expressions, sizeof(result));
    inner->locals = (storage *)make(w, locals, sizeof(storage));
    for (size_t index = 0; index < locals; index++)
    {
        storage_init(w, &inner->locals[index],
                     TB_ARRAY_AT(function->locals, tb_shader_form_local, index)->type,
                     is_indexed(function, TB_SHADER_FORM_LOCAL, (uint32_t)index));
    }
    for (size_t index = 0; index < tb_array_length(function->parameters); index++)
    {
        const place *const at = inner->arguments[index].at;
        if (at != NULL && at->in != NULL && at->in->array == TB_C_NONE &&
            is_indexed(function, TB_SHADER_FORM_ARGUMENT, (uint32_t)index))
        {
            fail(w, "C output does not take an element of an `out` argument by a computed index");
        }
    }
    storage_init(w, &inner->returns, function->result, false);
    if (returns_early(function))
    {
        inner->returned = tb_c_variable(&w->text, 0);
        tb_c_assign(&w->text, inner->returned, &no_lanes);
    }
    for (size_t index = 0; index < expressions; index++)
    {
        const tb_shader_form_expression *const expression =
            tb_shader_form_expression_at(function, (uint32_t)index);
        if (!tb_shader_form_is_emitted(expression->kind) &&
            expression->kind != TB_SHADER_FORM_CALL_RESULT)
        {
            inner->results[index] = evaluate(w, expression);
        }
    }
}

/* A function's body, where it is called; gives what it returns. */
static result write_function(writer *w, uint32_t index, result *arguments)
{
    frame inner = {.caller = w->frame,
                   .function = tb_shader_form_function_at(w->form, index),
                   .arguments = arguments,
                   .returned = TB_C_NONE};
    const place returned = {.in = &inner.returns, .moved = TB_C_NONE};
    result given = {0};

    w->frame = &inner;
    begin_frame(w, &inner);
    if (w->reason == NULL)
    {
        write_block(w, inner.function->body);
    }
    if (w->reason == NULL)
    {
        given = load(w, &returned, inner.returns.type);
    }
    w->frame = inner.caller;
    /* The changes kept so far may name this frame, which ends. */
    for (size_t at = 0; at < tb_array_length(w->changes); at++)
    {
        change *const made = TB_ARRAY_AT(w->changes, change, at);
        if (made->in == &inner.returns)
        {
            storage *const kept = (storage *)make(w, 1, sizeof(storage));
            *kept = inner.returns;
            made->in = kept;
        }
    }
    return given;
}

/* ---------------------------------------------------------------------------
 * The entry point.
 * ------------------------------------------------------------------------- */

/* One value a stage takes or gives. */
typedef struct interface_part
{
    const char *semantic;
    uint32_t leaves;
    bool flat;
} interface_part;

static void add_part(writer *w, tb_array *parts, const char *semantic, uint32_t type,
                     uint64_t modifiers)
{
    const tb_shader_form_type *const what = type_at(w, type);
    interface_part part = {.semantic = semantic, .leaves = leaves_of(w, type)};

    if (what->kind == TB_SHADER_FORM_STRUCT)
    {
        for (uint32_t index = 0; index < what->member_count; index++)
        {
            const tb_shader_form_member *const member =
                tb_shader_form_member_at(w->form, what->first_member + index);
            add_part(w, parts, member->semantic, member->type, member->modifiers);
        }
        return;
    }
    if (semantic == NULL ||
        (what->kind != TB_SHADER_FORM_SCALAR && what->kind != TB_SHADER_FORM_VECTOR))
    {
        fail(w, "C output passes scalars and vectors with semantics between stages");
        return;
    }
    part.flat = (modifiers & TB_SHADER_MODIFIER_NOINTERPOLATION) != 0 || letter_of(w, what) != 'f';
    (void)tb_array_push(parts, &part);
}

static void append(tb_array *text, const char *line)
{
    tb_array_append(text, line, tb_str_length(line));
}

/* A table of what the stage takes or gives; returns how many leaves that is. */
static uint32_t write_parts(writer *w, tb_array *text, const char *name, const tb_array *parts)
{
    uint32_t leaves = 0;

    if (tb_array_length(parts) == 0)
    {
        return 0;
    }
    append(text, tb_fmt_string(&w->allocator, "static const tb_soft_part %s[] = {\n", name));
    for (size_t index = 0; index < tb_array_length(parts); index++)
    {
        const interface_part *const part = TB_ARRAY_AT(parts, interface_part, index);
        append(text, tb_fmt_string(&w->allocator, "    {\"%s\", %u, %s},\n", part->semantic,
                                   part->leaves, part->flat ? "true" : "false"));
        leaves += part->leaves;
    }
    append(text, "};\n");
    return leaves;
}

static void write_slots(writer *w, tb_array *text)
{
    if (w->slot_count == 0)
    {
        return;
    }
    append(text, "static const tb_soft_slot tb_soft_slots[] = {\n");
    for (uint32_t index = 0; index < w->slot_count; index++)
    {
        append(text, tb_fmt_string(&w->allocator, "    {%s, %u, %u},\n",
                                   w->slots[index].sampler ? "true" : "false",
                                   w->slots[index].buffer, w->slots[index].offset));
    }
    append(text, "};\n");
}

/* A table and its length, which one that is empty does not have. */
static const char *table(writer *w, size_t count, const char *name)
{
    return count == 0 ? "NULL, 0" : tb_fmt_string(&w->allocator, "%s, %zu", name, count);
}

static void init_globals(writer *w)
{
    const size_t count = tb_array_length(w->form->globals);

    w->globals = (storage *)make(w, count, sizeof(storage));
    for (size_t index = 0; index < count; index++)
    {
        const tb_shader_form_global *const global =
            TB_ARRAY_AT(w->form->globals, tb_shader_form_global, index);
        bool indexed = false;
        if (global->space != TB_SHADER_FORM_PRIVATE)
        {
            continue;
        }
        for (size_t at = 0; at < tb_shader_form_function_count(w->form); at++)
        {
            indexed = indexed || is_indexed(tb_shader_form_function_at(w->form, (uint32_t)at),
                                            TB_SHADER_FORM_GLOBAL, (uint32_t)index);
        }
        storage_init(w, &w->globals[index], global->type, indexed);
    }
}

/* Leave a value where the renderer reads it. */
static void write_output(writer *w, uint32_t index, uint32_t value)
{
    const tb_c_expression says = {
        tb_fmt_string(&w->allocator, "out[%u] = %s", index, tb_c_name(&w->text, value)),
        {value},
        1};

    tb_c_statement(&w->text, &says);
}

/* The entry point, called with what the renderer puts in `in`. */
static void write_entry(writer *w, uint32_t entry)
{
    const tb_shader_form_function *const function = tb_shader_form_function_at(w->form, entry);
    const size_t parameters = tb_array_length(function->parameters);
    result *const arguments = (result *)make(w, parameters, sizeof(result));
    uint32_t input = 0;

    for (size_t index = 0; index < parameters; index++)
    {
        const uint32_t count =
            leaves_of(w, TB_ARRAY_AT(function->parameters, tb_shader_form_parameter, index)->type);
        arguments[index].leaves = (uint32_t *)make(w, count, sizeof(uint32_t));
        for (uint32_t leaf = 0; leaf < count; leaf++)
        {
            arguments[index].leaves[leaf] =
                tb_c_named(&w->text, tb_fmt_string(&w->allocator, "in[%u]", input), false);
            input++;
        }
    }
    if (w->form->initializer != TB_SHADER_FORM_NONE)
    {
        (void)write_function(w, w->form->initializer, NULL);
    }
    const result given = write_function(w, entry, arguments);
    for (uint32_t index = 0; index < leaves_of(w, function->result) && w->reason == NULL; index++)
    {
        write_output(w, index, given.leaves[index]);
    }
}

/* Whether any function of the form discards pixels. */
static bool discards(const tb_shader_form *form)
{
    for (size_t index = 0; index < tb_shader_form_function_count(form); index++)
    {
        const tb_shader_form_function *const function =
            tb_shader_form_function_at(form, (uint32_t)index);
        for (size_t at = 0; at < tb_shader_form_statement_count(function); at++)
        {
            const tb_shader_form_statement *const statement =
                tb_shader_form_statement_at(function, (uint32_t)at);
            if (statement->kind == TB_SHADER_FORM_DISCARD ||
                (statement->kind == TB_SHADER_FORM_CALL &&
                 statement->intrinsic == TB_SHADER_INTRINSIC_CLIP))
            {
                return true;
            }
        }
    }
    return false;
}

/* What the entry point takes and gives, part by part. */
static void find_parts(writer *w, const tb_shader_form_function *function, tb_array *inputs,
                       tb_array *outputs)
{
    for (size_t index = 0; index < tb_array_length(function->parameters); index++)
    {
        const tb_shader_form_parameter *const parameter =
            TB_ARRAY_AT(function->parameters, tb_shader_form_parameter, index);
        if (parameter->direction != TB_SHADER_FORM_IN)
        {
            fail(w, "C output needs an entry point that returns what it gives");
        }
        add_part(w, inputs, parameter->semantic, parameter->type, parameter->modifiers);
    }
    if (type_at(w, function->result)->kind != TB_SHADER_FORM_VOID)
    {
        add_part(w, outputs, function->result_semantic, function->result, 0);
    }
}

static void write_source(writer *w, tb_array *text)
{
    const tb_shader_form_entry_point *const entry =
        TB_ARRAY_AT(w->form->entry_points, tb_shader_form_entry_point, 0);
    const tb_shader_form_function *const function =
        tb_shader_form_function_at(w->form, entry->function);
    const bool pixel = entry->stage == TB_SHADER_FORM_STAGE_PIXEL;
    const bool drops = pixel && discards(w->form);
    tb_array *const inputs = TB_ARRAY_CREATE(&w->allocator, interface_part);
    tb_array *const outputs = TB_ARRAY_CREATE(&w->allocator, interface_part);
    tb_array *const before = TB_ARRAY_CREATE(&w->allocator, char);
    tb_array *const inside = TB_ARRAY_CREATE(&w->allocator, char);

    w->location = function->location;
    if (!pixel && entry->stage != TB_SHADER_FORM_STAGE_VERTEX)
    {
        fail(w, "C output is of vertex and pixel shaders");
        return;
    }
    find_parts(w, function, inputs, outputs);
    if (w->reason != NULL)
    {
        return;
    }
    const uint32_t input_count = write_parts(w, text, "tb_soft_inputs", inputs);
    const uint32_t output_count = write_parts(w, text, "tb_soft_outputs", outputs);
    init_globals(w);
    w->discarded = tb_c_variable(&w->text, 0);
    write_entry(w, entry->function);
    if (w->reason != NULL)
    {
        return;
    }
    if (drops)
    {
        write_output(w, output_count, w->discarded);
    }
    tb_c_print(&w->text, before, inside);
    write_slots(w, text);
    append(text, "static void tb_soft_run(const tb_soft_context *context, size_t count,\n"
                 "                        const tb_lanes *in, tb_lanes *out)\n{\n"
                 "    (void)context;\n    (void)in;\n    (void)out;\n");
    tb_array_append(text, tb_array_data(before), tb_array_length(before));
    append(text, "    for (size_t at = 0; at < count; at++)\n    {\n");
    tb_array_append(text, tb_array_data(inside), tb_array_length(inside));
    append(text, tb_fmt_string(&w->allocator, "        in += %u;\n        out += %u;\n    }\n}\n",
                               input_count, output_count + (drops ? 1u : 0u)));
    append(text, tb_fmt_string(&w->allocator,
                               "const tb_soft_shader TB_SOFT_NAME = {\n"
                               "    TB_SOFT_HASH, tb_soft_run, %s, %s,\n"
                               "    %s, %u, %u, %s, %s};\n",
                               table(w, tb_array_length(inputs), "tb_soft_inputs"),
                               table(w, tb_array_length(outputs), "tb_soft_outputs"),
                               table(w, w->slot_count, "tb_soft_slots"), input_count, output_count,
                               pixel ? "true" : "false", drops ? "true" : "false"));
}

bool tb_shader_write_c(const tb_shader_form *form, const tb_shader_reflection *reflection,
                       tb_arena *arena, const char **source, size_t *size,
                       tb_shader_location *location, const char **reason)
{
    writer w = {.form = form,
                .request = {.form = form, .reflection = reflection},
                .allocator = tb_arena_allocator(arena),
                .mask = ALL_LANES};
    tb_array *const text = TB_ARRAY_CREATE(&w.allocator, char);

    tb_c_text_init(&w.text, &w.allocator);
    w.changes = TB_ARRAY_CREATE(&w.allocator, change);
    write_source(&w, text);
    *location = w.location;
    *reason = w.reason;
    if (w.reason != NULL)
    {
        return false;
    }
    *source = (const char *)tb_array_data(text);
    *size = tb_array_length(text);
    return true;
}
