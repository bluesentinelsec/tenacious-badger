/* SPIR-V for Vulkan, written from the compiler's own form.
 *
 * The form's structured statements become SPIR-V's structured control flow
 * one for one: an `if` a selection with its merge block; a `loop` a loop
 * header, its body, a continue block that runs the form's continuing block
 * and tests the loop's `break if`, and a merge block; a `switch` a selection
 * over an OpSwitch whose cases branch to the next where they fall through.
 * Each expression an EMIT evaluates becomes an instruction or a few, in the
 * form's order; locals are variables of the function's first block. A block's
 * statements after a `return`, `break` or `continue` are never reached, and
 * are not written.
 *
 * Matrices are written as DXC writes them for Vulkan: a row of an HLSL
 * matrix is a column of the SPIR-V matrix, so indexing either gives the same
 * vector, `mul(M, v)` is OpVectorTimesMatrix, and a constant buffer's matrix
 * stored by HLSL's columns is decorated RowMajor.
 *
 * Resources are reached only through the descriptor heaps (shader_spirv.h):
 * a resource or a sampler a shader holds is its heap index, a uint, and each
 * use takes the descriptor from the heap's array of its shape.
 *
 * Each entry point's function is written as the form has it, and called by
 * a `main` of no parameters that reads the stage's inputs into its
 * arguments and writes its results to the stage's outputs. */
#include "shader_spirv.h"
#include "shader_intrinsics.h"
#include "shader_methods.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include <stdarg.h>
#include <string.h>

/* The extended instructions of GLSL.std.450 the writer uses. */
enum
{
    GLSL_ROUND_EVEN = 2,
    GLSL_TRUNC = 3,
    GLSL_F_ABS = 4,
    GLSL_S_ABS = 5,
    GLSL_F_SIGN = 6,
    GLSL_S_SIGN = 7,
    GLSL_FLOOR = 8,
    GLSL_CEIL = 9,
    GLSL_FRACT = 10,
    GLSL_RADIANS = 11,
    GLSL_DEGREES = 12,
    GLSL_SIN = 13,
    GLSL_COS = 14,
    GLSL_TAN = 15,
    GLSL_ASIN = 16,
    GLSL_ACOS = 17,
    GLSL_ATAN = 18,
    GLSL_ATAN2 = 25,
    GLSL_POW = 26,
    GLSL_EXP = 27,
    GLSL_LOG = 28,
    GLSL_EXP2 = 29,
    GLSL_LOG2 = 30,
    GLSL_SQRT = 31,
    GLSL_INVERSE_SQRT = 32,
    GLSL_DETERMINANT = 33,
    GLSL_F_MIN = 37,
    GLSL_U_MIN = 38,
    GLSL_S_MIN = 39,
    GLSL_F_MAX = 40,
    GLSL_U_MAX = 41,
    GLSL_S_MAX = 42,
    GLSL_F_CLAMP = 43,
    GLSL_U_CLAMP = 44,
    GLSL_S_CLAMP = 45,
    GLSL_F_MIX = 46,
    GLSL_STEP = 48,
    GLSL_SMOOTH_STEP = 49,
    GLSL_FMA = 50,
    GLSL_LENGTH = 66,
    GLSL_DISTANCE = 67,
    GLSL_CROSS = 68,
    GLSL_NORMALIZE = 69,
    GLSL_REFLECT = 71,
    GLSL_FIND_I_LSB = 73,
    GLSL_FIND_S_MSB = 74,
    GLSL_FIND_U_MSB = 75
};

/* SPIR-V enumerants used only here. */
enum
{
    SPV_ADDRESSING_LOGICAL = 0,
    SPV_MEMORY_MODEL_GLSL450 = 1,
    SPV_DIM_2D = 1,
    SPV_DIM_CUBE = 3,
    SPV_FORMAT_UNKNOWN = 0,
    SPV_FORMAT_RGBA8 = 4,
    SPV_IMAGE_OPERAND_BIAS = 0x1,
    SPV_IMAGE_OPERAND_LOD = 0x2,
    SPV_IMAGE_OPERAND_GRAD = 0x4,
    SPV_SCOPE_DEVICE = 1,
    SPV_SCOPE_WORKGROUP = 2,
    SPV_SEMANTICS_ACQUIRE_RELEASE = 0x8,
    SPV_SEMANTICS_UNIFORM_MEMORY = 0x40,
    SPV_SEMANTICS_WORKGROUP_MEMORY = 0x100,
    SPV_SEMANTICS_IMAGE_MEMORY = 0x800,
    SPV_OP_DPDX_FINE = 210,
    SPV_OP_DPDY_FINE = 211,
    SPV_OP_DPDX_COARSE = 213,
    SPV_OP_DPDY_COARSE = 214
};

/* A storage class no pointer has: an expression that is a value. */
#define SPV_VALUE UINT32_MAX
/* A texel of a resource, which a load reads and a store writes through the
 * image instructions. */
#define SPV_TEXEL (UINT32_MAX - 1u)

/* The shapes of the heap's arrays. */
typedef enum heap_shape
{
    HEAP_TEXTURE_2D,
    HEAP_TEXTURE_2D_ARRAY,
    HEAP_TEXTURE_CUBE,
    HEAP_STORAGE_2D,
    HEAP_STORAGE_2D_ARRAY,
    HEAP_BUFFER,
    HEAP_SAMPLER,
    HEAP_ACCELERATION,
    HEAP_SHAPE_COUNT,
    HEAP_NONE = HEAP_SHAPE_COUNT
} heap_shape;

/* What an image holds: floats, ints, uints, or floats stored as 8-bit unorm
 * channels, which a storage image names as its format. */
typedef enum image_kind
{
    IMAGE_FLOAT,
    IMAGE_INT,
    IMAGE_UINT,
    IMAGE_UNORM8,
    IMAGE_KIND_COUNT
} image_kind;

/* What an expression of the function being written is in SPIR-V. */
typedef struct spv_value
{
    uint32_t id;      /* The value or the pointer; 0 before it is evaluated. */
    uint32_t storage; /* A pointer's storage class, SPV_VALUE or SPV_TEXEL. */
    bool layout;      /* A pointer into a constant buffer's block. */
    uint32_t stride;  /* A layout pointer to an array: its stride. */
} spv_value;

/* A type or constant, interned by its opcode and operands. */
#define KEY_WORDS 20u
typedef struct spv_interned
{
    uint32_t key[KEY_WORDS];
    uint32_t count;
    uint32_t id;
} spv_interned;

/* A constant buffer's block. */
typedef struct spv_block
{
    uint32_t type;
    uint32_t storage;
    uint32_t *strides; /* Of each member: an array's stride, else 0. */
} spv_block;

/* A construct `break` leaves, and a loop's continue target. */
typedef struct spv_construct
{
    uint32_t merge;
    uint32_t next; /* 0 for a switch. */
} spv_construct;

#define MAX_NESTING 256u
#define MAX_INTERFACE 64u
#define MAX_CAPABILITIES 32u
#define MAX_MEMBERS 64u
#define MAX_ARGUMENTS 16u

typedef struct spv_writer
{
    const tb_shader_form *form;
    const tb_shader_reflection *reflection;
    tb_shader_form_stage stage;
    tb_allocator allocator;
    const char *reason;
    tb_shader_location location;
    uint32_t bound;
    tb_array *names;
    tb_array *annotations;
    tb_array *globals; /* Types, constants and global variables. */
    tb_array *code;    /* Functions. */
    tb_array *interned;
    uint32_t capabilities[MAX_CAPABILITIES];
    uint32_t capability_count;
    uint32_t glsl;
    bool depth_replacing;
    uint32_t *types;      /* A logical type for each of the form's; 0 before it is made. */
    uint32_t *global_ids; /* A variable for each of the form's globals; 0 for none. */
    spv_block *blocks;    /* For each constant buffer among the globals. */
    uint32_t *function_ids;
    uint32_t heap_elements[HEAP_SHAPE_COUNT][IMAGE_KIND_COUNT];
    uint32_t heap_variables[HEAP_SHAPE_COUNT][IMAGE_KIND_COUNT];
    uint32_t interface[MAX_INTERFACE];
    uint32_t interface_count;
    /* The function being written. */
    const tb_shader_form_function *function;
    spv_value *values;
    uint32_t *locals;
    uint32_t *parameters;
    bool terminated;
    spv_construct constructs[MAX_NESTING];
    uint32_t construct_count;
    uint32_t *nonuniform; /* Indices NonUniformResourceIndex() gave. */
    size_t nonuniform_count;
    size_t nonuniform_capacity;
} spv_writer;

/* -------------------------------------------------------------------------
 * Words.
 * ------------------------------------------------------------------------- */

static void fail(spv_writer *w, const char *reason)
{
    if (w->reason == NULL)
    {
        w->reason = reason;
    }
}

static uint32_t next_id(spv_writer *w)
{
    return w->bound++;
}

static void put(tb_array *section, uint32_t word)
{
    tb_array_push(section, &word);
}

/* An instruction: its opcode and operands. */
static void instruction(tb_array *section, uint32_t opcode, const uint32_t *operands,
                        uint32_t count)
{
    put(section, ((count + 1u) << 16) | opcode);
    if (count > 0)
    {
        tb_array_append(section, operands, count);
    }
}

static void op(tb_array *section, uint32_t opcode, uint32_t count, ...)
{
    uint32_t operands[16] = {0};
    TB_ASSERT(count <= 16u);
    va_list list;
    va_start(list, count);
    for (uint32_t i = 0; i < count; i++)
    {
        operands[i] = va_arg(list, uint32_t);
    }
    va_end(list);
    instruction(section, opcode, operands, count);
}

/* A value of `type` an instruction makes from up to 15 operands. */
static uint32_t make(spv_writer *w, uint32_t opcode, uint32_t type, uint32_t count, ...)
{
    uint32_t operands[17] = {0};
    TB_ASSERT(count <= 15u);
    const uint32_t id = next_id(w);
    operands[0] = type;
    operands[1] = id;
    va_list list;
    va_start(list, count);
    for (uint32_t i = 0; i < count; i++)
    {
        operands[2 + i] = va_arg(list, uint32_t);
    }
    va_end(list);
    instruction(w->code, opcode, operands, count + 2u);
    return id;
}

/* As make(), from an array of operands. */
static uint32_t make_list(spv_writer *w, uint32_t opcode, uint32_t type, const uint32_t *list,
                          uint32_t count)
{
    uint32_t operands[MAX_MEMBERS + 2] = {0};
    TB_ASSERT(count <= MAX_MEMBERS);
    const uint32_t id = next_id(w);
    operands[0] = type;
    operands[1] = id;
    memcpy(operands + 2, list, count * sizeof(*list));
    instruction(w->code, opcode, operands, count + 2u);
    return id;
}

/* A literal string's words, NUL-terminated and padded; 0 when it does not
 * fit in `capacity`. */
static uint32_t string_words(const char *text, uint32_t *words, uint32_t capacity)
{
    const size_t length = tb_str_length(text);
    const size_t count = length / 4u + 1u;
    if (count > capacity)
    {
        return 0;
    }
    memset(words, 0, count * sizeof(*words));
    memcpy(words, text, length);
    return (uint32_t)count;
}

static void name(spv_writer *w, uint32_t id, const char *text)
{
    uint32_t words[64] = {0};
    words[0] = id;
    const uint32_t count = string_words(text, words + 1, 63);
    if (count > 0)
    {
        instruction(w->names, TB_SPV_OP_NAME, words, count + 1u);
    }
}

static void decorate(spv_writer *w, uint32_t id, uint32_t decoration)
{
    op(w->annotations, TB_SPV_OP_DECORATE, 2, id, decoration);
}

static void decorate_value(spv_writer *w, uint32_t id, uint32_t decoration, uint32_t value)
{
    op(w->annotations, TB_SPV_OP_DECORATE, 3, id, decoration, value);
}

static void decorate_member(spv_writer *w, uint32_t id, uint32_t member, uint32_t decoration)
{
    op(w->annotations, TB_SPV_OP_MEMBER_DECORATE, 3, id, member, decoration);
}

static void decorate_member_value(spv_writer *w, uint32_t id, uint32_t member, uint32_t decoration,
                                  uint32_t value)
{
    op(w->annotations, TB_SPV_OP_MEMBER_DECORATE, 4, id, member, decoration, value);
}

static void capability(spv_writer *w, uint32_t which)
{
    for (uint32_t i = 0; i < w->capability_count; i++)
    {
        if (w->capabilities[i] == which)
        {
            return;
        }
    }
    TB_ASSERT(w->capability_count < MAX_CAPABILITIES);
    w->capabilities[w->capability_count++] = which;
}

static void add_interface(spv_writer *w, uint32_t variable)
{
    if (w->interface_count == MAX_INTERFACE)
    {
        fail(w, "Vulkan output has too many global variables for one entry point");
        return;
    }
    w->interface[w->interface_count++] = variable;
}

/* The id of a type (`type` 0) or a constant of `type`, made in the globals
 * once: the same opcode and operands give the same id. `salt` keeps apart
 * two that read the same but must differ, such as arrays of two strides. */
static uint32_t intern(spv_writer *w, uint32_t opcode, uint32_t type, const uint32_t *operands,
                       uint32_t count, uint32_t salt)
{
    TB_ASSERT(count + 3u <= KEY_WORDS);
    spv_interned key = TB_ZERO;
    key.key[0] = opcode;
    key.key[1] = salt;
    key.key[2] = type;
    if (count > 0)
    {
        memcpy(key.key + 3, operands, count * sizeof(*operands));
    }
    key.count = count + 3u;
    const size_t length = tb_array_length(w->interned);
    for (size_t i = 0; i < length; i++)
    {
        const spv_interned *const found = TB_ARRAY_AT(w->interned, spv_interned, i);
        if (found->count == key.count &&
            memcmp(found->key, key.key, key.count * sizeof(key.key[0])) == 0)
        {
            return found->id;
        }
    }
    key.id = next_id(w);
    tb_array_push(w->interned, &key);
    uint32_t words[KEY_WORDS] = {0};
    uint32_t at = 0;
    if (type != 0)
    {
        words[at++] = type;
    }
    words[at++] = key.id;
    if (count > 0)
    {
        memcpy(words + at, operands, count * sizeof(*operands));
    }
    instruction(w->globals, opcode, words, at + count);
    return key.id;
}

/* Whether intern() made its id just now: the last it made. */
static bool interned_last(const spv_writer *w, uint32_t id)
{
    const size_t length = tb_array_length(w->interned);
    return length > 0 && TB_ARRAY_AT(w->interned, spv_interned, length - 1)->id == id;
}

/* -------------------------------------------------------------------------
 * Types and constants.
 * ------------------------------------------------------------------------- */

static uint32_t type_void(spv_writer *w)
{
    return intern(w, TB_SPV_OP_TYPE_VOID, 0, NULL, 0, 0);
}

static uint32_t type_bool(spv_writer *w)
{
    return intern(w, TB_SPV_OP_TYPE_BOOL, 0, NULL, 0, 0);
}

static uint32_t type_int(spv_writer *w, bool is_signed)
{
    const uint32_t operands[] = {32, is_signed ? 1u : 0u};
    return intern(w, TB_SPV_OP_TYPE_INT, 0, operands, 2, 0);
}

static uint32_t type_uint(spv_writer *w)
{
    return type_int(w, false);
}

static uint32_t type_float(spv_writer *w)
{
    const uint32_t width = 32;
    return intern(w, TB_SPV_OP_TYPE_FLOAT, 0, &width, 1, 0);
}

static uint32_t type_vector(spv_writer *w, uint32_t component, uint32_t count)
{
    if (count <= 1)
    {
        return component;
    }
    const uint32_t operands[] = {component, count};
    return intern(w, TB_SPV_OP_TYPE_VECTOR, 0, operands, 2, 0);
}

static uint32_t type_pointer(spv_writer *w, uint32_t storage, uint32_t pointee)
{
    const uint32_t operands[] = {storage, pointee};
    return intern(w, TB_SPV_OP_TYPE_POINTER, 0, operands, 2, 0);
}

static uint32_t constant(spv_writer *w, uint32_t type, uint32_t bits)
{
    return intern(w, TB_SPV_OP_CONSTANT, type, &bits, 1, 0);
}

static uint32_t constant_uint(spv_writer *w, uint32_t value)
{
    return constant(w, type_uint(w), value);
}

static uint32_t constant_int(spv_writer *w, int32_t value)
{
    uint32_t bits = 0;
    memcpy(&bits, &value, sizeof(bits));
    return constant(w, type_int(w, true), bits);
}

static uint32_t constant_float(spv_writer *w, float value)
{
    uint32_t bits = 0;
    memcpy(&bits, &value, sizeof(bits));
    return constant(w, type_float(w), bits);
}

static uint32_t constant_bool(spv_writer *w, bool value)
{
    return intern(w, value ? TB_SPV_OP_CONSTANT_TRUE : TB_SPV_OP_CONSTANT_FALSE, type_bool(w), NULL,
                  0, 0);
}

/* A vector of `count` copies of a constant; the constant itself for one. */
static uint32_t constant_splat(spv_writer *w, uint32_t vector, uint32_t component, uint32_t count)
{
    if (count <= 1)
    {
        return component;
    }
    const uint32_t operands[] = {component, component, component, component};
    TB_ASSERT(count <= 4u);
    return intern(w, TB_SPV_OP_CONSTANT_COMPOSITE, vector, operands, count, 0);
}

static const tb_shader_form_type *form_type(const spv_writer *w, uint32_t type)
{
    return tb_shader_form_type_at(w->form, type);
}

static heap_shape shape_of(tb_shader_object object)
{
    switch ((unsigned)object)
    {
    case TB_SHADER_OBJECT_TEXTURE2D:
        return HEAP_TEXTURE_2D;
    case TB_SHADER_OBJECT_TEXTURE2D_ARRAY:
        return HEAP_TEXTURE_2D_ARRAY;
    case TB_SHADER_OBJECT_TEXTURE_CUBE:
        return HEAP_TEXTURE_CUBE;
    case TB_SHADER_OBJECT_RW_TEXTURE2D:
        return HEAP_STORAGE_2D;
    case TB_SHADER_OBJECT_RW_TEXTURE2D_ARRAY:
        return HEAP_STORAGE_2D_ARRAY;
    case TB_SHADER_OBJECT_BYTE_ADDRESS_BUFFER:
    case TB_SHADER_OBJECT_RW_BYTE_ADDRESS_BUFFER:
        return HEAP_BUFFER;
    case TB_SHADER_OBJECT_SAMPLER:
        return HEAP_SAMPLER;
    case TB_SHADER_OBJECT_ACCELERATION_STRUCTURE:
        return HEAP_ACCELERATION;
    default:
        return HEAP_NONE;
    }
}

static uint32_t scalar_type(spv_writer *w, tb_shader_scalar scalar)
{
    switch (scalar)
    {
    case TB_SHADER_SCALAR_BOOL:
        return type_bool(w);
    case TB_SHADER_SCALAR_INT:
        return type_int(w, true);
    case TB_SHADER_SCALAR_UINT:
        return type_uint(w);
    case TB_SHADER_SCALAR_FLOAT:
        return type_float(w);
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
        fail(w, "Vulkan output writes 32-bit numbers and bools only");
        return type_uint(w);
    }
}

static uint32_t logical_type(spv_writer *w, uint32_t index);

static uint32_t struct_type(spv_writer *w, const tb_shader_form_type *type)
{
    uint32_t words[MAX_MEMBERS + 1] = {0};
    if (type->member_count > MAX_MEMBERS)
    {
        fail(w, "Vulkan output writes structs of at most 64 members");
        return type_uint(w);
    }
    for (uint32_t i = 0; i < type->member_count; i++)
    {
        words[i + 1] =
            logical_type(w, tb_shader_form_member_at(w->form, type->first_member + i)->type);
    }
    words[0] = next_id(w);
    instruction(w->globals, TB_SPV_OP_TYPE_STRUCT, words, type->member_count + 1u);
    return words[0];
}

/* The type of a value of the form's type, outside any block. A resource or
 * a sampler is its heap index; a RayQuery is itself, in a local. */
static uint32_t logical_type(spv_writer *w, uint32_t index)
{
    if (w->types[index] != 0)
    {
        return w->types[index];
    }
    const tb_shader_form_type *const type = form_type(w, index);
    uint32_t id = 0;
    switch (type->kind)
    {
    case TB_SHADER_FORM_VOID:
        id = type_void(w);
        break;
    case TB_SHADER_FORM_SCALAR:
        id = scalar_type(w, type->scalar);
        break;
    case TB_SHADER_FORM_VECTOR:
        id = type_vector(w, scalar_type(w, type->scalar), type->columns);
        break;
    case TB_SHADER_FORM_MATRIX: {
        if (type->scalar != TB_SHADER_SCALAR_FLOAT)
        {
            fail(w, "Vulkan output writes matrices of floats only");
        }
        const uint32_t operands[] = {type_vector(w, type_float(w), type->columns), type->rows};
        id = intern(w, TB_SPV_OP_TYPE_MATRIX, 0, operands, 2, 0);
        break;
    }
    case TB_SHADER_FORM_ARRAY: {
        if (type->length == 0)
        {
            fail(w, "Vulkan output writes arrays of a size only");
        }
        const uint32_t operands[] = {logical_type(w, type->element),
                                     constant_uint(w, type->length == 0 ? 1u : type->length)};
        id = intern(w, TB_SPV_OP_TYPE_ARRAY, 0, operands, 2, 0);
        break;
    }
    case TB_SHADER_FORM_STRUCT:
        id = struct_type(w, type);
        break;
    case TB_SHADER_FORM_RESOURCE:
        if (type->object == TB_SHADER_OBJECT_RAY_QUERY)
        {
            capability(w, TB_SPV_CAPABILITY_RAY_QUERY);
            id = intern(w, TB_SPV_OP_TYPE_RAY_QUERY, 0, NULL, 0, 0);
            break;
        }
        if (shape_of(type->object) == HEAP_NONE)
        {
            fail(w, tb_fmt_string(&w->allocator, "Vulkan output does not take %s from a heap yet",
                                  type->name));
        }
        id = type_uint(w);
        break;
    case TB_SHADER_FORM_STRING:
    default:
        fail(w, "Vulkan output does not write strings");
        id = type_uint(w);
        break;
    }
    w->types[index] = id;
    return id;
}

/* An array in a constant buffer's block, with its stride. */
static uint32_t layout_array(spv_writer *w, uint32_t index, uint32_t stride)
{
    const tb_shader_form_type *const type = form_type(w, index);
    const tb_shader_form_type_kind element = form_type(w, type->element)->kind;
    if (element == TB_SHADER_FORM_ARRAY || element == TB_SHADER_FORM_STRUCT)
    {
        fail(w, "Vulkan output lays out arrays of numbers in constant buffers only");
        return logical_type(w, index);
    }
    const uint32_t operands[] = {logical_type(w, type->element), constant_uint(w, type->length)};
    const uint32_t id = intern(w, TB_SPV_OP_TYPE_ARRAY, 0, operands, 2, stride);
    if (interned_last(w, id))
    {
        decorate_value(w, id, TB_SPV_DECORATION_ARRAY_STRIDE, stride);
    }
    return id;
}

/* What a pointer points to: a logical type, or an array laid out in a block. */
static uint32_t pointee_type(spv_writer *w, uint32_t type, const spv_value *pointer)
{
    if (pointer->layout && form_type(w, type)->kind == TB_SHADER_FORM_ARRAY)
    {
        return layout_array(w, type, pointer->stride);
    }
    return logical_type(w, type);
}

/* -------------------------------------------------------------------------
 * Globals.
 * ------------------------------------------------------------------------- */

static const tb_shader_constant_buffer *buffer_named(const spv_writer *w, const char *text)
{
    for (size_t i = 0; i < w->reflection->buffer_count; i++)
    {
        if (tb_str_equal(w->reflection->buffers[i].name, text))
        {
            return &w->reflection->buffers[i];
        }
    }
    return NULL;
}

static const tb_shader_binding *binding_named(const spv_writer *w, const char *text)
{
    for (size_t i = 0; i < w->reflection->binding_count; i++)
    {
        if (tb_str_equal(w->reflection->bindings[i].name, text))
        {
            return &w->reflection->bindings[i];
        }
    }
    return NULL;
}

/* Whether a member of a constant buffer is one the writer lays out: a
 * number, a vector, a float matrix, or an array of one of those. */
static bool lays_out(const spv_writer *w, uint32_t type)
{
    const tb_shader_form_type *found = form_type(w, type);
    if (found->kind == TB_SHADER_FORM_ARRAY)
    {
        found = form_type(w, found->element);
    }
    if (found->kind != TB_SHADER_FORM_SCALAR && found->kind != TB_SHADER_FORM_VECTOR &&
        found->kind != TB_SHADER_FORM_MATRIX)
    {
        return false;
    }
    return found->scalar == TB_SHADER_SCALAR_INT || found->scalar == TB_SHADER_SCALAR_UINT ||
           found->scalar == TB_SHADER_SCALAR_FLOAT;
}

static void decorate_matrix(spv_writer *w, uint32_t block, uint32_t member,
                            const tb_shader_form_member *field, const tb_shader_variable *layout)
{
    uint32_t type = field->type;
    if (form_type(w, type)->kind == TB_SHADER_FORM_ARRAY)
    {
        type = form_type(w, type)->element;
    }
    if (form_type(w, type)->kind != TB_SHADER_FORM_MATRIX)
    {
        return;
    }
    /* HLSL's columns are the rows of the SPIR-V matrix. */
    const bool by_hlsl_rows = layout->variable_class == TB_SHADER_VARIABLE_MATRIX_ROWS;
    decorate_member(w, block, member,
                    by_hlsl_rows ? TB_SPV_DECORATION_COL_MAJOR : TB_SPV_DECORATION_ROW_MAJOR);
    decorate_member_value(w, block, member, TB_SPV_DECORATION_MATRIX_STRIDE, 16);
}

/* A constant buffer as a block: its struct's members at the offsets HLSL
 * packs them at, which the reflection gives. b0 is the push constants; b1
 * and b2 uniform buffers. */
static void constant_block(spv_writer *w, uint32_t index, const tb_shader_form_global *global)
{
    const tb_shader_binding *const binding = binding_named(w, global->name);
    const tb_shader_constant_buffer *const buffer = buffer_named(w, global->name);
    const tb_shader_form_type *const type = form_type(w, global->type);
    if (binding == NULL || buffer == NULL || binding->space != 0 || binding->register_index > 2 ||
        type->kind != TB_SHADER_FORM_STRUCT || buffer->variable_count == 0)
    {
        fail(w, "Vulkan output binds constant buffers at b0, b1 and b2 of space 0 only");
        return;
    }
    const uint32_t start = global->typed_buffer ? buffer->variables[0].first_member : 0u;
    if (start > buffer->variable_count || type->member_count > buffer->variable_count - start ||
        type->member_count > MAX_MEMBERS || type->member_count == 0)
    {
        fail(w, "Vulkan output could not lay out a constant buffer");
        return;
    }
    const bool push = binding->register_index == 0;
    if (push && buffer->size > TB_SPIRV_PUSH_CONSTANT_BYTES)
    {
        fail(w, "Vulkan push constants at b0 hold at most 128 bytes");
        return;
    }
    spv_block *const block = &w->blocks[index];
    block->strides = (uint32_t *)tb_allocator_calloc(&w->allocator, type->member_count,
                                                     sizeof(uint32_t), TB_ALIGN_OF(uint32_t));
    uint32_t words[MAX_MEMBERS + 1] = {0};
    for (uint32_t i = 0; i < type->member_count; i++)
    {
        const tb_shader_form_member *const member =
            tb_shader_form_member_at(w->form, type->first_member + i);
        const tb_shader_variable *const layout = &buffer->variables[start + i];
        if (!lays_out(w, member->type))
        {
            fail(w, "Vulkan output lays out numbers, vectors, matrices and arrays of them in "
                    "constant buffers");
            return;
        }
        const bool array = form_type(w, member->type)->kind == TB_SHADER_FORM_ARRAY;
        block->strides[i] = array ? layout->stride : 0u;
        words[i + 1] =
            array ? layout_array(w, member->type, layout->stride) : logical_type(w, member->type);
    }
    words[0] = next_id(w);
    instruction(w->globals, TB_SPV_OP_TYPE_STRUCT, words, type->member_count + 1u);
    block->type = words[0];
    decorate(w, block->type, TB_SPV_DECORATION_BLOCK);
    for (uint32_t i = 0; i < type->member_count; i++)
    {
        const tb_shader_form_member *const member =
            tb_shader_form_member_at(w->form, type->first_member + i);
        const tb_shader_variable *const layout = &buffer->variables[start + i];
        decorate_member_value(w, block->type, i, TB_SPV_DECORATION_OFFSET, layout->offset);
        decorate_matrix(w, block->type, i, member, layout);
    }
    block->storage = push ? TB_SPV_STORAGE_PUSH_CONSTANT : TB_SPV_STORAGE_UNIFORM;
    const uint32_t variable = next_id(w);
    op(w->globals, TB_SPV_OP_VARIABLE, 3, type_pointer(w, block->storage, block->type), variable,
       block->storage);
    if (!push)
    {
        decorate_value(w, variable, TB_SPV_DECORATION_DESCRIPTOR_SET, TB_SPIRV_CONSTANT_SET);
        decorate_value(w, variable, TB_SPV_DECORATION_BINDING, binding->register_index - 1u);
    }
    name(w, variable, global->name);
    w->global_ids[index] = variable;
}

static bool is_heap_global(const spv_writer *w, const tb_shader_form_global *global)
{
    const tb_shader_form_type *const type = form_type(w, global->type);
    return type->kind == TB_SHADER_FORM_RESOURCE &&
           (type->object == TB_SHADER_OBJECT_RESOURCE_HEAP ||
            type->object == TB_SHADER_OBJECT_SAMPLER_HEAP);
}

/* Each global: constant buffers become blocks, static and groupshared
 * variables private and workgroup variables. */
static void write_globals(spv_writer *w)
{
    const size_t count = tb_array_length(w->form->globals);
    for (size_t i = 0; i < count && w->reason == NULL; i++)
    {
        const tb_shader_form_global *const global =
            TB_ARRAY_AT(w->form->globals, tb_shader_form_global, i);
        if (is_heap_global(w, global))
        {
            continue;
        }
        if (global->space == TB_SHADER_FORM_UNIFORM)
        {
            constant_block(w, (uint32_t)i, global);
        }
        else if (global->space == TB_SHADER_FORM_PRIVATE ||
                 global->space == TB_SHADER_FORM_GROUPSHARED)
        {
            const uint32_t storage = global->space == TB_SHADER_FORM_PRIVATE
                                         ? TB_SPV_STORAGE_PRIVATE
                                         : TB_SPV_STORAGE_WORKGROUP;
            const uint32_t pointer = type_pointer(w, storage, logical_type(w, global->type));
            const uint32_t variable = next_id(w);
            op(w->globals, TB_SPV_OP_VARIABLE, 3, pointer, variable, storage);
            name(w, variable, global->name);
            w->global_ids[i] = variable;
        }
        else
        {
            fail(w, "Vulkan output reaches resources through the descriptor heaps only");
        }
        if (w->global_ids[i] != 0)
        {
            add_interface(w, w->global_ids[i]);
        }
    }
}

/* -------------------------------------------------------------------------
 * The heaps.
 * ------------------------------------------------------------------------- */

static bool is_storage_image(heap_shape shape)
{
    return shape == HEAP_STORAGE_2D || shape == HEAP_STORAGE_2D_ARRAY;
}

/* What an image of a resource type holds. */
static image_kind kind_of(const spv_writer *w, const tb_shader_form_type *resource)
{
    if (resource->element == TB_SHADER_FORM_NONE)
    {
        return IMAGE_FLOAT;
    }
    const tb_shader_form_type *const element = form_type(w, resource->element);
    if (element->scalar == TB_SHADER_SCALAR_INT)
    {
        return IMAGE_INT;
    }
    if (element->scalar == TB_SHADER_SCALAR_UINT)
    {
        return IMAGE_UINT;
    }
    /* A storage image of 8-bit unorm channels names its format, which every
     * Vulkan device reads and writes without the formatless features. */
    if (is_storage_image(shape_of(resource->object)) && element->columns == 4 &&
        tb_str_find(resource->name, 0, tb_str_length(resource->name), "unorm") != TB_STR_NOT_FOUND)
    {
        return IMAGE_UNORM8;
    }
    return IMAGE_FLOAT;
}

static uint32_t image_scalar(spv_writer *w, image_kind kind)
{
    if (kind == IMAGE_INT)
    {
        return type_int(w, true);
    }
    if (kind == IMAGE_UINT)
    {
        return type_uint(w);
    }
    return type_float(w);
}

/* The type of each element of a heap array. */
static uint32_t heap_element(spv_writer *w, heap_shape shape, image_kind kind)
{
    TB_ASSERT(shape < HEAP_SHAPE_COUNT && kind < IMAGE_KIND_COUNT);
    if (w->heap_elements[shape][kind] != 0)
    {
        return w->heap_elements[shape][kind];
    }
    uint32_t id = 0;
    if (shape == HEAP_SAMPLER)
    {
        id = intern(w, TB_SPV_OP_TYPE_SAMPLER, 0, NULL, 0, 0);
    }
    else if (shape == HEAP_ACCELERATION)
    {
        capability(w, TB_SPV_CAPABILITY_RAY_QUERY);
        id = intern(w, TB_SPV_OP_TYPE_ACCELERATION_STRUCTURE, 0, NULL, 0, 0);
    }
    else if (shape == HEAP_BUFFER)
    {
        const uint32_t word = type_uint(w);
        const uint32_t words = intern(w, TB_SPV_OP_TYPE_RUNTIME_ARRAY, 0, &word, 1, 4);
        if (interned_last(w, words))
        {
            decorate_value(w, words, TB_SPV_DECORATION_ARRAY_STRIDE, 4);
        }
        id = next_id(w);
        op(w->globals, TB_SPV_OP_TYPE_STRUCT, 2, id, words);
        decorate(w, id, TB_SPV_DECORATION_BLOCK);
        decorate_member_value(w, id, 0, TB_SPV_DECORATION_OFFSET, 0);
        if (w->stage != TB_SHADER_FORM_STAGE_COMPUTE)
        {
            decorate_member(w, id, 0, TB_SPV_DECORATION_NON_WRITABLE);
        }
    }
    else
    {
        const bool storage = is_storage_image(shape);
        uint32_t format = SPV_FORMAT_UNKNOWN;
        if (kind == IMAGE_UNORM8)
        {
            format = SPV_FORMAT_RGBA8;
        }
        else if (storage)
        {
            capability(w, TB_SPV_CAPABILITY_STORAGE_IMAGE_READ_WITHOUT_FORMAT);
            capability(w, TB_SPV_CAPABILITY_STORAGE_IMAGE_WRITE_WITHOUT_FORMAT);
        }
        const bool arrayed = shape == HEAP_TEXTURE_2D_ARRAY || shape == HEAP_STORAGE_2D_ARRAY;
        const uint32_t operands[] = {image_scalar(w, kind),
                                     shape == HEAP_TEXTURE_CUBE ? (uint32_t)SPV_DIM_CUBE
                                                                : (uint32_t)SPV_DIM_2D,
                                     0,
                                     arrayed ? 1u : 0u,
                                     0,
                                     storage ? 2u : 1u,
                                     format};
        id = intern(w, TB_SPV_OP_TYPE_IMAGE, 0, operands, 7, 0);
    }
    w->heap_elements[shape][kind] = id;
    return id;
}

static uint32_t heap_storage(heap_shape shape)
{
    return shape == HEAP_BUFFER ? TB_SPV_STORAGE_STORAGE_BUFFER : TB_SPV_STORAGE_UNIFORM_CONSTANT;
}

/* The variable of the heap's array of a shape, made where it is first used. */
static uint32_t heap_variable(spv_writer *w, heap_shape shape, image_kind kind)
{
    TB_ASSERT(shape < HEAP_SHAPE_COUNT && kind < IMAGE_KIND_COUNT);
    if (w->heap_variables[shape][kind] != 0)
    {
        return w->heap_variables[shape][kind];
    }
    static const uint32_t bindings[HEAP_SHAPE_COUNT] = {
        TB_SPIRV_SAMPLED_IMAGE_BINDING, TB_SPIRV_SAMPLED_IMAGE_BINDING,
        TB_SPIRV_SAMPLED_IMAGE_BINDING, TB_SPIRV_STORAGE_IMAGE_BINDING,
        TB_SPIRV_STORAGE_IMAGE_BINDING, TB_SPIRV_BUFFER_BINDING,
        TB_SPIRV_SAMPLER_BINDING,       TB_SPIRV_ACCELERATION_BINDING};
    static const char *const names[HEAP_SHAPE_COUNT] = {"ResourceDescriptorHeap.Texture2D",
                                                        "ResourceDescriptorHeap.Texture2DArray",
                                                        "ResourceDescriptorHeap.TextureCube",
                                                        "ResourceDescriptorHeap.RWTexture2D",
                                                        "ResourceDescriptorHeap.RWTexture2DArray",
                                                        "ResourceDescriptorHeap.ByteAddressBuffer",
                                                        "SamplerDescriptorHeap",
                                                        "ResourceDescriptorHeap.Acceleration"};
    static const uint32_t indexing[HEAP_SHAPE_COUNT] = {
        TB_SPV_CAPABILITY_SAMPLED_IMAGE_ARRAY_DYNAMIC_INDEXING,
        TB_SPV_CAPABILITY_SAMPLED_IMAGE_ARRAY_DYNAMIC_INDEXING,
        TB_SPV_CAPABILITY_SAMPLED_IMAGE_ARRAY_DYNAMIC_INDEXING,
        TB_SPV_CAPABILITY_STORAGE_IMAGE_ARRAY_DYNAMIC_INDEXING,
        TB_SPV_CAPABILITY_STORAGE_IMAGE_ARRAY_DYNAMIC_INDEXING,
        TB_SPV_CAPABILITY_STORAGE_BUFFER_ARRAY_DYNAMIC_INDEXING,
        TB_SPV_CAPABILITY_SAMPLED_IMAGE_ARRAY_DYNAMIC_INDEXING,
        TB_SPV_CAPABILITY_RUNTIME_DESCRIPTOR_ARRAY};
    const uint32_t element = heap_element(w, shape, kind);
    const uint32_t array = intern(w, TB_SPV_OP_TYPE_RUNTIME_ARRAY, 0, &element, 1, 0);
    const uint32_t storage = heap_storage(shape);
    const uint32_t id = next_id(w);
    op(w->globals, TB_SPV_OP_VARIABLE, 3, type_pointer(w, storage, array), id, storage);
    decorate_value(w, id, TB_SPV_DECORATION_DESCRIPTOR_SET, TB_SPIRV_HEAP_SET);
    decorate_value(w, id, TB_SPV_DECORATION_BINDING, bindings[shape]);
    name(w, id, names[shape]);
    add_interface(w, id);
    capability(w, TB_SPV_CAPABILITY_RUNTIME_DESCRIPTOR_ARRAY);
    capability(w, indexing[shape]);
    w->heap_variables[shape][kind] = id;
    return id;
}

static bool is_nonuniform(const spv_writer *w, uint32_t id)
{
    for (size_t i = 0; i < w->nonuniform_count; i++)
    {
        if (w->nonuniform[i] == id)
        {
            return true;
        }
    }
    return false;
}

static void mark_nonuniform(spv_writer *w, uint32_t id)
{
    if (w->nonuniform_count == w->nonuniform_capacity)
    {
        const size_t capacity = w->nonuniform_capacity == 0 ? 16u : w->nonuniform_capacity * 2u;
        uint32_t *const grown = (uint32_t *)tb_allocator_calloc(
            &w->allocator, capacity, sizeof(uint32_t), TB_ALIGN_OF(uint32_t));
        if (w->nonuniform_count > 0)
        {
            memcpy(grown, w->nonuniform, w->nonuniform_count * sizeof(uint32_t));
        }
        w->nonuniform = grown;
        w->nonuniform_capacity = capacity;
    }
    w->nonuniform[w->nonuniform_count++] = id;
}

/* The pointer to a heap array's element at an index. */
static uint32_t heap_pointer(spv_writer *w, heap_shape shape, image_kind kind, uint32_t index)
{
    const uint32_t variable = heap_variable(w, shape, kind);
    const uint32_t pointer = type_pointer(w, heap_storage(shape), heap_element(w, shape, kind));
    const uint32_t id = make(w, TB_SPV_OP_ACCESS_CHAIN, pointer, 2, variable, index);
    if (is_nonuniform(w, index))
    {
        static const uint32_t nonuniform[HEAP_SHAPE_COUNT] = {
            TB_SPV_CAPABILITY_SAMPLED_IMAGE_ARRAY_NON_UNIFORM_INDEXING,
            TB_SPV_CAPABILITY_SAMPLED_IMAGE_ARRAY_NON_UNIFORM_INDEXING,
            TB_SPV_CAPABILITY_SAMPLED_IMAGE_ARRAY_NON_UNIFORM_INDEXING,
            TB_SPV_CAPABILITY_STORAGE_IMAGE_ARRAY_NON_UNIFORM_INDEXING,
            TB_SPV_CAPABILITY_STORAGE_IMAGE_ARRAY_NON_UNIFORM_INDEXING,
            TB_SPV_CAPABILITY_STORAGE_BUFFER_ARRAY_NON_UNIFORM_INDEXING,
            TB_SPV_CAPABILITY_SAMPLED_IMAGE_ARRAY_NON_UNIFORM_INDEXING,
            TB_SPV_CAPABILITY_SHADER_NON_UNIFORM};
        capability(w, TB_SPV_CAPABILITY_SHADER_NON_UNIFORM);
        capability(w, nonuniform[shape]);
        decorate(w, id, TB_SPV_DECORATION_NON_UNIFORM);
    }
    return id;
}

/* The descriptor at a heap index: an image, a sampler or an acceleration structure. */
static uint32_t heap_load(spv_writer *w, heap_shape shape, image_kind kind, uint32_t index)
{
    const uint32_t pointer = heap_pointer(w, shape, kind, index);
    const uint32_t id = make(w, TB_SPV_OP_LOAD, heap_element(w, shape, kind), 1, pointer);
    if (is_nonuniform(w, index))
    {
        decorate(w, id, TB_SPV_DECORATION_NON_UNIFORM);
    }
    return id;
}

/* The word at a word index of the byte-address buffer at a heap index. */
static uint32_t buffer_word(spv_writer *w, uint32_t buffer, uint32_t word)
{
    const uint32_t variable = heap_variable(w, HEAP_BUFFER, IMAGE_FLOAT);
    const uint32_t pointer = type_pointer(w, TB_SPV_STORAGE_STORAGE_BUFFER, type_uint(w));
    const uint32_t id =
        make(w, TB_SPV_OP_ACCESS_CHAIN, pointer, 4, variable, buffer, constant_uint(w, 0), word);
    if (is_nonuniform(w, buffer))
    {
        capability(w, TB_SPV_CAPABILITY_SHADER_NON_UNIFORM);
        capability(w, TB_SPV_CAPABILITY_STORAGE_BUFFER_ARRAY_NON_UNIFORM_INDEXING);
        decorate(w, id, TB_SPV_DECORATION_NON_UNIFORM);
    }
    return id;
}

/* -------------------------------------------------------------------------
 * Shapes of values.
 * ------------------------------------------------------------------------- */

static const tb_shader_form_expression *expression_at(const spv_writer *w, uint32_t index)
{
    return tb_shader_form_expression_at(w->function, index);
}

static uint32_t operand_at(const spv_writer *w, uint32_t first, uint32_t at)
{
    return tb_shader_form_operand_at(w->function, first + at);
}

/* The value of an expression; it must have been evaluated. */
static uint32_t value_of(spv_writer *w, uint32_t expression)
{
    const uint32_t id = w->values[expression].id;
    if (id == 0)
    {
        fail(w, "Vulkan output used a value before the form evaluated it");
        return constant_uint(w, 0);
    }
    return id;
}

static uint32_t argument_value(spv_writer *w, uint32_t first, uint32_t at)
{
    return value_of(w, operand_at(w, first, at));
}

static const tb_shader_form_type *argument_type(const spv_writer *w, uint32_t first, uint32_t at)
{
    return form_type(w, expression_at(w, operand_at(w, first, at))->type);
}

static uint32_t components_of(const tb_shader_form_type *type)
{
    if (type->kind == TB_SHADER_FORM_VECTOR)
    {
        return type->columns;
    }
    return 1;
}

static bool is_float(const tb_shader_form_type *type)
{
    return type->scalar == TB_SHADER_SCALAR_FLOAT;
}

static bool is_signed(const tb_shader_form_type *type)
{
    return type->scalar == TB_SHADER_SCALAR_INT;
}

static bool is_bool(const tb_shader_form_type *type)
{
    return type->scalar == TB_SHADER_SCALAR_BOOL;
}

/* A constant of a scalar or vector type, of each component `number`. */
static uint32_t constant_typed(spv_writer *w, const tb_shader_form_type *found, uint32_t type,
                               double number)
{
    uint32_t component = 0;
    if (is_float(found))
    {
        component = constant_float(w, (float)number);
    }
    else if (is_signed(found))
    {
        component = constant_int(w, (int32_t)number);
    }
    else if (is_bool(found))
    {
        component = constant_bool(w, number != 0.0);
    }
    else
    {
        component = constant_uint(w, (uint32_t)number);
    }
    return constant_splat(w, type, component, components_of(found));
}

static uint32_t constant_shaped(spv_writer *w, uint32_t type, double number)
{
    return constant_typed(w, form_type(w, type), logical_type(w, type), number);
}

/* A vector of `count` copies of a value; the value for one. */
static uint32_t splat(spv_writer *w, uint32_t vector, uint32_t value, uint32_t count)
{
    if (count <= 1)
    {
        return value;
    }
    const uint32_t parts[] = {value, value, value, value};
    return make_list(w, TB_SPV_OP_COMPOSITE_CONSTRUCT, vector, parts, count);
}

/* The first `count` components of a four-component vector, as a vector of
 * `count` or its first component. */
static uint32_t first_components(spv_writer *w, uint32_t type, uint32_t value, uint32_t count)
{
    if (count >= 4)
    {
        return value;
    }
    if (count == 1)
    {
        return make(w, TB_SPV_OP_COMPOSITE_EXTRACT, type, 2, value, 0);
    }
    if (count == 2)
    {
        return make(w, TB_SPV_OP_VECTOR_SHUFFLE, type, 4, value, value, 0, 1);
    }
    return make(w, TB_SPV_OP_VECTOR_SHUFFLE, type, 5, value, value, 0, 1, 2);
}

/* An operation on each column of a matrix, or on two matrices column by
 * column, as SPIR-V's arithmetic takes no matrices. */
static uint32_t by_columns(spv_writer *w, uint32_t opcode, uint32_t type, uint32_t left,
                           uint32_t right)
{
    const tb_shader_form_type *const matrix = form_type(w, type);
    const uint32_t column = type_vector(w, type_float(w), matrix->columns);
    uint32_t columns[4] = {0};
    TB_ASSERT(matrix->rows <= 4u);
    for (uint32_t i = 0; i < matrix->rows; i++)
    {
        const uint32_t a = make(w, TB_SPV_OP_COMPOSITE_EXTRACT, column, 2, left, i);
        if (right == 0)
        {
            columns[i] = make(w, opcode, column, 1, a);
        }
        else
        {
            const uint32_t b = make(w, TB_SPV_OP_COMPOSITE_EXTRACT, column, 2, right, i);
            columns[i] = make(w, opcode, column, 2, a, b);
        }
    }
    return make_list(w, TB_SPV_OP_COMPOSITE_CONSTRUCT, logical_type(w, type), columns,
                     matrix->rows);
}

static uint32_t glsl(spv_writer *w, uint32_t type, uint32_t instruction_number, uint32_t count,
                     uint32_t a, uint32_t b, uint32_t c)
{
    if (count == 1)
    {
        return make(w, TB_SPV_OP_EXT_INST, type, 3, w->glsl, instruction_number, a);
    }
    if (count == 2)
    {
        return make(w, TB_SPV_OP_EXT_INST, type, 4, w->glsl, instruction_number, a, b);
    }
    return make(w, TB_SPV_OP_EXT_INST, type, 5, w->glsl, instruction_number, a, b, c);
}

/* A value of a number type compared with zero: a bool of its shape. */
static uint32_t not_zero_typed(spv_writer *w, const tb_shader_form_type *found, uint32_t type,
                               uint32_t value)
{
    if (is_bool(found))
    {
        return value;
    }
    const uint32_t result = type_vector(w, type_bool(w), components_of(found));
    return make(w, is_float(found) ? TB_SPV_OP_F_UNORD_NOT_EQUAL : TB_SPV_OP_I_NOT_EQUAL, result, 2,
                value, constant_typed(w, found, type, 0.0));
}

static uint32_t not_zero(spv_writer *w, uint32_t type, uint32_t value)
{
    return not_zero_typed(w, form_type(w, type), logical_type(w, type), value);
}

/* The 32-bit scalars, for values the stage gives that the form has no type of. */
static const tb_shader_form_type int_scalar = {
    .kind = TB_SHADER_FORM_SCALAR, .scalar = TB_SHADER_SCALAR_INT, .rows = 1, .columns = 1};
static const tb_shader_form_type uint_scalar = {
    .kind = TB_SHADER_FORM_SCALAR, .scalar = TB_SHADER_SCALAR_UINT, .rows = 1, .columns = 1};

/* -------------------------------------------------------------------------
 * Expressions.
 * ------------------------------------------------------------------------- */

static uint32_t literal(spv_writer *w, const tb_shader_form_expression *expression)
{
    const tb_shader_form_type *const type = form_type(w, expression->type);
    const uint32_t bits = (uint32_t)expression->value.bits;
    switch (type->scalar)
    {
    case TB_SHADER_SCALAR_BOOL:
        return constant_bool(w, bits != 0);
    case TB_SHADER_SCALAR_INT:
        return constant(w, type_int(w, true), bits);
    case TB_SHADER_SCALAR_UINT:
        return constant_uint(w, bits);
    case TB_SHADER_SCALAR_FLOAT:
        return constant_float(w, (float)expression->value.value);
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
        fail(w, "Vulkan output writes 32-bit literals only");
        return constant_uint(w, 0);
    }
}

/* A pointer one step into what another points to. */
static spv_value access_pointer(spv_writer *w, const tb_shader_form_expression *expression,
                                uint32_t base_index, uint32_t index, bool constant_index)
{
    const spv_value *const base = &w->values[base_index];
    const tb_shader_form_expression *const base_expression = expression_at(w, base_index);
    spv_value result = {0};
    result.storage = base->storage;
    result.layout = base->layout;
    if (base->layout && form_type(w, base_expression->type)->kind == TB_SHADER_FORM_STRUCT &&
        base_expression->kind == TB_SHADER_FORM_GLOBAL && constant_index)
    {
        result.stride = w->blocks[base_expression->index].strides[index];
    }
    const uint32_t step = constant_index ? constant_uint(w, index) : index;
    const uint32_t pointer =
        type_pointer(w, base->storage, pointee_type(w, expression->type, &result));
    result.id = make(w, TB_SPV_OP_ACCESS_CHAIN, pointer, 2, base->id, step);
    return result;
}

/* A load through a pointer that is no texel. */
static uint32_t load(spv_writer *w, const tb_shader_form_expression *expression,
                     uint32_t pointer_index)
{
    const spv_value *const pointer = &w->values[pointer_index];
    const tb_shader_form_expression *const from = expression_at(w, pointer_index);
    const tb_shader_form_type *const type = form_type(w, expression->type);
    if (pointer->layout && from->kind == TB_SHADER_FORM_GLOBAL &&
        type->kind == TB_SHADER_FORM_STRUCT)
    {
        const uint32_t whole = make(w, TB_SPV_OP_LOAD, w->blocks[from->index].type, 1, pointer->id);
        return make(w, TB_SPV_OP_COPY_LOGICAL, logical_type(w, expression->type), 1, whole);
    }
    const uint32_t loaded =
        make(w, TB_SPV_OP_LOAD, pointee_type(w, expression->type, pointer), 1, pointer->id);
    if (pointer->layout && type->kind == TB_SHADER_FORM_ARRAY)
    {
        return make(w, TB_SPV_OP_COPY_LOGICAL, logical_type(w, expression->type), 1, loaded);
    }
    return loaded;
}

/* The coordinates and level of a texel: `t[p]`, `t.mips[m][p]`. */
typedef struct texel_place
{
    heap_shape shape;
    image_kind kind;
    uint32_t handle;
    uint32_t coordinate;
    uint32_t level; /* 0 for none. */
    const tb_shader_form_type *element;
} texel_place;

static bool texel_of(spv_writer *w, uint32_t texel, texel_place *place)
{
    const tb_shader_form_expression *const expression = expression_at(w, texel);
    const tb_shader_form_type *const resource =
        form_type(w, expression_at(w, expression->operands[0])->type);
    place->shape = shape_of(resource->object);
    place->kind = kind_of(w, resource);
    place->handle = value_of(w, expression->operands[0]);
    place->coordinate = value_of(w, expression->operands[1]);
    place->element = form_type(w, expression->type);
    place->level = expression->index == 1 ? value_of(w, expression->operands[2]) : 0u;
    if (expression->index == 2 || place->shape == HEAP_BUFFER || place->shape == HEAP_SAMPLER ||
        place->shape == HEAP_NONE || place->shape == HEAP_TEXTURE_CUBE ||
        place->element->kind == TB_SHADER_FORM_STRUCT)
    {
        fail(w, "Vulkan output indexes 2D textures and 2D texture arrays only");
        return false;
    }
    return true;
}

static uint32_t four_of(spv_writer *w, image_kind kind)
{
    return type_vector(w, image_scalar(w, kind), 4);
}

static uint32_t texel_load(spv_writer *w, const tb_shader_form_expression *expression,
                           uint32_t texel)
{
    texel_place place = TB_ZERO;
    if (!texel_of(w, texel, &place))
    {
        return constant_uint(w, 0);
    }
    const uint32_t image = heap_load(w, place.shape, place.kind, place.handle);
    uint32_t four = 0;
    if (is_storage_image(place.shape))
    {
        four = make(w, TB_SPV_OP_IMAGE_READ, four_of(w, place.kind), 2, image, place.coordinate);
    }
    else
    {
        const uint32_t level = place.level != 0 ? place.level : constant_uint(w, 0);
        four = make(w, TB_SPV_OP_IMAGE_FETCH, four_of(w, place.kind), 4, image, place.coordinate,
                    SPV_IMAGE_OPERAND_LOD, level);
    }
    return first_components(w, logical_type(w, expression->type), four,
                            components_of(place.element));
}

/* A value widened to four components, the rest zero, as an image takes. */
static uint32_t widen(spv_writer *w, image_kind kind, uint32_t value, uint32_t count)
{
    if (count >= 4)
    {
        return value;
    }
    const uint32_t scalar = image_scalar(w, kind);
    const uint32_t zero = kind == IMAGE_INT    ? constant_int(w, 0)
                          : kind == IMAGE_UINT ? constant_uint(w, 0)
                                               : constant_float(w, 0.0f);
    uint32_t parts[4] = {zero, zero, zero, zero};
    if (count == 1)
    {
        parts[0] = value;
    }
    else
    {
        for (uint32_t i = 0; i < count; i++)
        {
            parts[i] = make(w, TB_SPV_OP_COMPOSITE_EXTRACT, scalar, 2, value, i);
        }
    }
    return make_list(w, TB_SPV_OP_COMPOSITE_CONSTRUCT, four_of(w, kind), parts, 4);
}

static void texel_store(spv_writer *w, uint32_t texel, uint32_t value)
{
    texel_place place = TB_ZERO;
    if (!texel_of(w, texel, &place))
    {
        return;
    }
    if (!is_storage_image(place.shape) || place.level != 0)
    {
        fail(w, "Vulkan output stores to writable textures only");
        return;
    }
    const uint32_t image = heap_load(w, place.shape, place.kind, place.handle);
    op(w->code, TB_SPV_OP_IMAGE_WRITE, 3, image, place.coordinate,
       widen(w, place.kind, value, components_of(place.element)));
}

/* A value of a source type converted to a target type of the same shape:
 * its SPIR-V type `type`. */
static uint32_t convert(spv_writer *w, const tb_shader_form_type *target, uint32_t type,
                        const tb_shader_form_type *source, uint32_t source_type, uint32_t value)
{
    if (target->scalar == source->scalar)
    {
        return value;
    }
    if (target->kind == TB_SHADER_FORM_MATRIX || source->kind == TB_SHADER_FORM_MATRIX)
    {
        fail(w, "Vulkan output converts matrices of floats only");
        return value;
    }
    if (is_bool(source))
    {
        return make(w, TB_SPV_OP_SELECT, type, 3, value, constant_typed(w, target, type, 1.0),
                    constant_typed(w, target, type, 0.0));
    }
    if (is_bool(target))
    {
        return not_zero_typed(w, source, source_type, value);
    }
    if (is_float(source))
    {
        return make(w, is_signed(target) ? TB_SPV_OP_CONVERT_F_TO_S : TB_SPV_OP_CONVERT_F_TO_U,
                    type, 1, value);
    }
    if (is_float(target))
    {
        return make(w, is_signed(source) ? TB_SPV_OP_CONVERT_S_TO_F : TB_SPV_OP_CONVERT_U_TO_F,
                    type, 1, value);
    }
    return make(w, TB_SPV_OP_BITCAST, type, 1, value);
}

static uint32_t unary(spv_writer *w, const tb_shader_form_expression *expression)
{
    const tb_shader_form_type *const type = form_type(w, expression->type);
    const uint32_t value = value_of(w, expression->operands[0]);
    uint32_t opcode = 0;
    if (expression->op == TB_SHADER_FORM_OP_NEGATE)
    {
        opcode = is_float(type) ? TB_SPV_OP_F_NEGATE : TB_SPV_OP_S_NEGATE;
    }
    else if (expression->op == TB_SHADER_FORM_OP_NOT)
    {
        opcode = TB_SPV_OP_LOGICAL_NOT;
    }
    else if (expression->op == TB_SHADER_FORM_OP_BIT_NOT)
    {
        opcode = TB_SPV_OP_NOT;
    }
    else
    {
        fail(w, "Vulkan output met an unknown unary operator");
        return value;
    }
    if (type->kind == TB_SHADER_FORM_MATRIX)
    {
        return by_columns(w, opcode, expression->type, value, 0);
    }
    return make(w, opcode, logical_type(w, expression->type), 1, value);
}

/* The opcode of a binary operator on operands of a type. */
static uint32_t binary_opcode(spv_writer *w, tb_shader_form_op operator_kind,
                              const tb_shader_form_type *operand)
{
    const bool real = is_float(operand);
    const bool signed_int = is_signed(operand);
    const bool logical = is_bool(operand);
    switch (operator_kind)
    {
    case TB_SHADER_FORM_OP_ADD:
        return real ? TB_SPV_OP_F_ADD : TB_SPV_OP_I_ADD;
    case TB_SHADER_FORM_OP_SUBTRACT:
        return real ? TB_SPV_OP_F_SUB : TB_SPV_OP_I_SUB;
    case TB_SHADER_FORM_OP_MULTIPLY:
        return real ? TB_SPV_OP_F_MUL : TB_SPV_OP_I_MUL;
    case TB_SHADER_FORM_OP_DIVIDE:
        return real ? TB_SPV_OP_F_DIV : signed_int ? TB_SPV_OP_S_DIV : TB_SPV_OP_U_DIV;
    case TB_SHADER_FORM_OP_REMAINDER:
        return real ? TB_SPV_OP_F_REM : signed_int ? TB_SPV_OP_S_REM : TB_SPV_OP_U_MOD;
    case TB_SHADER_FORM_OP_SHIFT_LEFT:
        return TB_SPV_OP_SHIFT_LEFT_LOGICAL;
    case TB_SHADER_FORM_OP_SHIFT_RIGHT:
        return signed_int ? TB_SPV_OP_SHIFT_RIGHT_ARITHMETIC : TB_SPV_OP_SHIFT_RIGHT_LOGICAL;
    case TB_SHADER_FORM_OP_BIT_AND:
        return logical ? TB_SPV_OP_LOGICAL_AND : TB_SPV_OP_BITWISE_AND;
    case TB_SHADER_FORM_OP_BIT_OR:
        return logical ? TB_SPV_OP_LOGICAL_OR : TB_SPV_OP_BITWISE_OR;
    case TB_SHADER_FORM_OP_BIT_XOR:
        return logical ? TB_SPV_OP_LOGICAL_NOT_EQUAL : TB_SPV_OP_BITWISE_XOR;
    case TB_SHADER_FORM_OP_AND:
        return TB_SPV_OP_LOGICAL_AND;
    case TB_SHADER_FORM_OP_OR:
        return TB_SPV_OP_LOGICAL_OR;
    case TB_SHADER_FORM_OP_EQUAL:
        return logical ? TB_SPV_OP_LOGICAL_EQUAL : real ? TB_SPV_OP_F_ORD_EQUAL : TB_SPV_OP_I_EQUAL;
    case TB_SHADER_FORM_OP_NOT_EQUAL:
        return logical ? TB_SPV_OP_LOGICAL_NOT_EQUAL
               : real  ? TB_SPV_OP_F_UNORD_NOT_EQUAL
                       : TB_SPV_OP_I_NOT_EQUAL;
    case TB_SHADER_FORM_OP_LESS:
        return real         ? TB_SPV_OP_F_ORD_LESS_THAN
               : signed_int ? TB_SPV_OP_S_LESS_THAN
                            : TB_SPV_OP_U_LESS_THAN;
    case TB_SHADER_FORM_OP_LESS_EQUAL:
        return real         ? TB_SPV_OP_F_ORD_LESS_THAN_EQUAL
               : signed_int ? TB_SPV_OP_S_LESS_THAN_EQUAL
                            : TB_SPV_OP_U_LESS_THAN_EQUAL;
    case TB_SHADER_FORM_OP_GREATER:
        return real         ? TB_SPV_OP_F_ORD_GREATER_THAN
               : signed_int ? TB_SPV_OP_S_GREATER_THAN
                            : TB_SPV_OP_U_GREATER_THAN;
    case TB_SHADER_FORM_OP_GREATER_EQUAL:
        return real         ? TB_SPV_OP_F_ORD_GREATER_THAN_EQUAL
               : signed_int ? TB_SPV_OP_S_GREATER_THAN_EQUAL
                            : TB_SPV_OP_U_GREATER_THAN_EQUAL;
    case TB_SHADER_FORM_OP_NONE:
    case TB_SHADER_FORM_OP_NEGATE:
    case TB_SHADER_FORM_OP_NOT:
    case TB_SHADER_FORM_OP_BIT_NOT:
    default:
        fail(w, "Vulkan output met an unknown binary operator");
        return TB_SPV_OP_I_ADD;
    }
}

static uint32_t binary(spv_writer *w, const tb_shader_form_expression *expression)
{
    const uint32_t operand_type = expression_at(w, expression->operands[0])->type;
    const tb_shader_form_type *const operand = form_type(w, operand_type);
    const uint32_t left = value_of(w, expression->operands[0]);
    uint32_t right = value_of(w, expression->operands[1]);
    const uint32_t opcode = binary_opcode(w, expression->op, operand);
    if (operand->kind == TB_SHADER_FORM_MATRIX)
    {
        if (expression->op >= TB_SHADER_FORM_OP_EQUAL)
        {
            fail(w, "Vulkan output does not compare matrices");
            return left;
        }
        return by_columns(w, opcode, operand_type, left, right);
    }
    if (expression->op == TB_SHADER_FORM_OP_SHIFT_LEFT ||
        expression->op == TB_SHADER_FORM_OP_SHIFT_RIGHT)
    {
        /* HLSL takes a shift's count modulo the width, as SPIR-V does not. */
        right = make(w, TB_SPV_OP_BITWISE_AND, logical_type(w, operand_type), 2, right,
                     constant_shaped(w, operand_type, 31.0));
    }
    return make(w, opcode, logical_type(w, expression->type), 2, left, right);
}

static uint32_t dot(spv_writer *w, uint32_t type, const tb_shader_form_type *operand, uint32_t left,
                    uint32_t right)
{
    if (operand->kind != TB_SHADER_FORM_VECTOR)
    {
        return make(w, is_float(operand) ? TB_SPV_OP_F_MUL : TB_SPV_OP_I_MUL, type, 2, left, right);
    }
    if (is_float(operand))
    {
        return make(w, TB_SPV_OP_DOT, type, 2, left, right);
    }
    const uint32_t vector = type_vector(w, type, operand->columns);
    const uint32_t product = make(w, TB_SPV_OP_I_MUL, vector, 2, left, right);
    uint32_t sum = make(w, TB_SPV_OP_COMPOSITE_EXTRACT, type, 2, product, 0);
    for (uint32_t i = 1; i < operand->columns; i++)
    {
        const uint32_t part = make(w, TB_SPV_OP_COMPOSITE_EXTRACT, type, 2, product, i);
        sum = make(w, TB_SPV_OP_I_ADD, type, 2, sum, part);
    }
    return sum;
}

/* mul(), in the transposed matrices DXC writes. */
static uint32_t multiply(spv_writer *w, const tb_shader_form_expression *expression)
{
    const uint32_t first = expression->first_operand;
    const tb_shader_form_type *const a = argument_type(w, first, 0);
    const tb_shader_form_type *const b = argument_type(w, first, 1);
    const uint32_t left = argument_value(w, first, 0);
    const uint32_t right = argument_value(w, first, 1);
    const uint32_t type = logical_type(w, expression->type);
    const bool a_matrix = a->kind == TB_SHADER_FORM_MATRIX;
    const bool b_matrix = b->kind == TB_SHADER_FORM_MATRIX;
    const bool a_vector = a->kind == TB_SHADER_FORM_VECTOR;
    const bool b_vector = b->kind == TB_SHADER_FORM_VECTOR;
    if (!is_float(a) && (a_matrix || b_matrix))
    {
        fail(w, "Vulkan output multiplies matrices of floats only");
        return left;
    }
    if (a_matrix && b_matrix)
    {
        return make(w, TB_SPV_OP_MATRIX_TIMES_MATRIX, type, 2, right, left);
    }
    if (a_matrix && b_vector)
    {
        return make(w, TB_SPV_OP_VECTOR_TIMES_MATRIX, type, 2, right, left);
    }
    if (a_vector && b_matrix)
    {
        return make(w, TB_SPV_OP_MATRIX_TIMES_VECTOR, type, 2, right, left);
    }
    if (a_matrix || b_matrix)
    {
        return make(w, TB_SPV_OP_MATRIX_TIMES_SCALAR, type, 2, a_matrix ? left : right,
                    a_matrix ? right : left);
    }
    if (a_vector && b_vector)
    {
        return dot(w, type, a, left, right);
    }
    if (a_vector || b_vector)
    {
        const uint32_t vector = a_vector ? left : right;
        const uint32_t scalar = a_vector ? right : left;
        const tb_shader_form_type *const shape = a_vector ? a : b;
        if (is_float(shape))
        {
            return make(w, TB_SPV_OP_VECTOR_TIMES_SCALAR, type, 2, vector, scalar);
        }
        return make(w, TB_SPV_OP_I_MUL, type, 2, vector, splat(w, type, scalar, shape->columns));
    }
    return make(w, is_float(a) ? TB_SPV_OP_F_MUL : TB_SPV_OP_I_MUL, type, 2, left, right);
}

/* A GLSL.std.450 instruction chosen by the component of the first argument. */
static uint32_t by_component(spv_writer *w, const tb_shader_form_expression *expression,
                             uint32_t real, uint32_t signed_int, uint32_t unsigned_int)
{
    const uint32_t first = expression->first_operand;
    const tb_shader_form_type *const type = argument_type(w, first, 0);
    const uint32_t which = is_float(type) ? real : is_signed(type) ? signed_int : unsigned_int;
    const uint32_t count = expression->operand_count;
    const uint32_t a = argument_value(w, first, 0);
    const uint32_t b = count > 1 ? argument_value(w, first, 1) : 0u;
    const uint32_t c = count > 2 ? argument_value(w, first, 2) : 0u;
    if (which == 0)
    {
        return a;
    }
    return glsl(w, logical_type(w, expression->type), which, count, a, b, c);
}

/* A GLSL.std.450 instruction of floats. */
static uint32_t real_function(spv_writer *w, const tb_shader_form_expression *expression,
                              uint32_t which)
{
    return by_component(w, expression, which, 0, 0);
}

static uint32_t sample(spv_writer *w, const tb_shader_form_expression *expression,
                       const tb_shader_form_type *resource, uint32_t method)
{
    const uint32_t first = expression->first_operand;
    const heap_shape shape = shape_of(resource->object);
    const image_kind kind = kind_of(w, resource);
    if (shape != HEAP_TEXTURE_2D && shape != HEAP_TEXTURE_2D_ARRAY && shape != HEAP_TEXTURE_CUBE)
    {
        fail(w, "Vulkan output samples 2D textures, 2D texture arrays and cubes only");
        return constant_uint(w, 0);
    }
    const uint32_t image = heap_load(w, shape, kind, argument_value(w, first, 0));
    const uint32_t sampler = heap_load(w, HEAP_SAMPLER, IMAGE_FLOAT, argument_value(w, first, 1));
    const uint32_t element = heap_element(w, shape, kind);
    const uint32_t sampled_type = intern(w, TB_SPV_OP_TYPE_SAMPLED_IMAGE, 0, &element, 1, 0);
    const uint32_t combined = make(w, TB_SPV_OP_SAMPLED_IMAGE, sampled_type, 2, image, sampler);
    if (is_nonuniform(w, argument_value(w, first, 0)) ||
        is_nonuniform(w, argument_value(w, first, 1)))
    {
        decorate(w, combined, TB_SPV_DECORATION_NON_UNIFORM);
    }
    const uint32_t coordinate = argument_value(w, first, 2);
    const uint32_t four = four_of(w, kind);
    uint32_t result = 0;
    const bool implicit = w->stage == TB_SHADER_FORM_STAGE_PIXEL;
    if (method == TB_SHADER_METHOD_SAMPLE && expression->operand_count == 3)
    {
        result = implicit
                     ? make(w, TB_SPV_OP_IMAGE_SAMPLE_IMPLICIT_LOD, four, 2, combined, coordinate)
                     : make(w, TB_SPV_OP_IMAGE_SAMPLE_EXPLICIT_LOD, four, 4, combined, coordinate,
                            SPV_IMAGE_OPERAND_LOD, constant_float(w, 0.0f));
    }
    else if (method == TB_SHADER_METHOD_SAMPLE_LEVEL && expression->operand_count == 4)
    {
        result = make(w, TB_SPV_OP_IMAGE_SAMPLE_EXPLICIT_LOD, four, 4, combined, coordinate,
                      SPV_IMAGE_OPERAND_LOD, argument_value(w, first, 3));
    }
    else if (method == TB_SHADER_METHOD_SAMPLE_BIAS && expression->operand_count == 4 && implicit)
    {
        result = make(w, TB_SPV_OP_IMAGE_SAMPLE_IMPLICIT_LOD, four, 4, combined, coordinate,
                      SPV_IMAGE_OPERAND_BIAS, argument_value(w, first, 3));
    }
    else if (method == TB_SHADER_METHOD_SAMPLE_GRAD && expression->operand_count == 5)
    {
        result =
            make(w, TB_SPV_OP_IMAGE_SAMPLE_EXPLICIT_LOD, four, 5, combined, coordinate,
                 SPV_IMAGE_OPERAND_GRAD, argument_value(w, first, 3), argument_value(w, first, 4));
    }
    else
    {
        fail(w, "Vulkan output does not write this form of sampling yet");
        return constant_uint(w, 0);
    }
    return first_components(w, logical_type(w, expression->type), result,
                            components_of(form_type(w, expression->type)));
}

/* `t.Load(p)`: a texel of a level, the last component of `p`. */
static uint32_t load_texel(spv_writer *w, const tb_shader_form_expression *expression,
                           const tb_shader_form_type *resource)
{
    const uint32_t first = expression->first_operand;
    const heap_shape shape = shape_of(resource->object);
    const image_kind kind = kind_of(w, resource);
    const tb_shader_form_type *const location = argument_type(w, first, 1);
    const uint32_t place = argument_value(w, first, 1);
    const uint32_t four = four_of(w, kind);
    if (shape != HEAP_TEXTURE_2D && shape != HEAP_TEXTURE_2D_ARRAY && !is_storage_image(shape))
    {
        fail(w, "Vulkan output loads texels of 2D textures and 2D texture arrays only");
        return constant_uint(w, 0);
    }
    const uint32_t image = heap_load(w, shape, kind, argument_value(w, first, 0));
    uint32_t result = 0;
    if (is_storage_image(shape) && expression->operand_count == 2)
    {
        result = make(w, TB_SPV_OP_IMAGE_READ, four, 2, image, place);
    }
    else if ((shape == HEAP_TEXTURE_2D || shape == HEAP_TEXTURE_2D_ARRAY) &&
             expression->operand_count == 2 && location->kind == TB_SHADER_FORM_VECTOR)
    {
        const uint32_t components = location->columns - 1u;
        const uint32_t scalar = scalar_type(w, location->scalar);
        const uint32_t coordinate =
            first_components(w, type_vector(w, scalar, components), place, components);
        const uint32_t level =
            make(w, TB_SPV_OP_COMPOSITE_EXTRACT, scalar, 2, place, location->columns - 1u);
        result = make(w, TB_SPV_OP_IMAGE_FETCH, four, 4, image, coordinate, SPV_IMAGE_OPERAND_LOD,
                      level);
    }
    else
    {
        fail(w, "Vulkan output loads texels of 2D textures and 2D texture arrays only");
        return constant_uint(w, 0);
    }
    return first_components(w, logical_type(w, expression->type), result,
                            components_of(form_type(w, expression->type)));
}

/* `b.Load<T>(offset)` and Load2 to Load4: words from a byte offset. */
static uint32_t load_bytes(spv_writer *w, const tb_shader_form_expression *expression)
{
    const uint32_t first = expression->first_operand;
    const tb_shader_form_type *const type = form_type(w, expression->type);
    if (expression->operand_count != 2 ||
        (type->kind != TB_SHADER_FORM_SCALAR && type->kind != TB_SHADER_FORM_VECTOR) ||
        is_bool(type))
    {
        fail(w, "Vulkan output loads 32-bit numbers and vectors of them from buffers");
        return constant_uint(w, 0);
    }
    const uint32_t buffer = argument_value(w, first, 0);
    const uint32_t word = make(w, TB_SPV_OP_SHIFT_RIGHT_LOGICAL, type_uint(w), 2,
                               argument_value(w, first, 1), constant_uint(w, 2));
    const uint32_t count = components_of(type);
    uint32_t words[4] = {0};
    for (uint32_t i = 0; i < count; i++)
    {
        const uint32_t at =
            i == 0 ? word : make(w, TB_SPV_OP_I_ADD, type_uint(w), 2, word, constant_uint(w, i));
        words[i] = make(w, TB_SPV_OP_LOAD, type_uint(w), 1, buffer_word(w, buffer, at));
    }
    const uint32_t bits_type = type_vector(w, type_uint(w), count);
    const uint32_t bits =
        count == 1 ? words[0]
                   : make_list(w, TB_SPV_OP_COMPOSITE_CONSTRUCT, bits_type, words, count);
    if (type->scalar == TB_SHADER_SCALAR_UINT)
    {
        return bits;
    }
    return make(w, TB_SPV_OP_BITCAST, logical_type(w, expression->type), 1, bits);
}

static uint32_t method_value(spv_writer *w, const tb_shader_form_expression *expression)
{
    const tb_shader_form_type *const resource = argument_type(w, expression->first_operand, 0);
    switch (expression->method)
    {
    case TB_SHADER_METHOD_SAMPLE:
    case TB_SHADER_METHOD_SAMPLE_LEVEL:
    case TB_SHADER_METHOD_SAMPLE_BIAS:
    case TB_SHADER_METHOD_SAMPLE_GRAD:
        return sample(w, expression, resource, expression->method);
    case TB_SHADER_METHOD_LOAD_MIP:
    case TB_SHADER_METHOD_LOAD_DIRECT:
        return load_texel(w, expression, resource);
    case TB_SHADER_METHOD_LOAD_BYTES:
    case TB_SHADER_METHOD_LOAD2:
    case TB_SHADER_METHOD_LOAD3:
    case TB_SHADER_METHOD_LOAD4:
        return load_bytes(w, expression);
    default:
        fail(w,
             tb_fmt_string(&w->allocator, "Vulkan output does not write %s yet",
                           tb_shader_method_info_of((tb_shader_method)expression->method)->name));
        return constant_uint(w, 0);
    }
}

/* all() and any(): of bools, or of numbers compared with zero. */
static uint32_t all_any(spv_writer *w, const tb_shader_form_expression *expression, uint32_t which)
{
    const uint32_t first = expression->first_operand;
    const uint32_t operand = operand_at(w, first, 0);
    const uint32_t type = expression_at(w, operand)->type;
    const tb_shader_form_type *const found = form_type(w, type);
    if (found->kind == TB_SHADER_FORM_MATRIX)
    {
        fail(w, "Vulkan output tests vectors and scalars only");
        return constant_bool(w, false);
    }
    const uint32_t bools = not_zero(w, type, value_of(w, operand));
    if (found->kind != TB_SHADER_FORM_VECTOR)
    {
        return bools;
    }
    return make(w, which, type_bool(w), 1, bools);
}

static uint32_t reinterpret(spv_writer *w, const tb_shader_form_expression *expression)
{
    const tb_shader_form_type *const from = argument_type(w, expression->first_operand, 0);
    const uint32_t value = argument_value(w, expression->first_operand, 0);
    if (expression->operand_count != 1)
    {
        fail(w, "Vulkan output reinterprets single values only");
        return value;
    }
    if (from->scalar == form_type(w, expression->type)->scalar)
    {
        return value;
    }
    return make(w, TB_SPV_OP_BITCAST, logical_type(w, expression->type), 1, value);
}

static uint32_t derivative(spv_writer *w, const tb_shader_form_expression *expression,
                           uint32_t opcode, bool controlled)
{
    if (w->stage != TB_SHADER_FORM_STAGE_PIXEL)
    {
        fail(w, "Vulkan output takes derivatives in pixel shaders only");
    }
    if (controlled)
    {
        capability(w, TB_SPV_CAPABILITY_DERIVATIVE_CONTROL);
    }
    return make(w, opcode, logical_type(w, expression->type), 1,
                argument_value(w, expression->first_operand, 0));
}

static uint32_t intrinsic(spv_writer *w, const tb_shader_form_expression *expression)
{
    if (expression->method != 0)
    {
        return method_value(w, expression);
    }
    const uint32_t first = expression->first_operand;
    const uint32_t type = logical_type(w, expression->type);
    switch (expression->intrinsic)
    {
    case TB_SHADER_INTRINSIC_ABS:
        return by_component(w, expression, GLSL_F_ABS, GLSL_S_ABS, 0);
    case TB_SHADER_INTRINSIC_MIN:
        return by_component(w, expression, GLSL_F_MIN, GLSL_S_MIN, GLSL_U_MIN);
    case TB_SHADER_INTRINSIC_MAX:
        return by_component(w, expression, GLSL_F_MAX, GLSL_S_MAX, GLSL_U_MAX);
    case TB_SHADER_INTRINSIC_CLAMP:
        return by_component(w, expression, GLSL_F_CLAMP, GLSL_S_CLAMP, GLSL_U_CLAMP);
    case TB_SHADER_INTRINSIC_MAD: {
        const tb_shader_form_type *const shape = argument_type(w, first, 0);
        if (is_float(shape))
        {
            return real_function(w, expression, GLSL_FMA);
        }
        const uint32_t product = make(w, TB_SPV_OP_I_MUL, type, 2, argument_value(w, first, 0),
                                      argument_value(w, first, 1));
        return make(w, TB_SPV_OP_I_ADD, type, 2, product, argument_value(w, first, 2));
    }
    case TB_SHADER_INTRINSIC_SIGN: {
        const tb_shader_form_type *const shape = argument_type(w, first, 0);
        if (!is_float(shape))
        {
            return by_component(w, expression, 0, GLSL_S_SIGN, 0);
        }
        const uint32_t real =
            glsl(w, logical_type(w, expression_at(w, operand_at(w, first, 0))->type), GLSL_F_SIGN,
                 1, argument_value(w, first, 0), 0, 0);
        return make(w, TB_SPV_OP_CONVERT_F_TO_S, type, 1, real);
    }
    case TB_SHADER_INTRINSIC_RCP:
        return make(w, TB_SPV_OP_F_DIV, type, 2, constant_shaped(w, expression->type, 1.0),
                    argument_value(w, first, 0));
    case TB_SHADER_INTRINSIC_SATURATE:
        return glsl(w, type, GLSL_F_CLAMP, 3, argument_value(w, first, 0),
                    constant_shaped(w, expression->type, 0.0),
                    constant_shaped(w, expression->type, 1.0));
    case TB_SHADER_INTRINSIC_SQRT:
        return real_function(w, expression, GLSL_SQRT);
    case TB_SHADER_INTRINSIC_RSQRT:
        return real_function(w, expression, GLSL_INVERSE_SQRT);
    case TB_SHADER_INTRINSIC_EXP:
        return real_function(w, expression, GLSL_EXP);
    case TB_SHADER_INTRINSIC_EXP2:
        return real_function(w, expression, GLSL_EXP2);
    case TB_SHADER_INTRINSIC_LOG:
        return real_function(w, expression, GLSL_LOG);
    case TB_SHADER_INTRINSIC_LOG2:
        return real_function(w, expression, GLSL_LOG2);
    case TB_SHADER_INTRINSIC_LOG10: {
        const uint32_t two = real_function(w, expression, GLSL_LOG2);
        return make(w, TB_SPV_OP_F_MUL, type, 2, two,
                    constant_shaped(w, expression->type, 0.30102999566398120));
    }
    case TB_SHADER_INTRINSIC_POW:
        return real_function(w, expression, GLSL_POW);
    case TB_SHADER_INTRINSIC_FLOOR:
        return real_function(w, expression, GLSL_FLOOR);
    case TB_SHADER_INTRINSIC_CEIL:
        return real_function(w, expression, GLSL_CEIL);
    case TB_SHADER_INTRINSIC_ROUND:
        return real_function(w, expression, GLSL_ROUND_EVEN);
    case TB_SHADER_INTRINSIC_TRUNC:
        return real_function(w, expression, GLSL_TRUNC);
    case TB_SHADER_INTRINSIC_FRAC:
        return real_function(w, expression, GLSL_FRACT);
    case TB_SHADER_INTRINSIC_FMOD:
        return make(w, TB_SPV_OP_F_REM, type, 2, argument_value(w, first, 0),
                    argument_value(w, first, 1));
    case TB_SHADER_INTRINSIC_LERP:
        return real_function(w, expression, GLSL_F_MIX);
    case TB_SHADER_INTRINSIC_STEP:
        return real_function(w, expression, GLSL_STEP);
    case TB_SHADER_INTRINSIC_SMOOTHSTEP:
        return real_function(w, expression, GLSL_SMOOTH_STEP);
    case TB_SHADER_INTRINSIC_ISNAN:
        return make(w, TB_SPV_OP_IS_NAN, type, 1, argument_value(w, first, 0));
    case TB_SHADER_INTRINSIC_ISINF:
        return make(w, TB_SPV_OP_IS_INF, type, 1, argument_value(w, first, 0));
    case TB_SHADER_INTRINSIC_SIN:
        return real_function(w, expression, GLSL_SIN);
    case TB_SHADER_INTRINSIC_COS:
        return real_function(w, expression, GLSL_COS);
    case TB_SHADER_INTRINSIC_TAN:
        return real_function(w, expression, GLSL_TAN);
    case TB_SHADER_INTRINSIC_ASIN:
        return real_function(w, expression, GLSL_ASIN);
    case TB_SHADER_INTRINSIC_ACOS:
        return real_function(w, expression, GLSL_ACOS);
    case TB_SHADER_INTRINSIC_ATAN:
        return real_function(w, expression, GLSL_ATAN);
    case TB_SHADER_INTRINSIC_ATAN2:
        return real_function(w, expression, GLSL_ATAN2);
    case TB_SHADER_INTRINSIC_RADIANS:
        return real_function(w, expression, GLSL_RADIANS);
    case TB_SHADER_INTRINSIC_DEGREES:
        return real_function(w, expression, GLSL_DEGREES);
    case TB_SHADER_INTRINSIC_DOT:
        return dot(w, type, argument_type(w, first, 0), argument_value(w, first, 0),
                   argument_value(w, first, 1));
    case TB_SHADER_INTRINSIC_CROSS:
        return real_function(w, expression, GLSL_CROSS);
    case TB_SHADER_INTRINSIC_LENGTH:
        return real_function(w, expression, GLSL_LENGTH);
    case TB_SHADER_INTRINSIC_DISTANCE:
        return real_function(w, expression, GLSL_DISTANCE);
    case TB_SHADER_INTRINSIC_NORMALIZE:
        return real_function(w, expression, GLSL_NORMALIZE);
    case TB_SHADER_INTRINSIC_REFLECT:
        return real_function(w, expression, GLSL_REFLECT);
    case TB_SHADER_INTRINSIC_DETERMINANT:
        return real_function(w, expression, GLSL_DETERMINANT);
    case TB_SHADER_INTRINSIC_TRANSPOSE:
        return make(w, TB_SPV_OP_TRANSPOSE, type, 1, argument_value(w, first, 0));
    case TB_SHADER_INTRINSIC_MUL:
        return multiply(w, expression);
    case TB_SHADER_INTRINSIC_ALL:
        return all_any(w, expression, TB_SPV_OP_ALL);
    case TB_SHADER_INTRINSIC_ANY:
        return all_any(w, expression, TB_SPV_OP_ANY);
    case TB_SHADER_INTRINSIC_AND:
        return make(w, TB_SPV_OP_LOGICAL_AND, type, 2, argument_value(w, first, 0),
                    argument_value(w, first, 1));
    case TB_SHADER_INTRINSIC_OR:
        return make(w, TB_SPV_OP_LOGICAL_OR, type, 2, argument_value(w, first, 0),
                    argument_value(w, first, 1));
    case TB_SHADER_INTRINSIC_SELECT:
        return make(w, TB_SPV_OP_SELECT, type, 3, argument_value(w, first, 0),
                    argument_value(w, first, 1), argument_value(w, first, 2));
    case TB_SHADER_INTRINSIC_COUNTBITS:
        return make(w, TB_SPV_OP_BIT_COUNT, type, 1, argument_value(w, first, 0));
    case TB_SHADER_INTRINSIC_REVERSEBITS:
        return make(w, TB_SPV_OP_BIT_REVERSE, type, 1, argument_value(w, first, 0));
    case TB_SHADER_INTRINSIC_FIRSTBITLOW:
        return glsl(w, type, GLSL_FIND_I_LSB, 1, argument_value(w, first, 0), 0, 0);
    case TB_SHADER_INTRINSIC_FIRSTBITHIGH:
        return glsl(w, type,
                    is_signed(argument_type(w, first, 0)) ? GLSL_FIND_S_MSB : GLSL_FIND_U_MSB, 1,
                    argument_value(w, first, 0), 0, 0);
    case TB_SHADER_INTRINSIC_ASINT:
    case TB_SHADER_INTRINSIC_ASUINT:
    case TB_SHADER_INTRINSIC_ASFLOAT:
        return reinterpret(w, expression);
    case TB_SHADER_INTRINSIC_DDX:
        return derivative(w, expression, TB_SPV_OP_DPDX, false);
    case TB_SHADER_INTRINSIC_DDY:
        return derivative(w, expression, TB_SPV_OP_DPDY, false);
    case TB_SHADER_INTRINSIC_DDX_COARSE:
        return derivative(w, expression, SPV_OP_DPDX_COARSE, true);
    case TB_SHADER_INTRINSIC_DDY_COARSE:
        return derivative(w, expression, SPV_OP_DPDY_COARSE, true);
    case TB_SHADER_INTRINSIC_DDX_FINE:
        return derivative(w, expression, SPV_OP_DPDX_FINE, true);
    case TB_SHADER_INTRINSIC_DDY_FINE:
        return derivative(w, expression, SPV_OP_DPDY_FINE, true);
    case TB_SHADER_INTRINSIC_FWIDTH:
        return derivative(w, expression, TB_SPV_OP_FWIDTH, false);
    case TB_SHADER_INTRINSIC_NON_UNIFORM_RESOURCE_INDEX: {
        const uint32_t index = argument_value(w, first, 0);
        mark_nonuniform(w, index);
        return index;
    }
    default:
        fail(w, tb_fmt_string(
                    &w->allocator, "Vulkan output does not write %s yet",
                    tb_shader_intrinsic_info_of((tb_shader_intrinsic)expression->intrinsic)->name));
        return constant_uint(w, 0);
    }
}

static uint32_t swizzle(spv_writer *w, const tb_shader_form_expression *expression)
{
    const uint32_t value = value_of(w, expression->operands[0]);
    const tb_shader_form_type *const from =
        form_type(w, expression_at(w, expression->operands[0])->type);
    const uint32_t type = logical_type(w, expression->type);
    if (from->kind != TB_SHADER_FORM_VECTOR)
    {
        return splat(w, type, value, expression->swizzle_count);
    }
    if (expression->swizzle_count == 1)
    {
        return make(w, TB_SPV_OP_COMPOSITE_EXTRACT, type, 2, value, expression->swizzle[0]);
    }
    uint32_t operands[2 + TB_SHADER_FORM_MAX_SWIZZLE] = {value, value};
    for (uint8_t i = 0; i < expression->swizzle_count; i++)
    {
        operands[2 + i] = expression->swizzle[i];
    }
    return make_list(w, TB_SPV_OP_VECTOR_SHUFFLE, type, operands, 2u + expression->swizzle_count);
}

static uint32_t compose(spv_writer *w, const tb_shader_form_expression *expression)
{
    const tb_shader_form_type *const type = form_type(w, expression->type);
    uint32_t parts[MAX_MEMBERS] = {0};
    if (expression->operand_count > MAX_MEMBERS)
    {
        fail(w, "Vulkan output composes values of at most 64 parts");
        return constant_uint(w, 0);
    }
    for (uint32_t i = 0; i < expression->operand_count; i++)
    {
        parts[i] = argument_value(w, expression->first_operand, i);
    }
    /* A value made of one part of its own type is that part: drivers take
     * no construct of a vector from one vector. */
    const bool whole =
        expression->operand_count == 1 &&
        expression_at(w, operand_at(w, expression->first_operand, 0))->type == expression->type;
    if ((type->kind == TB_SHADER_FORM_VECTOR && type->columns == 1) ||
        type->kind == TB_SHADER_FORM_SCALAR || whole)
    {
        return parts[0];
    }
    return make_list(w, TB_SPV_OP_COMPOSITE_CONSTRUCT, logical_type(w, expression->type), parts,
                     expression->operand_count);
}

static uint32_t splat_value(spv_writer *w, const tb_shader_form_expression *expression)
{
    const tb_shader_form_type *const type = form_type(w, expression->type);
    const uint32_t value = value_of(w, expression->operands[0]);
    if (type->kind == TB_SHADER_FORM_MATRIX)
    {
        const uint32_t column = type_vector(w, type_float(w), type->columns);
        const uint32_t row = splat(w, column, value, type->columns);
        return splat(w, logical_type(w, expression->type), row, type->rows);
    }
    return splat(w, logical_type(w, expression->type), value, components_of(type));
}

static spv_value expression_value(spv_writer *w, uint32_t index)
{
    const tb_shader_form_expression *const expression = expression_at(w, index);
    w->location = expression->location;
    spv_value result = {0};
    result.storage = SPV_VALUE;
    switch (expression->kind)
    {
    case TB_SHADER_FORM_LOAD:
        if (w->values[expression->operands[0]].storage == SPV_TEXEL)
        {
            result.id = texel_load(w, expression, expression->operands[0]);
        }
        else
        {
            result.id = load(w, expression, expression->operands[0]);
        }
        break;
    case TB_SHADER_FORM_ACCESS:
    case TB_SHADER_FORM_ACCESS_INDEX: {
        const bool constant_index = expression->kind == TB_SHADER_FORM_ACCESS_INDEX;
        const uint32_t step =
            constant_index ? expression->index : value_of(w, expression->operands[1]);
        const spv_value *const base = &w->values[expression->operands[0]];
        if (base->storage == SPV_TEXEL)
        {
            fail(w, "Vulkan output does not index into a texel");
        }
        else if (base->storage != SPV_VALUE)
        {
            result = access_pointer(w, expression, expression->operands[0], step, constant_index);
        }
        else if (constant_index)
        {
            result.id = make(w, TB_SPV_OP_COMPOSITE_EXTRACT, logical_type(w, expression->type), 2,
                             value_of(w, expression->operands[0]), step);
        }
        else if (form_type(w, expression_at(w, expression->operands[0])->type)->kind ==
                 TB_SHADER_FORM_VECTOR)
        {
            result.id = make(w, TB_SPV_OP_VECTOR_EXTRACT_DYNAMIC, logical_type(w, expression->type),
                             2, value_of(w, expression->operands[0]), step);
        }
        else
        {
            fail(w, "Vulkan output indexes arrays and matrices by a variable through their "
                    "places only");
        }
        break;
    }
    case TB_SHADER_FORM_SWIZZLE:
        result.id = swizzle(w, expression);
        break;
    case TB_SHADER_FORM_COMPOSE:
        result.id = compose(w, expression);
        break;
    case TB_SHADER_FORM_SPLAT:
        result.id = splat_value(w, expression);
        break;
    case TB_SHADER_FORM_UNARY:
        result.id = unary(w, expression);
        break;
    case TB_SHADER_FORM_BINARY:
        result.id = binary(w, expression);
        break;
    case TB_SHADER_FORM_SELECT:
        result.id = make(w, TB_SPV_OP_SELECT, logical_type(w, expression->type), 3,
                         value_of(w, expression->operands[0]), value_of(w, expression->operands[1]),
                         value_of(w, expression->operands[2]));
        break;
    case TB_SHADER_FORM_CONVERT: {
        const uint32_t from = expression_at(w, expression->operands[0])->type;
        result.id = convert(w, form_type(w, expression->type), logical_type(w, expression->type),
                            form_type(w, from), logical_type(w, from),
                            value_of(w, expression->operands[0]));
    }
    break;
    case TB_SHADER_FORM_INTRINSIC:
        result.id = intrinsic(w, expression);
        break;
    case TB_SHADER_FORM_HEAP: {
        const uint32_t from = expression_at(w, expression->operands[0])->type;
        const uint32_t value = value_of(w, expression->operands[0]);
        result.id = convert(w, &uint_scalar, type_uint(w), form_type(w, from),
                            logical_type(w, from), value);
        if (is_nonuniform(w, value))
        {
            mark_nonuniform(w, result.id);
        }
        (void)logical_type(w, expression->type);
        break;
    }
    case TB_SHADER_FORM_TEXEL:
        result.storage = SPV_TEXEL;
        result.id = UINT32_MAX;
        break;
    case TB_SHADER_FORM_LITERAL:
    case TB_SHADER_FORM_ARGUMENT:
    case TB_SHADER_FORM_LOCAL:
    case TB_SHADER_FORM_GLOBAL:
    case TB_SHADER_FORM_CALL_RESULT:
    case TB_SHADER_FORM_STRING_LITERAL:
    default:
        fail(w, "Vulkan output does not write this expression");
        break;
    }
    return result;
}

/* What only names something: a literal, an argument, a local or a global. */
static spv_value named_value(spv_writer *w, const tb_shader_form_expression *expression)
{
    spv_value result = {0};
    result.storage = SPV_VALUE;
    switch (expression->kind)
    {
    case TB_SHADER_FORM_LITERAL:
        result.id = literal(w, expression);
        break;
    case TB_SHADER_FORM_ARGUMENT: {
        const tb_shader_form_parameter *const parameter =
            TB_ARRAY_AT(w->function->parameters, tb_shader_form_parameter, expression->index);
        result.id = w->parameters[expression->index];
        if (parameter->direction != TB_SHADER_FORM_IN)
        {
            result.storage = TB_SPV_STORAGE_FUNCTION;
        }
        break;
    }
    case TB_SHADER_FORM_LOCAL:
        result.id = w->locals[expression->index];
        result.storage = TB_SPV_STORAGE_FUNCTION;
        break;
    case TB_SHADER_FORM_GLOBAL: {
        const tb_shader_form_global *const global =
            TB_ARRAY_AT(w->form->globals, tb_shader_form_global, expression->index);
        result.id = w->global_ids[expression->index];
        if (global->space == TB_SHADER_FORM_UNIFORM)
        {
            result.storage = w->blocks[expression->index].storage;
            result.layout = true;
        }
        else if (global->space == TB_SHADER_FORM_PRIVATE)
        {
            result.storage = TB_SPV_STORAGE_PRIVATE;
        }
        else
        {
            result.storage = TB_SPV_STORAGE_WORKGROUP;
        }
        break;
    }
    case TB_SHADER_FORM_LOAD:
    case TB_SHADER_FORM_ACCESS:
    case TB_SHADER_FORM_ACCESS_INDEX:
    case TB_SHADER_FORM_SWIZZLE:
    case TB_SHADER_FORM_COMPOSE:
    case TB_SHADER_FORM_SPLAT:
    case TB_SHADER_FORM_UNARY:
    case TB_SHADER_FORM_BINARY:
    case TB_SHADER_FORM_SELECT:
    case TB_SHADER_FORM_CONVERT:
    case TB_SHADER_FORM_INTRINSIC:
    case TB_SHADER_FORM_CALL_RESULT:
    case TB_SHADER_FORM_STRING_LITERAL:
    case TB_SHADER_FORM_TEXEL:
    case TB_SHADER_FORM_HEAP:
    default:
        break;
    }
    return result;
}

/* -------------------------------------------------------------------------
 * Statements.
 * ------------------------------------------------------------------------- */

static void label(spv_writer *w, uint32_t id)
{
    op(w->code, TB_SPV_OP_LABEL, 1, id);
    w->terminated = false;
}

static void branch(spv_writer *w, uint32_t target)
{
    op(w->code, TB_SPV_OP_BRANCH, 1, target);
    w->terminated = true;
}

static void block(spv_writer *w, uint32_t index);

static void push_construct(spv_writer *w, uint32_t merge, uint32_t next)
{
    if (w->construct_count == MAX_NESTING)
    {
        fail(w, "Vulkan output nests constructs too deeply");
        return;
    }
    w->constructs[w->construct_count].merge = merge;
    w->constructs[w->construct_count].next = next;
    w->construct_count++;
}

static void pop_construct(spv_writer *w)
{
    if (w->construct_count > 0)
    {
        w->construct_count--;
    }
}

static void if_statement(spv_writer *w, const tb_shader_form_statement *statement)
{
    const uint32_t condition = value_of(w, statement->operands[0]);
    const uint32_t merge = next_id(w);
    const uint32_t accept = next_id(w);
    const bool has_reject = statement->reject != TB_SHADER_FORM_NONE;
    const uint32_t reject = has_reject ? next_id(w) : merge;
    op(w->code, TB_SPV_OP_SELECTION_MERGE, 2, merge, 0);
    op(w->code, TB_SPV_OP_BRANCH_CONDITIONAL, 3, condition, accept, reject);
    label(w, accept);
    block(w, statement->accept);
    if (!w->terminated)
    {
        branch(w, merge);
    }
    if (has_reject)
    {
        label(w, reject);
        block(w, statement->reject);
        if (!w->terminated)
        {
            branch(w, merge);
        }
    }
    label(w, merge);
}

static void loop_statement(spv_writer *w, const tb_shader_form_statement *statement)
{
    const uint32_t header = next_id(w);
    const uint32_t body = next_id(w);
    const uint32_t next = next_id(w);
    const uint32_t merge = next_id(w);
    branch(w, header);
    label(w, header);
    op(w->code, TB_SPV_OP_LOOP_MERGE, 3, merge, next, 0);
    branch(w, body);
    label(w, body);
    push_construct(w, merge, next);
    block(w, statement->body);
    pop_construct(w);
    if (!w->terminated)
    {
        branch(w, next);
    }
    label(w, next);
    block(w, statement->continuing);
    if (!w->terminated)
    {
        if (statement->operands[0] != TB_SHADER_FORM_NONE)
        {
            op(w->code, TB_SPV_OP_BRANCH_CONDITIONAL, 3, value_of(w, statement->operands[0]), merge,
               header);
            w->terminated = true;
        }
        else
        {
            branch(w, header);
        }
    }
    label(w, merge);
}

#define MAX_CASES 256u

static void switch_statement(spv_writer *w, const tb_shader_form_statement *statement)
{
    const tb_shader_form_function *const function = w->function;
    const uint32_t selector = value_of(w, statement->operands[0]);
    const uint32_t merge = next_id(w);
    uint32_t cases[MAX_CASES] = {0};
    uint32_t labels[MAX_CASES] = {0};
    uint32_t count = 0;
    uint32_t default_label = merge;
    for (uint32_t at = statement->first; at != TB_SHADER_FORM_NONE;
         at = tb_shader_form_statement_at(function, at)->next)
    {
        if (count == MAX_CASES)
        {
            fail(w, "Vulkan output writes switches of at most 256 cases");
            return;
        }
        cases[count] = at;
        labels[count] = next_id(w);
        if (tb_shader_form_statement_at(function, at)->is_default)
        {
            default_label = labels[count];
        }
        count++;
    }
    uint32_t words[2 + 2 * MAX_CASES] = {0};
    uint32_t length = 0;
    words[length++] = selector;
    words[length++] = default_label;
    for (uint32_t i = 0; i < count; i++)
    {
        const tb_shader_form_statement *const found =
            tb_shader_form_statement_at(function, cases[i]);
        if (!found->is_default)
        {
            words[length++] = (uint32_t)found->value;
            words[length++] = labels[i];
        }
    }
    op(w->code, TB_SPV_OP_SELECTION_MERGE, 2, merge, 0);
    instruction(w->code, TB_SPV_OP_SWITCH, words, length);
    w->terminated = true;
    for (uint32_t i = 0; i < count; i++)
    {
        const tb_shader_form_statement *const found =
            tb_shader_form_statement_at(function, cases[i]);
        label(w, labels[i]);
        push_construct(w, merge, 0);
        block(w, found->body);
        pop_construct(w);
        if (!w->terminated)
        {
            branch(w, found->falls_through && i + 1 < count ? labels[i + 1] : merge);
        }
    }
    label(w, merge);
}

/* `b.Store<T>(offset, v)` and Store2 to Store4. */
static void store_bytes(spv_writer *w, const tb_shader_form_statement *statement)
{
    const uint32_t first = statement->first_operand;
    if (w->stage != TB_SHADER_FORM_STAGE_COMPUTE)
    {
        fail(w, "Vulkan output writes buffers from compute shaders only");
        return;
    }
    const tb_shader_form_type *const type = argument_type(w, first, 2);
    if ((type->kind != TB_SHADER_FORM_SCALAR && type->kind != TB_SHADER_FORM_VECTOR) ||
        is_bool(type))
    {
        fail(w, "Vulkan output stores 32-bit numbers and vectors of them in buffers");
        return;
    }
    const uint32_t buffer = argument_value(w, first, 0);
    const uint32_t word = make(w, TB_SPV_OP_SHIFT_RIGHT_LOGICAL, type_uint(w), 2,
                               argument_value(w, first, 1), constant_uint(w, 2));
    const uint32_t count = components_of(type);
    const uint32_t value = argument_value(w, first, 2);
    const uint32_t bits =
        type->scalar == TB_SHADER_SCALAR_UINT
            ? value
            : make(w, TB_SPV_OP_BITCAST, type_vector(w, type_uint(w), count), 1, value);
    for (uint32_t i = 0; i < count; i++)
    {
        const uint32_t at =
            i == 0 ? word : make(w, TB_SPV_OP_I_ADD, type_uint(w), 2, word, constant_uint(w, i));
        const uint32_t part =
            count == 1 ? bits : make(w, TB_SPV_OP_COMPOSITE_EXTRACT, type_uint(w), 2, bits, i);
        op(w->code, TB_SPV_OP_STORE, 2, buffer_word(w, buffer, at), part);
    }
}

static void barrier(spv_writer *w, bool sync, uint32_t scope, uint32_t semantics)
{
    if (w->stage != TB_SHADER_FORM_STAGE_COMPUTE)
    {
        fail(w, "Vulkan output writes barriers in compute shaders only");
        return;
    }
    const uint32_t memory = constant_uint(w, scope);
    const uint32_t meaning = constant_uint(w, SPV_SEMANTICS_ACQUIRE_RELEASE | semantics);
    if (sync)
    {
        op(w->code, TB_SPV_OP_CONTROL_BARRIER, 3, constant_uint(w, SPV_SCOPE_WORKGROUP), memory,
           meaning);
    }
    else
    {
        op(w->code, TB_SPV_OP_MEMORY_BARRIER, 2, memory, meaning);
    }
}

static void demote(spv_writer *w)
{
    if (w->stage != TB_SHADER_FORM_STAGE_PIXEL)
    {
        fail(w, "Vulkan output discards in pixel shaders only");
        return;
    }
    capability(w, TB_SPV_CAPABILITY_DEMOTE_TO_HELPER_INVOCATION);
    op(w->code, TB_SPV_OP_DEMOTE_TO_HELPER_INVOCATION, 0);
}

/* clip(x): the pixel is discarded where a component of x is below zero. */
static void clip(spv_writer *w, const tb_shader_form_statement *statement)
{
    const uint32_t operand = operand_at(w, statement->first_operand, 0);
    const uint32_t type = expression_at(w, operand)->type;
    const tb_shader_form_type *const found = form_type(w, type);
    const uint32_t bools = type_vector(w, type_bool(w), components_of(found));
    const uint32_t below = make(w, TB_SPV_OP_F_ORD_LESS_THAN, bools, 2, value_of(w, operand),
                                constant_shaped(w, type, 0.0));
    const uint32_t any =
        components_of(found) > 1 ? make(w, TB_SPV_OP_ANY, type_bool(w), 1, below) : below;
    const uint32_t merge = next_id(w);
    const uint32_t accept = next_id(w);
    op(w->code, TB_SPV_OP_SELECTION_MERGE, 2, merge, 0);
    op(w->code, TB_SPV_OP_BRANCH_CONDITIONAL, 3, any, accept, merge);
    label(w, accept);
    demote(w);
    branch(w, merge);
    label(w, merge);
}

/* What a RayQuery is asked about: the hit it is considering, the hit it keeps,
 * or the ray itself. The first two are SPIR-V's own numbers for them. */
typedef enum ray_subject
{
    RAY_CANDIDATE = 0,
    RAY_COMMITTED = 1,
    RAY_ITSELF
} ray_subject;

typedef struct ray_question
{
    tb_shader_method method;
    uint32_t opcode;
    ray_subject subject;
} ray_question;

/* The methods that answer from a RayQuery. */
static const ray_question ray_questions[] = {
    {TB_SHADER_METHOD_PROCEED, TB_SPV_OP_RAY_QUERY_PROCEED, RAY_ITSELF},
    {TB_SHADER_METHOD_CANDIDATE_TYPE, TB_SPV_OP_RAY_QUERY_INTERSECTION_TYPE, RAY_CANDIDATE},
    {TB_SHADER_METHOD_COMMITTED_STATUS, TB_SPV_OP_RAY_QUERY_INTERSECTION_TYPE, RAY_COMMITTED},
    {TB_SHADER_METHOD_CANDIDATE_OBJECT_TO_WORLD3X4, TB_SPV_OP_RAY_QUERY_OBJECT_TO_WORLD,
     RAY_CANDIDATE},
    {TB_SHADER_METHOD_CANDIDATE_OBJECT_TO_WORLD4X3, TB_SPV_OP_RAY_QUERY_OBJECT_TO_WORLD,
     RAY_CANDIDATE},
    {TB_SHADER_METHOD_CANDIDATE_WORLD_TO_OBJECT3X4, TB_SPV_OP_RAY_QUERY_WORLD_TO_OBJECT,
     RAY_CANDIDATE},
    {TB_SHADER_METHOD_CANDIDATE_WORLD_TO_OBJECT4X3, TB_SPV_OP_RAY_QUERY_WORLD_TO_OBJECT,
     RAY_CANDIDATE},
    {TB_SHADER_METHOD_COMMITTED_OBJECT_TO_WORLD3X4, TB_SPV_OP_RAY_QUERY_OBJECT_TO_WORLD,
     RAY_COMMITTED},
    {TB_SHADER_METHOD_COMMITTED_OBJECT_TO_WORLD4X3, TB_SPV_OP_RAY_QUERY_OBJECT_TO_WORLD,
     RAY_COMMITTED},
    {TB_SHADER_METHOD_COMMITTED_WORLD_TO_OBJECT3X4, TB_SPV_OP_RAY_QUERY_WORLD_TO_OBJECT,
     RAY_COMMITTED},
    {TB_SHADER_METHOD_COMMITTED_WORLD_TO_OBJECT4X3, TB_SPV_OP_RAY_QUERY_WORLD_TO_OBJECT,
     RAY_COMMITTED},
    {TB_SHADER_METHOD_CANDIDATE_PROCEDURAL_PRIMITIVE_NON_OPAQUE,
     TB_SPV_OP_RAY_QUERY_CANDIDATE_AABB_OPAQUE, RAY_ITSELF},
    {TB_SHADER_METHOD_CANDIDATE_TRIANGLE_FRONT_FACE, TB_SPV_OP_RAY_QUERY_FRONT_FACE, RAY_CANDIDATE},
    {TB_SHADER_METHOD_COMMITTED_TRIANGLE_FRONT_FACE, TB_SPV_OP_RAY_QUERY_FRONT_FACE, RAY_COMMITTED},
    {TB_SHADER_METHOD_CANDIDATE_TRIANGLE_BARYCENTRICS, TB_SPV_OP_RAY_QUERY_BARYCENTRICS,
     RAY_CANDIDATE},
    {TB_SHADER_METHOD_COMMITTED_TRIANGLE_BARYCENTRICS, TB_SPV_OP_RAY_QUERY_BARYCENTRICS,
     RAY_COMMITTED},
    {TB_SHADER_METHOD_QUERY_RAY_FLAGS, TB_SPV_OP_RAY_QUERY_RAY_FLAGS, RAY_ITSELF},
    {TB_SHADER_METHOD_QUERY_WORLD_RAY_ORIGIN, TB_SPV_OP_RAY_QUERY_WORLD_RAY_ORIGIN, RAY_ITSELF},
    {TB_SHADER_METHOD_QUERY_WORLD_RAY_DIRECTION, TB_SPV_OP_RAY_QUERY_WORLD_RAY_DIRECTION,
     RAY_ITSELF},
    {TB_SHADER_METHOD_QUERY_RAY_T_MIN, TB_SPV_OP_RAY_QUERY_RAY_T_MIN, RAY_ITSELF},
    {TB_SHADER_METHOD_CANDIDATE_TRIANGLE_RAY_T, TB_SPV_OP_RAY_QUERY_T, RAY_CANDIDATE},
    {TB_SHADER_METHOD_COMMITTED_RAY_T, TB_SPV_OP_RAY_QUERY_T, RAY_COMMITTED},
    {TB_SHADER_METHOD_CANDIDATE_INSTANCE_INDEX, TB_SPV_OP_RAY_QUERY_INSTANCE_ID, RAY_CANDIDATE},
    {TB_SHADER_METHOD_CANDIDATE_INSTANCE_ID, TB_SPV_OP_RAY_QUERY_INSTANCE_CUSTOM_INDEX,
     RAY_CANDIDATE},
    {TB_SHADER_METHOD_CANDIDATE_GEOMETRY_INDEX, TB_SPV_OP_RAY_QUERY_GEOMETRY_INDEX, RAY_CANDIDATE},
    {TB_SHADER_METHOD_CANDIDATE_PRIMITIVE_INDEX, TB_SPV_OP_RAY_QUERY_PRIMITIVE_INDEX,
     RAY_CANDIDATE},
    {TB_SHADER_METHOD_CANDIDATE_OBJECT_RAY_ORIGIN, TB_SPV_OP_RAY_QUERY_OBJECT_RAY_ORIGIN,
     RAY_CANDIDATE},
    {TB_SHADER_METHOD_CANDIDATE_OBJECT_RAY_DIRECTION, TB_SPV_OP_RAY_QUERY_OBJECT_RAY_DIRECTION,
     RAY_CANDIDATE},
    {TB_SHADER_METHOD_COMMITTED_INSTANCE_INDEX, TB_SPV_OP_RAY_QUERY_INSTANCE_ID, RAY_COMMITTED},
    {TB_SHADER_METHOD_COMMITTED_INSTANCE_ID, TB_SPV_OP_RAY_QUERY_INSTANCE_CUSTOM_INDEX,
     RAY_COMMITTED},
    {TB_SHADER_METHOD_COMMITTED_GEOMETRY_INDEX, TB_SPV_OP_RAY_QUERY_GEOMETRY_INDEX, RAY_COMMITTED},
    {TB_SHADER_METHOD_COMMITTED_PRIMITIVE_INDEX, TB_SPV_OP_RAY_QUERY_PRIMITIVE_INDEX,
     RAY_COMMITTED},
    {TB_SHADER_METHOD_COMMITTED_OBJECT_RAY_ORIGIN, TB_SPV_OP_RAY_QUERY_OBJECT_RAY_ORIGIN,
     RAY_COMMITTED},
    {TB_SHADER_METHOD_COMMITTED_OBJECT_RAY_DIRECTION, TB_SPV_OP_RAY_QUERY_OBJECT_RAY_DIRECTION,
     RAY_COMMITTED},
    {TB_SHADER_METHOD_CANDIDATE_INSTANCE_CONTRIBUTION_TO_HIT_GROUP_INDEX,
     TB_SPV_OP_RAY_QUERY_INSTANCE_RECORD_OFFSET, RAY_CANDIDATE},
    {TB_SHADER_METHOD_COMMITTED_INSTANCE_CONTRIBUTION_TO_HIT_GROUP_INDEX,
     TB_SPV_OP_RAY_QUERY_INSTANCE_RECORD_OFFSET, RAY_COMMITTED}};

/* An answer from a RayQuery, of the type HLSL gives it. */
static uint32_t ask_ray(spv_writer *w, const ray_question *question, uint32_t query, uint32_t form)
{
    const tb_shader_form_type *const found = form_type(w, form);
    const uint32_t type = logical_type(w, form);
    uint32_t answered = type;
    if (found->kind == TB_SHADER_FORM_MATRIX)
    {
        /* Four columns of three, which are the rows of HLSL's 4 by 3. */
        const uint32_t operands[] = {type_vector(w, type_float(w), 3), 4};
        answered = intern(w, TB_SPV_OP_TYPE_MATRIX, 0, operands, 2, 0);
    }
    const uint32_t id =
        question->subject == RAY_ITSELF
            ? make(w, question->opcode, answered, 1, query)
            : make(w, question->opcode, answered, 2, query, constant_uint(w, question->subject));
    if (answered != type)
    {
        return make(w, TB_SPV_OP_TRANSPOSE, type, 1, id);
    }
    if (question->method == TB_SHADER_METHOD_CANDIDATE_PROCEDURAL_PRIMITIVE_NON_OPAQUE)
    {
        return make(w, TB_SPV_OP_LOGICAL_NOT, type, 1, id);
    }
    return id;
}

/* `q.TraceRayInline(scene, flags, mask, ray)`: the ray's flags are the
 * template's and the call's. */
static void trace_ray(spv_writer *w, const tb_shader_form_statement *statement)
{
    /* RAY_FLAG_SKIP_TRIANGLES and RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES. */
    const uint32_t skips = 0x300u;
    const uint32_t first = statement->first_operand;
    const uint32_t fixed = argument_type(w, first, 0)->length;
    if ((fixed & skips) != 0)
    {
        fail(w, "Vulkan output does not write rays that skip a kind of primitive");
        return;
    }
    const uint32_t flags = make(w, TB_SPV_OP_BITWISE_OR, type_uint(w), 2,
                                argument_value(w, first, 2), constant_uint(w, fixed));
    const uint32_t scene =
        heap_load(w, HEAP_ACCELERATION, IMAGE_FLOAT, argument_value(w, first, 1));
    const uint32_t ray = argument_value(w, first, 4);
    const uint32_t three = type_vector(w, type_float(w), 3);
    /* RayDesc's members: Origin, TMin, Direction, TMax. */
    const uint32_t origin = make(w, TB_SPV_OP_COMPOSITE_EXTRACT, three, 2, ray, 0u);
    const uint32_t nearest = make(w, TB_SPV_OP_COMPOSITE_EXTRACT, type_float(w), 2, ray, 1u);
    const uint32_t direction = make(w, TB_SPV_OP_COMPOSITE_EXTRACT, three, 2, ray, 2u);
    const uint32_t farthest = make(w, TB_SPV_OP_COMPOSITE_EXTRACT, type_float(w), 2, ray, 3u);
    op(w->code, TB_SPV_OP_RAY_QUERY_INITIALIZE, 8, argument_value(w, first, 0), scene, flags,
       argument_value(w, first, 3), origin, nearest, direction, farthest);
}

/* A method of a RayQuery; false when the method is another object's. */
static bool call_ray_query(spv_writer *w, const tb_shader_form_statement *statement)
{
    const uint32_t first = statement->first_operand;
    switch ((unsigned)statement->method)
    {
    case TB_SHADER_METHOD_TRACE_RAY_INLINE:
        trace_ray(w, statement);
        return true;
    case TB_SHADER_METHOD_ABORT:
        op(w->code, TB_SPV_OP_RAY_QUERY_TERMINATE, 1, argument_value(w, first, 0));
        return true;
    case TB_SHADER_METHOD_COMMIT_NON_OPAQUE_TRIANGLE_HIT:
        op(w->code, TB_SPV_OP_RAY_QUERY_CONFIRM_INTERSECTION, 1, argument_value(w, first, 0));
        return true;
    case TB_SHADER_METHOD_COMMIT_PROCEDURAL_PRIMITIVE_HIT:
        op(w->code, TB_SPV_OP_RAY_QUERY_GENERATE_INTERSECTION, 2, argument_value(w, first, 0),
           argument_value(w, first, 1));
        return true;
    default:
        break;
    }
    for (size_t i = 0; i < sizeof(ray_questions) / sizeof(ray_questions[0]); i++)
    {
        if ((uint32_t)ray_questions[i].method == statement->method)
        {
            spv_value *const result = &w->values[statement->result];
            result->id = ask_ray(w, &ray_questions[i], argument_value(w, first, 0),
                                 expression_at(w, statement->result)->type);
            result->storage = SPV_VALUE;
            return true;
        }
    }
    return false;
}

static void call_intrinsic(spv_writer *w, const tb_shader_form_statement *statement)
{
    const uint32_t all =
        SPV_SEMANTICS_UNIFORM_MEMORY | SPV_SEMANTICS_WORKGROUP_MEMORY | SPV_SEMANTICS_IMAGE_MEMORY;
    const uint32_t device = SPV_SEMANTICS_UNIFORM_MEMORY | SPV_SEMANTICS_IMAGE_MEMORY;
    if (statement->method == TB_SHADER_METHOD_STORE ||
        statement->method == TB_SHADER_METHOD_STORE2 ||
        statement->method == TB_SHADER_METHOD_STORE3 ||
        statement->method == TB_SHADER_METHOD_STORE4)
    {
        store_bytes(w, statement);
        return;
    }
    if (statement->method != 0 && call_ray_query(w, statement))
    {
        return;
    }
    if (statement->method != 0)
    {
        fail(w, tb_fmt_string(&w->allocator, "Vulkan output does not write %s yet",
                              tb_shader_method_info_of((tb_shader_method)statement->method)->name));
        return;
    }
    switch (statement->intrinsic)
    {
    case TB_SHADER_INTRINSIC_GROUP_MEMORY_BARRIER:
        barrier(w, false, SPV_SCOPE_WORKGROUP, SPV_SEMANTICS_WORKGROUP_MEMORY);
        break;
    case TB_SHADER_INTRINSIC_GROUP_MEMORY_BARRIER_WITH_GROUP_SYNC:
        barrier(w, true, SPV_SCOPE_WORKGROUP, SPV_SEMANTICS_WORKGROUP_MEMORY);
        break;
    case TB_SHADER_INTRINSIC_DEVICE_MEMORY_BARRIER:
        barrier(w, false, SPV_SCOPE_DEVICE, device);
        break;
    case TB_SHADER_INTRINSIC_DEVICE_MEMORY_BARRIER_WITH_GROUP_SYNC:
        barrier(w, true, SPV_SCOPE_DEVICE, device);
        break;
    case TB_SHADER_INTRINSIC_ALL_MEMORY_BARRIER:
        barrier(w, false, SPV_SCOPE_DEVICE, all);
        break;
    case TB_SHADER_INTRINSIC_ALL_MEMORY_BARRIER_WITH_GROUP_SYNC:
        barrier(w, true, SPV_SCOPE_DEVICE, all);
        break;
    case TB_SHADER_INTRINSIC_CLIP:
        clip(w, statement);
        break;
    default:
        fail(w, tb_fmt_string(
                    &w->allocator, "Vulkan output does not write %s yet",
                    tb_shader_intrinsic_info_of((tb_shader_intrinsic)statement->intrinsic)->name));
        break;
    }
}

static void call_function(spv_writer *w, const tb_shader_form_statement *statement)
{
    const tb_shader_form_function *const callee =
        tb_shader_form_function_at(w->form, statement->function);
    uint32_t operands[MAX_ARGUMENTS + 1] = {0};
    if (statement->operand_count > MAX_ARGUMENTS)
    {
        fail(w, "Vulkan output passes at most 16 arguments");
        return;
    }
    operands[0] = w->function_ids[statement->function];
    for (uint32_t i = 0; i < statement->operand_count; i++)
    {
        const uint32_t argument = operand_at(w, statement->first_operand, i);
        const tb_shader_form_parameter *const parameter =
            TB_ARRAY_AT(callee->parameters, tb_shader_form_parameter, i);
        if (parameter->direction != TB_SHADER_FORM_IN &&
            w->values[argument].storage != TB_SPV_STORAGE_FUNCTION)
        {
            fail(w, "Vulkan output passes `out` arguments through locals only");
        }
        operands[i + 1] = value_of(w, argument);
    }
    const uint32_t result = make_list(w, TB_SPV_OP_FUNCTION_CALL, logical_type(w, callee->result),
                                      operands, statement->operand_count + 1u);
    if (statement->result != TB_SHADER_FORM_NONE)
    {
        w->values[statement->result].id = result;
        w->values[statement->result].storage = SPV_VALUE;
    }
}

static void store(spv_writer *w, const tb_shader_form_statement *statement)
{
    const spv_value *const pointer = &w->values[statement->operands[0]];
    const uint32_t value = value_of(w, statement->operands[1]);
    if (pointer->storage == SPV_TEXEL)
    {
        texel_store(w, statement->operands[0], value);
        return;
    }
    if (pointer->layout || pointer->storage == SPV_VALUE)
    {
        fail(w, "Vulkan output stores to locals, arguments and static variables only");
        return;
    }
    op(w->code, TB_SPV_OP_STORE, 2, pointer->id, value);
}

static const spv_construct *innermost(spv_writer *w, bool loop)
{
    for (uint32_t i = w->construct_count; i > 0; i--)
    {
        if (!loop || w->constructs[i - 1].next != 0)
        {
            return &w->constructs[i - 1];
        }
    }
    fail(w, "Vulkan output met a break or continue outside a loop");
    return NULL;
}

static void statement_of(spv_writer *w, const tb_shader_form_statement *statement)
{
    switch (statement->kind)
    {
    case TB_SHADER_FORM_EMIT:
        for (uint32_t i = statement->operands[0]; i < statement->operands[1] && w->reason == NULL;
             i++)
        {
            if (tb_shader_form_is_emitted(expression_at(w, i)->kind))
            {
                w->values[i] = expression_value(w, i);
            }
        }
        break;
    case TB_SHADER_FORM_IF:
        if_statement(w, statement);
        break;
    case TB_SHADER_FORM_LOOP:
        loop_statement(w, statement);
        break;
    case TB_SHADER_FORM_SWITCH:
        switch_statement(w, statement);
        break;
    case TB_SHADER_FORM_BREAK: {
        const spv_construct *const construct = innermost(w, false);
        if (construct != NULL)
        {
            branch(w, construct->merge);
        }
        break;
    }
    case TB_SHADER_FORM_CONTINUE: {
        const spv_construct *const construct = innermost(w, true);
        if (construct != NULL)
        {
            branch(w, construct->next);
        }
        break;
    }
    case TB_SHADER_FORM_RETURN:
        if (statement->operands[0] == TB_SHADER_FORM_NONE)
        {
            op(w->code, TB_SPV_OP_RETURN, 0);
        }
        else
        {
            op(w->code, TB_SPV_OP_RETURN_VALUE, 1, value_of(w, statement->operands[0]));
        }
        w->terminated = true;
        break;
    case TB_SHADER_FORM_DISCARD:
        demote(w);
        break;
    case TB_SHADER_FORM_STORE:
        store(w, statement);
        break;
    case TB_SHADER_FORM_CALL:
        if (statement->function != TB_SHADER_FORM_NONE)
        {
            call_function(w, statement);
        }
        else
        {
            call_intrinsic(w, statement);
        }
        break;
    case TB_SHADER_FORM_BLOCK:
    case TB_SHADER_FORM_CASE:
    default:
        fail(w, "Vulkan output met a statement out of place");
        break;
    }
}

/* A block's statements, up to the first that ends the SPIR-V block. */
static void block(spv_writer *w, uint32_t index)
{
    if (index == TB_SHADER_FORM_NONE)
    {
        return;
    }
    const tb_shader_form_function *const function = w->function;
    for (uint32_t at = tb_shader_form_statement_at(function, index)->first;
         at != TB_SHADER_FORM_NONE && w->reason == NULL && !w->terminated;
         at = tb_shader_form_statement_at(function, at)->next)
    {
        const tb_shader_form_statement *const statement = tb_shader_form_statement_at(function, at);
        w->location = statement->location;
        if (statement->kind == TB_SHADER_FORM_BLOCK)
        {
            block(w, at);
        }
        else
        {
            statement_of(w, statement);
        }
    }
}

/* -------------------------------------------------------------------------
 * Functions.
 * ------------------------------------------------------------------------- */

static uint32_t parameter_type(spv_writer *w, const tb_shader_form_parameter *parameter)
{
    const uint32_t type = logical_type(w, parameter->type);
    if (parameter->direction == TB_SHADER_FORM_IN)
    {
        return type;
    }
    return type_pointer(w, TB_SPV_STORAGE_FUNCTION, type);
}

static uint32_t function_type(spv_writer *w, const tb_shader_form_function *function)
{
    uint32_t operands[KEY_WORDS - 3] = {0};
    const size_t count = tb_array_length(function->parameters);
    if (count + 1u > KEY_WORDS - 3u)
    {
        fail(w, "Vulkan output takes at most 16 parameters to a function");
        return intern(w, TB_SPV_OP_TYPE_FUNCTION, 0, operands, 1, 0);
    }
    operands[0] = logical_type(w, function->result);
    for (size_t i = 0; i < count; i++)
    {
        operands[i + 1] =
            parameter_type(w, TB_ARRAY_AT(function->parameters, tb_shader_form_parameter, i));
    }
    return intern(w, TB_SPV_OP_TYPE_FUNCTION, 0, operands, (uint32_t)count + 1u, 0);
}

static void write_function(spv_writer *w, uint32_t index)
{
    const tb_shader_form_function *const function = tb_shader_form_function_at(w->form, index);
    w->function = function;
    w->location = function->location;
    w->construct_count = 0;
    const uint32_t result = logical_type(w, function->result);
    const uint32_t type = function_type(w, function);
    op(w->code, TB_SPV_OP_FUNCTION, 4, result, w->function_ids[index], 0, type);
    const size_t parameter_count = tb_array_length(function->parameters);
    w->parameters = (uint32_t *)tb_allocator_calloc(&w->allocator, parameter_count + 1u,
                                                    sizeof(uint32_t), TB_ALIGN_OF(uint32_t));
    for (size_t i = 0; i < parameter_count; i++)
    {
        w->parameters[i] = next_id(w);
        op(w->code, TB_SPV_OP_FUNCTION_PARAMETER, 2,
           parameter_type(w, TB_ARRAY_AT(function->parameters, tb_shader_form_parameter, i)),
           w->parameters[i]);
    }
    label(w, next_id(w));
    const size_t local_count = tb_array_length(function->locals);
    w->locals = (uint32_t *)tb_allocator_calloc(&w->allocator, local_count + 1u, sizeof(uint32_t),
                                                TB_ALIGN_OF(uint32_t));
    for (size_t i = 0; i < local_count; i++)
    {
        const tb_shader_form_local *const local =
            TB_ARRAY_AT(function->locals, tb_shader_form_local, i);
        w->locals[i] = make(w, TB_SPV_OP_VARIABLE,
                            type_pointer(w, TB_SPV_STORAGE_FUNCTION, logical_type(w, local->type)),
                            1, TB_SPV_STORAGE_FUNCTION);
    }
    const size_t expression_count = tb_shader_form_expression_count(function);
    w->values = (spv_value *)tb_allocator_calloc(&w->allocator, expression_count + 1u,
                                                 sizeof(spv_value), TB_ALIGN_OF(spv_value));
    for (size_t i = 0; i < expression_count; i++)
    {
        const tb_shader_form_expression *const expression = expression_at(w, (uint32_t)i);
        if (!tb_shader_form_is_emitted(expression->kind) &&
            expression->kind != TB_SHADER_FORM_CALL_RESULT)
        {
            w->values[i] = named_value(w, expression);
        }
    }
    block(w, function->body);
    if (!w->terminated)
    {
        if (form_type(w, function->result)->kind == TB_SHADER_FORM_VOID)
        {
            op(w->code, TB_SPV_OP_RETURN, 0);
        }
        else
        {
            op(w->code, TB_SPV_OP_UNREACHABLE, 0);
        }
    }
    op(w->code, TB_SPV_OP_FUNCTION_END, 0);
}

/* -------------------------------------------------------------------------
 * The stage's inputs and outputs.
 * ------------------------------------------------------------------------- */

static char lower_ascii(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

/* Semantics are compared without case, as HLSL compares them. */
static bool semantic_is(const char *semantic, const char *name_text)
{
    if (semantic == NULL)
    {
        return false;
    }
    size_t i = 0;
    while (semantic[i] != '\0' && name_text[i] != '\0')
    {
        if (lower_ascii(semantic[i]) != lower_ascii(name_text[i]))
        {
            return false;
        }
        i++;
    }
    return semantic[i] == name_text[i];
}

static bool semantic_starts(const char *semantic, const char *prefix)
{
    for (size_t i = 0; prefix[i] != '\0'; i++)
    {
        if (semantic[i] == '\0' || lower_ascii(semantic[i]) != lower_ascii(prefix[i]))
        {
            return false;
        }
    }
    return true;
}

/* The stage variables written so far, and the next free locations. */
typedef struct stage_io
{
    uint32_t next_input;
    uint32_t next_output;
} stage_io;

static uint32_t stage_variable(spv_writer *w, uint32_t storage, uint32_t type)
{
    const uint32_t variable = next_id(w);
    op(w->globals, TB_SPV_OP_VARIABLE, 3, type_pointer(w, storage, type), variable, storage);
    add_interface(w, variable);
    return variable;
}

static uint32_t builtin_input(spv_writer *w, uint32_t builtin, uint32_t type)
{
    const uint32_t variable = stage_variable(w, TB_SPV_STORAGE_INPUT, type);
    decorate_value(w, variable, TB_SPV_DECORATION_BUILT_IN, builtin);
    return make(w, TB_SPV_OP_LOAD, type, 1, variable);
}

/* A uint vector of three made the shape the parameter is. */
static uint32_t shaped_ids(spv_writer *w, uint32_t form, uint32_t value)
{
    const tb_shader_form_type *const type = form_type(w, form);
    const uint32_t count = components_of(type);
    uint32_t result = value;
    if (count < 3)
    {
        result = first_components(w, type_vector(w, type_uint(w), count), value, count);
    }
    if (type->scalar == TB_SHADER_SCALAR_INT)
    {
        result = make(w, TB_SPV_OP_BITCAST, logical_type(w, form), 1, result);
    }
    return result;
}

static void interpolation(spv_writer *w, uint32_t variable, uint32_t type, uint64_t modifiers)
{
    const tb_shader_form_type *found = form_type(w, type);
    if ((modifiers & TB_SHADER_MODIFIER_NOINTERPOLATION) != 0 || !is_float(found))
    {
        decorate(w, variable, TB_SPV_DECORATION_FLAT);
        return;
    }
    if ((modifiers & TB_SHADER_MODIFIER_NOPERSPECTIVE) != 0)
    {
        decorate(w, variable, TB_SPV_DECORATION_NO_PERSPECTIVE);
    }
    if ((modifiers & TB_SHADER_MODIFIER_CENTROID) != 0)
    {
        decorate(w, variable, TB_SPV_DECORATION_CENTROID);
    }
    if ((modifiers & TB_SHADER_MODIFIER_SAMPLE) != 0)
    {
        fail(w, "Vulkan output does not interpolate at samples yet");
    }
}

static bool interface_type(spv_writer *w, uint32_t type)
{
    const tb_shader_form_type *const found = form_type(w, type);
    if ((found->kind != TB_SHADER_FORM_SCALAR && found->kind != TB_SHADER_FORM_VECTOR) ||
        is_bool(found))
    {
        fail(w, "Vulkan output passes 32-bit numbers and vectors between stages only");
        return false;
    }
    return true;
}

/* One value the stage takes, by its semantic: a system value's built-in,
 * or a variable at the next location, named after its semantic. */
static uint32_t stage_input(spv_writer *w, stage_io *io, const char *semantic, uint32_t type,
                            uint64_t modifiers)
{
    const uint32_t spv_type = logical_type(w, type);
    if (semantic == NULL)
    {
        fail(w, "Vulkan output needs a semantic for each value a stage takes");
        return constant_uint(w, 0);
    }
    if (w->stage == TB_SHADER_FORM_STAGE_VERTEX && semantic_is(semantic, "SV_VertexID"))
    {
        const uint32_t index = builtin_input(w, TB_SPV_BUILTIN_VERTEX_INDEX, type_int(w, true));
        return convert(w, form_type(w, type), spv_type, &int_scalar, type_int(w, true), index);
    }
    if (w->stage == TB_SHADER_FORM_STAGE_VERTEX && semantic_is(semantic, "SV_InstanceID"))
    {
        /* D3D counts instances from the draw's first; Vulkan from zero. */
        capability(w, TB_SPV_CAPABILITY_DRAW_PARAMETERS);
        const uint32_t index = builtin_input(w, TB_SPV_BUILTIN_INSTANCE_INDEX, type_int(w, true));
        const uint32_t base = builtin_input(w, TB_SPV_BUILTIN_BASE_INSTANCE, type_int(w, true));
        const uint32_t instance = make(w, TB_SPV_OP_I_SUB, type_int(w, true), 2, index, base);
        return convert(w, form_type(w, type), spv_type, &int_scalar, type_int(w, true), instance);
    }
    if (w->stage == TB_SHADER_FORM_STAGE_PIXEL && semantic_is(semantic, "SV_Position"))
    {
        const uint32_t position =
            builtin_input(w, TB_SPV_BUILTIN_FRAG_COORD, type_vector(w, type_float(w), 4));
        return first_components(w, spv_type, position, components_of(form_type(w, type)));
    }
    if (w->stage == TB_SHADER_FORM_STAGE_PIXEL && semantic_is(semantic, "SV_IsFrontFace"))
    {
        return builtin_input(w, TB_SPV_BUILTIN_FRONT_FACING, type_bool(w));
    }
    if (w->stage == TB_SHADER_FORM_STAGE_COMPUTE)
    {
        const uint32_t uint3 = type_vector(w, type_uint(w), 3);
        if (semantic_is(semantic, "SV_DispatchThreadID"))
        {
            return shaped_ids(w, type,
                              builtin_input(w, TB_SPV_BUILTIN_GLOBAL_INVOCATION_ID, uint3));
        }
        if (semantic_is(semantic, "SV_GroupThreadID"))
        {
            return shaped_ids(w, type, builtin_input(w, TB_SPV_BUILTIN_LOCAL_INVOCATION_ID, uint3));
        }
        if (semantic_is(semantic, "SV_GroupID"))
        {
            return shaped_ids(w, type, builtin_input(w, TB_SPV_BUILTIN_WORKGROUP_ID, uint3));
        }
        if (semantic_is(semantic, "SV_GroupIndex"))
        {
            return builtin_input(w, TB_SPV_BUILTIN_LOCAL_INVOCATION_INDEX, type_uint(w));
        }
    }
    if (semantic_starts(semantic, "SV_") || w->stage == TB_SHADER_FORM_STAGE_COMPUTE)
    {
        fail(w, tb_fmt_string(&w->allocator, "Vulkan output does not take %s yet", semantic));
        return constant_uint(w, 0);
    }
    if (!interface_type(w, type))
    {
        return constant_uint(w, 0);
    }
    const uint32_t variable = stage_variable(w, TB_SPV_STORAGE_INPUT, spv_type);
    decorate_value(w, variable, TB_SPV_DECORATION_LOCATION, io->next_input++);
    name(w, variable, tb_fmt_string(&w->allocator, "%s%s", TB_SPIRV_INPUT_PREFIX, semantic));
    if (w->stage == TB_SHADER_FORM_STAGE_PIXEL)
    {
        interpolation(w, variable, type, modifiers);
    }
    return make(w, TB_SPV_OP_LOAD, spv_type, 1, variable);
}

static void stage_output(spv_writer *w, stage_io *io, const char *semantic, uint32_t type,
                         uint64_t modifiers, uint32_t value)
{
    const uint32_t spv_type = logical_type(w, type);
    if (semantic == NULL)
    {
        fail(w, "Vulkan output needs a semantic for each value a stage gives");
        return;
    }
    uint32_t variable = 0;
    if (w->stage == TB_SHADER_FORM_STAGE_VERTEX && semantic_is(semantic, "SV_Position"))
    {
        variable = stage_variable(w, TB_SPV_STORAGE_OUTPUT, spv_type);
        decorate_value(w, variable, TB_SPV_DECORATION_BUILT_IN, TB_SPV_BUILTIN_POSITION);
    }
    else if (w->stage == TB_SHADER_FORM_STAGE_PIXEL && semantic_is(semantic, "SV_Depth"))
    {
        variable = stage_variable(w, TB_SPV_STORAGE_OUTPUT, spv_type);
        decorate_value(w, variable, TB_SPV_DECORATION_BUILT_IN, TB_SPV_BUILTIN_FRAG_DEPTH);
        w->depth_replacing = true;
    }
    else if (w->stage == TB_SHADER_FORM_STAGE_PIXEL && semantic_starts(semantic, "SV_Target"))
    {
        const char *const digit = semantic + 9;
        if ((digit[0] != '\0' && (digit[0] < '0' || digit[0] > '7' || digit[1] != '\0')) ||
            !interface_type(w, type))
        {
            fail(w, "Vulkan output writes color targets SV_Target0 to SV_Target7");
            return;
        }
        variable = stage_variable(w, TB_SPV_STORAGE_OUTPUT, spv_type);
        decorate_value(w, variable, TB_SPV_DECORATION_LOCATION,
                       digit[0] == '\0' ? 0u : (uint32_t)(digit[0] - '0'));
    }
    else if (w->stage == TB_SHADER_FORM_STAGE_VERTEX && !semantic_starts(semantic, "SV_"))
    {
        if (!interface_type(w, type))
        {
            return;
        }
        variable = stage_variable(w, TB_SPV_STORAGE_OUTPUT, spv_type);
        decorate_value(w, variable, TB_SPV_DECORATION_LOCATION, io->next_output++);
        name(w, variable, tb_fmt_string(&w->allocator, "%s%s", TB_SPIRV_OUTPUT_PREFIX, semantic));
        if ((modifiers & TB_SHADER_MODIFIER_NOINTERPOLATION) != 0 || !is_float(form_type(w, type)))
        {
            decorate(w, variable, TB_SPV_DECORATION_FLAT);
        }
    }
    else
    {
        fail(w, tb_fmt_string(&w->allocator, "Vulkan output does not give %s yet", semantic));
        return;
    }
    op(w->code, TB_SPV_OP_STORE, 2, variable, value);
}

/* The entry point's results: a struct's members each, or one value. */
static void stage_results(spv_writer *w, stage_io *io, const tb_shader_form_function *entry,
                          uint32_t result)
{
    const tb_shader_form_type *const type = form_type(w, entry->result);
    if (type->kind == TB_SHADER_FORM_VOID)
    {
        return;
    }
    if (type->kind != TB_SHADER_FORM_STRUCT)
    {
        stage_output(w, io, entry->result_semantic, entry->result, 0, result);
        return;
    }
    for (uint32_t i = 0; i < type->member_count && w->reason == NULL; i++)
    {
        const tb_shader_form_member *const member =
            tb_shader_form_member_at(w->form, type->first_member + i);
        const uint32_t value =
            make(w, TB_SPV_OP_COMPOSITE_EXTRACT, logical_type(w, member->type), 2, result, i);
        stage_output(w, io, member->semantic, member->type, member->modifiers, value);
    }
}

/* `main`: read the inputs, call the entry point, write the outputs. */
static uint32_t write_main(spv_writer *w, uint32_t entry_index)
{
    const tb_shader_form_function *const entry = tb_shader_form_function_at(w->form, entry_index);
    const uint32_t main_id = next_id(w);
    const uint32_t void_type = type_void(w);
    const uint32_t type = intern(w, TB_SPV_OP_TYPE_FUNCTION, 0, &void_type, 1, 0);
    op(w->code, TB_SPV_OP_FUNCTION, 4, void_type, main_id, 0, type);
    label(w, next_id(w));
    const size_t count = tb_array_length(entry->parameters);
    uint32_t arguments[MAX_ARGUMENTS + 1] = {0};
    uint32_t outputs[MAX_ARGUMENTS] = {0};
    if (count > MAX_ARGUMENTS)
    {
        fail(w, "Vulkan output takes at most 16 entry point parameters");
        return main_id;
    }
    for (size_t i = 0; i < count; i++)
    {
        const tb_shader_form_parameter *const parameter =
            TB_ARRAY_AT(entry->parameters, tb_shader_form_parameter, i);
        if (parameter->direction != TB_SHADER_FORM_IN)
        {
            outputs[i] =
                make(w, TB_SPV_OP_VARIABLE,
                     type_pointer(w, TB_SPV_STORAGE_FUNCTION, logical_type(w, parameter->type)), 1,
                     TB_SPV_STORAGE_FUNCTION);
        }
    }
    stage_io io = {0};
    for (size_t i = 0; i < count && w->reason == NULL; i++)
    {
        const tb_shader_form_parameter *const parameter =
            TB_ARRAY_AT(entry->parameters, tb_shader_form_parameter, i);
        const tb_shader_form_type *const type_of_parameter = form_type(w, parameter->type);
        if (parameter->direction == TB_SHADER_FORM_OUT)
        {
            arguments[i + 1] = outputs[i];
            continue;
        }
        if (parameter->direction == TB_SHADER_FORM_INOUT)
        {
            fail(w, "Vulkan output does not take `inout` entry point parameters");
            break;
        }
        if (type_of_parameter->kind != TB_SHADER_FORM_STRUCT)
        {
            arguments[i + 1] =
                stage_input(w, &io, parameter->semantic, parameter->type, parameter->modifiers);
            continue;
        }
        uint32_t members[MAX_MEMBERS] = {0};
        if (type_of_parameter->member_count > MAX_MEMBERS)
        {
            fail(w, "Vulkan output takes stage structs of at most 64 members");
            break;
        }
        for (uint32_t j = 0; j < type_of_parameter->member_count && w->reason == NULL; j++)
        {
            const tb_shader_form_member *const member =
                tb_shader_form_member_at(w->form, type_of_parameter->first_member + j);
            members[j] = stage_input(w, &io, member->semantic, member->type,
                                     member->modifiers | parameter->modifiers);
        }
        arguments[i + 1] =
            make_list(w, TB_SPV_OP_COMPOSITE_CONSTRUCT, logical_type(w, parameter->type), members,
                      type_of_parameter->member_count);
    }
    if (w->form->initializer != TB_SHADER_FORM_NONE)
    {
        (void)make(w, TB_SPV_OP_FUNCTION_CALL, void_type, 1, w->function_ids[w->form->initializer]);
    }
    arguments[0] = w->function_ids[entry_index];
    const uint32_t result = make_list(w, TB_SPV_OP_FUNCTION_CALL, logical_type(w, entry->result),
                                      arguments, (uint32_t)count + 1u);
    for (size_t i = 0; i < count && w->reason == NULL; i++)
    {
        const tb_shader_form_parameter *const parameter =
            TB_ARRAY_AT(entry->parameters, tb_shader_form_parameter, i);
        if (parameter->direction == TB_SHADER_FORM_OUT)
        {
            const uint32_t value =
                make(w, TB_SPV_OP_LOAD, logical_type(w, parameter->type), 1, outputs[i]);
            stage_output(w, &io, parameter->semantic, parameter->type, parameter->modifiers, value);
        }
    }
    stage_results(w, &io, entry, result);
    op(w->code, TB_SPV_OP_RETURN, 0);
    op(w->code, TB_SPV_OP_FUNCTION_END, 0);
    return main_id;
}

/* -------------------------------------------------------------------------
 * The module.
 * ------------------------------------------------------------------------- */

static uint32_t execution_model(spv_writer *w)
{
    switch (w->stage)
    {
    case TB_SHADER_FORM_STAGE_VERTEX:
        return TB_SPV_EXECUTION_VERTEX;
    case TB_SHADER_FORM_STAGE_PIXEL:
        return TB_SPV_EXECUTION_FRAGMENT;
    case TB_SHADER_FORM_STAGE_COMPUTE:
        return TB_SPV_EXECUTION_GL_COMPUTE;
    case TB_SHADER_FORM_STAGE_GEOMETRY:
    case TB_SHADER_FORM_STAGE_HULL:
    case TB_SHADER_FORM_STAGE_DOMAIN:
    case TB_SHADER_FORM_STAGE_AMPLIFICATION:
    case TB_SHADER_FORM_STAGE_MESH:
    case TB_SHADER_FORM_STAGE_RAY_GENERATION:
    case TB_SHADER_FORM_STAGE_INTERSECTION:
    case TB_SHADER_FORM_STAGE_ANY_HIT:
    case TB_SHADER_FORM_STAGE_CLOSEST_HIT:
    case TB_SHADER_FORM_STAGE_MISS:
    case TB_SHADER_FORM_STAGE_CALLABLE:
    case TB_SHADER_FORM_STAGE_COUNT:
    default:
        fail(w, "Vulkan output writes vertex, pixel and compute shaders only");
        return TB_SPV_EXECUTION_VERTEX;
    }
}

static bool has_capability(const spv_writer *w, uint32_t which)
{
    for (uint32_t i = 0; i < w->capability_count; i++)
    {
        if (w->capabilities[i] == which)
        {
            return true;
        }
    }
    return false;
}

/* The sections, in SPIR-V's order, after the header. */
static void assemble(spv_writer *w, tb_array *module, uint32_t main_id)
{
    const uint32_t header[TB_SPIRV_HEADER_WORDS] = {TB_SPIRV_MAGIC, TB_SPIRV_VERSION, 0, w->bound,
                                                    0};
    tb_array_append(module, header, TB_SPIRV_HEADER_WORDS);
    for (uint32_t i = 0; i < w->capability_count; i++)
    {
        op(module, TB_SPV_OP_CAPABILITY, 1, w->capabilities[i]);
    }
    if (has_capability(w, TB_SPV_CAPABILITY_RAY_QUERY))
    {
        uint32_t extension[8] = {0};
        const uint32_t extension_words = string_words("SPV_KHR_ray_query", extension, 8);
        instruction(module, TB_SPV_OP_EXTENSION, extension, extension_words);
    }
    uint32_t import[8] = {w->glsl};
    const uint32_t import_words = string_words("GLSL.std.450", import + 1, 7);
    instruction(module, TB_SPV_OP_EXT_INST_IMPORT, import, import_words + 1u);
    op(module, TB_SPV_OP_MEMORY_MODEL, 2, SPV_ADDRESSING_LOGICAL, SPV_MEMORY_MODEL_GLSL450);
    uint32_t entry[3 + 2 + MAX_INTERFACE] = {0};
    entry[0] = execution_model(w);
    entry[1] = main_id;
    const uint32_t name_words = string_words("main", entry + 2, 2);
    memcpy(entry + 2 + name_words, w->interface, w->interface_count * sizeof(uint32_t));
    instruction(module, TB_SPV_OP_ENTRY_POINT, entry, 2u + name_words + w->interface_count);
    if (w->stage == TB_SHADER_FORM_STAGE_PIXEL)
    {
        op(module, TB_SPV_OP_EXECUTION_MODE, 2, main_id, TB_SPV_MODE_ORIGIN_UPPER_LEFT);
        if (w->depth_replacing)
        {
            op(module, TB_SPV_OP_EXECUTION_MODE, 2, main_id, TB_SPV_MODE_DEPTH_REPLACING);
        }
    }
    if (w->stage == TB_SHADER_FORM_STAGE_COMPUTE)
    {
        const unsigned *const group = w->reflection->thread_group;
        op(module, TB_SPV_OP_EXECUTION_MODE, 5, main_id, TB_SPV_MODE_LOCAL_SIZE,
           group[0] == 0 ? 1u : group[0], group[1] == 0 ? 1u : group[1],
           group[2] == 0 ? 1u : group[2]);
    }
    tb_array_append(module, tb_array_data(w->names), tb_array_length(w->names));
    tb_array_append(module, tb_array_data(w->annotations), tb_array_length(w->annotations));
    tb_array_append(module, tb_array_data(w->globals), tb_array_length(w->globals));
    tb_array_append(module, tb_array_data(w->code), tb_array_length(w->code));
}

bool tb_shader_write_spirv(const tb_shader_form *form, const tb_shader_reflection *reflection,
                           tb_arena *arena, const void **code, size_t *size,
                           tb_shader_location *location, const char **reason)
{
    spv_writer writer = {0};
    spv_writer *const w = &writer;
    w->form = form;
    w->reflection = reflection;
    w->allocator = tb_arena_allocator(arena);
    w->bound = 1;
    w->names = TB_ARRAY_CREATE(&w->allocator, uint32_t);
    w->annotations = TB_ARRAY_CREATE(&w->allocator, uint32_t);
    w->globals = TB_ARRAY_CREATE(&w->allocator, uint32_t);
    w->code = TB_ARRAY_CREATE(&w->allocator, uint32_t);
    w->interned = TB_ARRAY_CREATE(&w->allocator, spv_interned);
    const tb_shader_form_entry_point *const entry =
        TB_ARRAY_AT(form->entry_points, tb_shader_form_entry_point, 0);
    w->stage = entry->stage;
    w->location = tb_shader_form_function_at(form, entry->function)->location;
    capability(w, TB_SPV_CAPABILITY_SHADER);
    w->glsl = next_id(w);
    const size_t type_count = tb_array_length(form->types);
    const size_t global_count = tb_array_length(form->globals);
    const size_t function_count = tb_shader_form_function_count(form);
    w->types = (uint32_t *)tb_allocator_calloc(&w->allocator, type_count + 1u, sizeof(uint32_t),
                                               TB_ALIGN_OF(uint32_t));
    w->global_ids = (uint32_t *)tb_allocator_calloc(&w->allocator, global_count + 1u,
                                                    sizeof(uint32_t), TB_ALIGN_OF(uint32_t));
    w->blocks = (spv_block *)tb_allocator_calloc(&w->allocator, global_count + 1u,
                                                 sizeof(spv_block), TB_ALIGN_OF(spv_block));
    w->function_ids = (uint32_t *)tb_allocator_calloc(&w->allocator, function_count + 1u,
                                                      sizeof(uint32_t), TB_ALIGN_OF(uint32_t));
    (void)execution_model(w);
    write_globals(w);
    for (size_t i = 0; i < function_count; i++)
    {
        w->function_ids[i] = next_id(w);
    }
    for (size_t i = 0; i < function_count && w->reason == NULL; i++)
    {
        write_function(w, (uint32_t)i);
    }
    uint32_t main_id = 0;
    if (w->reason == NULL)
    {
        w->location = tb_shader_form_function_at(form, entry->function)->location;
        main_id = write_main(w, entry->function);
    }
    *location = w->location;
    *reason = w->reason;
    if (w->reason != NULL)
    {
        return false;
    }
    tb_array *const module = TB_ARRAY_CREATE(&w->allocator, uint32_t);
    assemble(w, module, main_id);
    *code = tb_array_data(module);
    *size = tb_array_length(module) * sizeof(uint32_t);
    return true;
}
