#include "spirv_check.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

enum
{
    MAGIC = 0x07230203u,
    HEADER = 5,
    OP_NAME = 5,
    OP_EXTENSION = 10,
    OP_EXT_INST_IMPORT = 11,
    OP_EXT_INST = 12,
    OP_MEMORY_MODEL = 14,
    OP_ENTRY_POINT = 15,
    OP_EXECUTION_MODE = 16,
    OP_CAPABILITY = 17,
    OP_TYPE_FIRST = 19,
    OP_TYPE_VECTOR = 23,
    OP_TYPE_MATRIX = 24,
    OP_TYPE_IMAGE = 25,
    OP_TYPE_INT = 21,
    OP_TYPE_FLOAT = 22,
    OP_TYPE_ARRAY = 28,
    OP_TYPE_RUNTIME_ARRAY = 29,
    OP_TYPE_STRUCT = 30,
    OP_TYPE_POINTER = 32,
    OP_TYPE_FUNCTION = 33,
    OP_TYPE_LAST = 33,
    OP_CONSTANT_TRUE = 41,
    OP_CONSTANT_FALSE = 42,
    OP_CONSTANT = 43,
    OP_CONSTANT_COMPOSITE = 44,
    OP_FUNCTION = 54,
    OP_FUNCTION_PARAMETER = 55,
    OP_FUNCTION_END = 56,
    OP_FUNCTION_CALL = 57,
    OP_VARIABLE = 59,
    OP_LOAD = 61,
    OP_STORE = 62,
    OP_DECORATE = 71,
    OP_MEMBER_DECORATE = 72,
    OP_VECTOR_SHUFFLE = 79,
    OP_COMPOSITE_CONSTRUCT = 80,
    OP_COMPOSITE_EXTRACT = 81,
    OP_IMAGE_SAMPLE_IMPLICIT_LOD = 87,
    OP_IMAGE_SAMPLE_EXPLICIT_LOD = 88,
    OP_IMAGE_FETCH = 95,
    OP_IMAGE_READ = 98,
    OP_IMAGE_WRITE = 99,
    OP_LOOP_MERGE = 246,
    OP_SELECTION_MERGE = 247,
    OP_LABEL = 248,
    OP_BRANCH = 249,
    OP_BRANCH_CONDITIONAL = 250,
    OP_SWITCH = 251,
    OP_KILL = 252,
    OP_RETURN = 253,
    OP_RETURN_VALUE = 254,
    OP_UNREACHABLE = 255,
    OP_TYPE_RAY_QUERY = 4472,
    OP_RAY_QUERY_PROCEED = 4477,
    OP_RAY_QUERY_INTERSECTION_TYPE = 4479,
    OP_TYPE_ACCELERATION_STRUCTURE = 5341,
    OP_RAY_QUERY_ANSWER_FIRST = 6016,
    OP_RAY_QUERY_ANSWER_LAST = 6032,
    DECORATION_BLOCK = 2,
    DECORATION_BUILT_IN = 11,
    DECORATION_LOCATION = 30,
    DECORATION_BINDING = 33,
    DECORATION_DESCRIPTOR_SET = 34,
    STORAGE_UNIFORM_CONSTANT = 0,
    STORAGE_INPUT = 1,
    STORAGE_UNIFORM = 2,
    STORAGE_OUTPUT = 3,
    STORAGE_FUNCTION = 7,
    STORAGE_PUSH_CONSTANT = 9,
    STORAGE_STORAGE_BUFFER = 12,
    CAPABILITY_SHADER = 1
};

/* The sections of a module, in their order. */
typedef enum section
{
    SECTION_CAPABILITY,
    SECTION_IMPORT,
    SECTION_MEMORY_MODEL,
    SECTION_ENTRY_POINT,
    SECTION_EXECUTION_MODE,
    SECTION_DEBUG,
    SECTION_ANNOTATION,
    SECTION_GLOBAL,
    SECTION_FUNCTION
} section;

/* What the checker knows of each id. */
typedef struct id_info
{
    uint32_t opcode;   /* Of the instruction that defined it; 0 for none yet. */
    uint32_t storage;  /* A variable's. */
    uint32_t pointee;  /* A pointer type's. */
    uint32_t type;     /* A variable's pointer type. */
    uint32_t function; /* A label's function, counted from 1. */
    uint32_t element;  /* An array's. */
    bool global;
    bool location;
    bool builtin;
    bool set;
    bool binding;
    bool block;
    bool used_in_function;
    bool in_interface;
} id_info;

typedef struct checker
{
    const uint32_t *words;
    size_t count;
    uint32_t bound;
    id_info *ids;
    char *why;
    size_t capacity;
} checker;

/* Say why a module is refused: what, at which word, and the value at fault. */
static bool refuse(checker *c, const char *message, size_t at, uint32_t value)
{
    (void)tb_fmt_buffer(c->why, c->capacity, "%s (word %zu, value %u)", message, at,
                        (unsigned)value);
    return false;
}

static uint32_t opcode_of(uint32_t word)
{
    return word & 0xFFFFu;
}

static uint32_t length_of(uint32_t word)
{
    return word >> 16;
}

/* Words of the literal string at `at` of an instruction, its NUL included. */
static uint32_t string_length(const uint32_t *operands, uint32_t count, uint32_t at)
{
    for (uint32_t i = at; i < count; i++)
    {
        const uint32_t word = operands[i];
        if ((word & 0xFF000000u) == 0 || (word & 0x00FF0000u) == 0 || (word & 0x0000FF00u) == 0 ||
            (word & 0x000000FFu) == 0)
        {
            return i - at + 1u;
        }
    }
    return count - at;
}

static bool is_terminator(uint32_t opcode)
{
    return opcode == OP_BRANCH || opcode == OP_BRANCH_CONDITIONAL || opcode == OP_SWITCH ||
           opcode == OP_KILL || opcode == OP_RETURN || opcode == OP_RETURN_VALUE ||
           opcode == OP_UNREACHABLE;
}

static bool is_type(uint32_t opcode)
{
    return (opcode >= OP_TYPE_FIRST && opcode <= OP_TYPE_LAST) || opcode == OP_TYPE_RAY_QUERY ||
           opcode == OP_TYPE_ACCELERATION_STRUCTURE;
}

/* Whether an opcode has a result type and a result id, in that order. */
static bool has_result_type(uint32_t opcode)
{
    if (opcode >= OP_CONSTANT_TRUE && opcode <= OP_CONSTANT_COMPOSITE)
    {
        return true;
    }
    if (opcode == OP_EXT_INST || opcode == OP_FUNCTION || opcode == OP_FUNCTION_PARAMETER ||
        opcode == OP_FUNCTION_CALL || opcode == OP_VARIABLE || opcode == OP_LOAD)
    {
        return true;
    }
    return (opcode >= 65 && opcode <= 70) || (opcode >= 77 && opcode <= 98) ||
           (opcode >= 100 && opcode <= 215) || opcode == 400 || opcode == OP_RAY_QUERY_PROCEED ||
           opcode == OP_RAY_QUERY_INTERSECTION_TYPE ||
           (opcode >= OP_RAY_QUERY_ANSWER_FIRST && opcode <= OP_RAY_QUERY_ANSWER_LAST);
}

/* Whether operand `at` (after the first word) of an instruction is an id. */
static bool is_id_operand(const uint32_t *operands, uint32_t count, uint32_t opcode, uint32_t at)
{
    switch (opcode)
    {
    case OP_NAME:
    case OP_EXECUTION_MODE:
    case OP_DECORATE:
    case OP_MEMBER_DECORATE:
        return at == 0;
    case OP_EXT_INST_IMPORT:
    case OP_CAPABILITY:
    case OP_EXTENSION:
    case OP_MEMORY_MODEL:
    case OP_LABEL:
        return at == 0 && opcode == OP_LABEL;
    case OP_EXT_INST:
        return at != 3;
    case OP_ENTRY_POINT:
        return at == 1 || at >= 2u + string_length(operands, count, 2);
    case OP_TYPE_INT:
    case OP_TYPE_FLOAT:
        return at == 0;
    case OP_TYPE_VECTOR:
    case OP_TYPE_MATRIX:
    case OP_TYPE_IMAGE:
        return at <= 1;
    case OP_TYPE_POINTER:
        return at != 1;
    case OP_CONSTANT:
        return at <= 1;
    case OP_FUNCTION:
        return at != 2;
    case OP_VARIABLE:
        return at != 2;
    case OP_LOAD:
        return at <= 2;
    case OP_STORE:
        return at <= 1;
    case OP_VECTOR_SHUFFLE:
        return at <= 3;
    case OP_COMPOSITE_EXTRACT:
        return at <= 2;
    case OP_IMAGE_SAMPLE_IMPLICIT_LOD:
    case OP_IMAGE_SAMPLE_EXPLICIT_LOD:
    case OP_IMAGE_FETCH:
    case OP_IMAGE_READ:
        return at != 4;
    case OP_IMAGE_WRITE:
        return at != 3;
    case OP_LOOP_MERGE:
        return at <= 1;
    case OP_SELECTION_MERGE:
        return at == 0;
    case OP_BRANCH_CONDITIONAL:
        return at <= 2;
    case OP_SWITCH:
        return at <= 1 || at % 2u == 1u;
    default:
        return true;
    }
}

/* Whether a forward reference is allowed at an operand: names, decorations,
 * entry points, branches and merges name what comes later. */
static bool may_forward(uint32_t opcode, uint32_t at)
{
    if (opcode == OP_NAME || opcode == OP_DECORATE || opcode == OP_MEMBER_DECORATE ||
        opcode == OP_ENTRY_POINT || opcode == OP_EXECUTION_MODE)
    {
        return true;
    }
    if (opcode == OP_BRANCH || opcode == OP_BRANCH_CONDITIONAL || opcode == OP_SWITCH ||
        opcode == OP_LOOP_MERGE || opcode == OP_SELECTION_MERGE)
    {
        return true;
    }
    return opcode == OP_FUNCTION_CALL && at == 2;
}

static section section_of(uint32_t opcode)
{
    if (opcode == OP_CAPABILITY)
    {
        return SECTION_CAPABILITY;
    }
    if (opcode == OP_EXTENSION || opcode == OP_EXT_INST_IMPORT)
    {
        return SECTION_IMPORT;
    }
    if (opcode == OP_MEMORY_MODEL)
    {
        return SECTION_MEMORY_MODEL;
    }
    if (opcode == OP_ENTRY_POINT)
    {
        return SECTION_ENTRY_POINT;
    }
    if (opcode == OP_EXECUTION_MODE)
    {
        return SECTION_EXECUTION_MODE;
    }
    if (opcode >= 1 && opcode <= 8)
    {
        return SECTION_DEBUG;
    }
    if (opcode >= OP_DECORATE && opcode <= 76)
    {
        return SECTION_ANNOTATION;
    }
    if (is_type(opcode) || (opcode >= OP_TYPE_FIRST && opcode <= 52) || opcode == OP_VARIABLE)
    {
        return SECTION_GLOBAL;
    }
    return SECTION_FUNCTION;
}

/* The first pass: the header, the layout of sections, and each result id
 * defined once, within the bound. */
static bool define_ids(checker *c)
{
    section current = SECTION_CAPABILITY;
    bool in_function = false;
    uint32_t function = 0;
    for (size_t at = HEADER; at < c->count;)
    {
        const uint32_t length = length_of(c->words[at]);
        const uint32_t opcode = opcode_of(c->words[at]);
        if (length == 0 || at + length > c->count)
        {
            return refuse(c, "an instruction runs past the module", at, length);
        }
        const uint32_t *const operands = c->words + at + 1;
        const uint32_t count = length - 1u;
        if (opcode == OP_FUNCTION)
        {
            in_function = true;
            function++;
        }
        const section expected = in_function ? SECTION_FUNCTION : section_of(opcode);
        if (expected < current)
        {
            return refuse(c, "an instruction is out of its section", at, opcode);
        }
        current = expected;
        if (opcode == OP_FUNCTION_END)
        {
            in_function = false;
        }
        uint32_t result = 0;
        if (has_result_type(opcode) && count >= 2)
        {
            result = operands[1];
        }
        else if (opcode == OP_EXT_INST_IMPORT || opcode == OP_LABEL || is_type(opcode))
        {
            result = count >= 1 ? operands[0] : 0u;
        }
        if (result != 0)
        {
            if (result >= c->bound)
            {
                return refuse(c, "an id is past the bound", at, result);
            }
            if (c->ids[result].opcode != 0)
            {
                return refuse(c, "an id is defined twice", at, result);
            }
            id_info *const info = &c->ids[result];
            info->opcode = opcode;
            info->global = !in_function;
            info->function = opcode == OP_LABEL ? function : 0u;
            if (opcode == OP_VARIABLE && count >= 3)
            {
                info->storage = operands[2];
                info->type = operands[0];
            }
            if ((opcode == OP_TYPE_ARRAY || opcode == OP_TYPE_RUNTIME_ARRAY) && count >= 2)
            {
                info->element = operands[1];
            }
            if (opcode == OP_TYPE_POINTER && count >= 3)
            {
                info->storage = operands[1];
                info->pointee = operands[2];
            }
        }
        at += length;
    }
    return !in_function || refuse(c, "a function has no end", c->count, 0);
}

/* The second pass: each id an operand names is defined, before its use
 * outside the forward references SPIR-V allows; decorations noted. */
static bool use_ids(checker *c)
{
    bool in_function = false;
    for (size_t at = HEADER; at < c->count; at += length_of(c->words[at]))
    {
        const uint32_t length = length_of(c->words[at]);
        const uint32_t opcode = opcode_of(c->words[at]);
        const uint32_t *const operands = c->words + at + 1;
        const uint32_t count = length - 1u;
        in_function = opcode == OP_FUNCTION       ? true
                      : opcode == OP_FUNCTION_END ? false
                                                  : in_function;
        const uint32_t result = has_result_type(opcode) && count >= 2 ? operands[1] : 0u;
        for (uint32_t i = 0; i < count; i++)
        {
            if (!is_id_operand(operands, count, opcode, i) || (result != 0 && i == 1))
            {
                continue;
            }
            const uint32_t id = operands[i];
            if (opcode == OP_LABEL || (is_type(opcode) && i == 0))
            {
                continue;
            }
            if (id == 0 || id >= c->bound || c->ids[id].opcode == 0)
            {
                return refuse(c, "an instruction names an id that is not defined", at, id);
            }
            if (in_function && c->ids[id].global && c->ids[id].opcode == OP_VARIABLE)
            {
                c->ids[id].used_in_function = true;
            }
        }
        /* A vector is made of at least two parts: drivers take no vector
         * made of one vector. */
        if (opcode == OP_COMPOSITE_CONSTRUCT && count >= 2 &&
            c->ids[operands[0]].opcode == OP_TYPE_VECTOR && count < 4)
        {
            return refuse(c, "a vector is constructed from fewer than two parts", at, result);
        }
        if (opcode == OP_DECORATE && count >= 2)
        {
            id_info *const info = &c->ids[operands[0]];
            info->location = info->location || operands[1] == DECORATION_LOCATION;
            info->builtin = info->builtin || operands[1] == DECORATION_BUILT_IN;
            info->set = info->set || operands[1] == DECORATION_DESCRIPTOR_SET;
            info->binding = info->binding || operands[1] == DECORATION_BINDING;
            info->block = info->block || operands[1] == DECORATION_BLOCK;
        }
        if (opcode == OP_ENTRY_POINT)
        {
            for (uint32_t i = 2u + string_length(operands, count, 2); i < count; i++)
            {
                c->ids[operands[i]].in_interface = true;
            }
        }
    }
    return true;
}

/* Each id an instruction of a function or of the globals uses is defined
 * earlier in the module, but for labels and functions, so that values are
 * written before what reads them. */
static bool defined_before(checker *c)
{
    bool *const seen = (bool *)tb_calloc(c->bound + 1u, sizeof(bool));
    bool ok = true;
    for (size_t at = HEADER; at < c->count && ok; at += length_of(c->words[at]))
    {
        const uint32_t length = length_of(c->words[at]);
        const uint32_t opcode = opcode_of(c->words[at]);
        const uint32_t *const operands = c->words + at + 1;
        const uint32_t count = length - 1u;
        const bool typed = has_result_type(opcode) && count >= 2;
        for (uint32_t i = 0; i < count && ok; i++)
        {
            if (!is_id_operand(operands, count, opcode, i) || (typed && i == 1) ||
                may_forward(opcode, i) || opcode == OP_LABEL || (is_type(opcode) && i == 0) ||
                opcode == OP_EXT_INST_IMPORT)
            {
                continue;
            }
            if (!seen[operands[i]])
            {
                ok = refuse(c, "an instruction uses an id before it is defined", at, operands[i]);
            }
        }
        uint32_t result = typed ? operands[1] : 0u;
        if (opcode == OP_EXT_INST_IMPORT || opcode == OP_LABEL || is_type(opcode))
        {
            result = operands[0];
        }
        seen[result] = true;
    }
    tb_free(seen);
    return ok;
}

/* Each function is blocks that begin with a label and end with one
 * terminator; merges precede branches; branches name labels of the same
 * function; a function's variables open its first block. */
static bool check_blocks(checker *c)
{
    bool in_block = false;
    bool first_block = false;
    bool past_variables = false;
    uint32_t function = 0;
    uint32_t previous = 0;
    for (size_t at = HEADER; at < c->count; at += length_of(c->words[at]))
    {
        const uint32_t opcode = opcode_of(c->words[at]);
        const uint32_t *const operands = c->words + at + 1;
        const uint32_t count = length_of(c->words[at]) - 1u;
        if (opcode == OP_FUNCTION)
        {
            function++;
            first_block = true;
            previous = opcode;
            continue;
        }
        if (function == 0 || opcode == OP_FUNCTION_PARAMETER)
        {
            previous = opcode;
            continue;
        }
        if (opcode == OP_FUNCTION_END)
        {
            if (in_block)
            {
                return refuse(c, "a block has no terminator", at, 0);
            }
            previous = opcode;
            continue;
        }
        if (opcode == OP_LABEL)
        {
            if (in_block)
            {
                return refuse(c, "a block has no terminator", at, 0);
            }
            if (previous == OP_LABEL ||
                (previous != OP_FUNCTION && previous != OP_FUNCTION_PARAMETER &&
                 !is_terminator(previous)))
            {
                return refuse(c, "a label does not follow a terminator", at, 0);
            }
            in_block = true;
            past_variables = !first_block;
            first_block = false;
            previous = opcode;
            continue;
        }
        if (!in_block)
        {
            return refuse(c, "an instruction is in no block", at, opcode);
        }
        if (opcode == OP_VARIABLE)
        {
            if (past_variables || count < 3 || operands[2] != STORAGE_FUNCTION)
            {
                return refuse(c, "a function variable is not at the start of the first block", at,
                              0);
            }
        }
        else
        {
            past_variables = true;
        }
        if (previous == OP_SELECTION_MERGE && opcode != OP_BRANCH_CONDITIONAL &&
            opcode != OP_SWITCH)
        {
            return refuse(c, "a selection merge precedes no branch", at, 0);
        }
        if (previous == OP_LOOP_MERGE && opcode != OP_BRANCH && opcode != OP_BRANCH_CONDITIONAL)
        {
            return refuse(c, "a loop merge precedes no branch", at, 0);
        }
        if (opcode == OP_BRANCH || opcode == OP_BRANCH_CONDITIONAL || opcode == OP_SWITCH ||
            opcode == OP_LOOP_MERGE || opcode == OP_SELECTION_MERGE)
        {
            for (uint32_t i = 0; i < count; i++)
            {
                const bool target = opcode == OP_BRANCH               ? i == 0
                                    : opcode == OP_BRANCH_CONDITIONAL ? i == 1 || i == 2
                                    : opcode == OP_SWITCH     ? i == 1 || (i >= 3 && i % 2u == 1u)
                                    : opcode == OP_LOOP_MERGE ? i <= 1
                                                              : i == 0;
                if (!target)
                {
                    continue;
                }
                const id_info *const info = &c->ids[operands[i]];
                if (info->opcode != OP_LABEL || info->function != function)
                {
                    return refuse(c, "a branch names no label of its function", at, operands[i]);
                }
            }
        }
        if (is_terminator(opcode))
        {
            in_block = false;
        }
        previous = opcode;
    }
    return true;
}

/* The module's global variables, as Vulkan requires them: each one a
 * function uses is in the entry point's interface; stage variables have a
 * location or are built in; resources a set and a binding, and blocks their
 * Block decoration. */
static bool check_variables(checker *c)
{
    for (uint32_t id = 1; id < c->bound; id++)
    {
        const id_info *const info = &c->ids[id];
        if (info->opcode != OP_VARIABLE || !info->global)
        {
            continue;
        }
        if (info->used_in_function && !info->in_interface)
        {
            return refuse(c, "a variable a function uses is not in the interface", id, 0);
        }
        if ((info->storage == STORAGE_INPUT || info->storage == STORAGE_OUTPUT) &&
            info->location == info->builtin)
        {
            return refuse(c, "a stage variable has no location or built-in", id, 0);
        }
        if ((info->storage == STORAGE_UNIFORM_CONSTANT || info->storage == STORAGE_UNIFORM ||
             info->storage == STORAGE_STORAGE_BUFFER) &&
            (!info->set || !info->binding))
        {
            return refuse(c, "a resource variable has no set or binding", id, 0);
        }
        if (info->storage == STORAGE_UNIFORM || info->storage == STORAGE_PUSH_CONSTANT ||
            info->storage == STORAGE_STORAGE_BUFFER)
        {
            uint32_t pointee = c->ids[info->type].pointee;
            if (c->ids[pointee].opcode == OP_TYPE_RUNTIME_ARRAY)
            {
                pointee = c->ids[pointee].element;
            }
            if (c->ids[pointee].opcode != OP_TYPE_STRUCT || !c->ids[pointee].block)
            {
                return refuse(c, "a block variable's struct is not decorated Block", id, pointee);
            }
        }
    }
    return true;
}

bool tb_spirv_check(const void *code, size_t size, char *why, size_t capacity)
{
    checker c = {0};
    c.why = why;
    c.capacity = capacity;
    why[0] = '\0';
    if (code == NULL || size % 4u != 0 || size < HEADER * 4u)
    {
        return refuse(&c, "the module is no whole number of words", size, 0);
    }
    c.words = (const uint32_t *)code;
    c.count = size / 4u;
    if (c.words[0] != MAGIC || c.words[1] != 0x00010600u || c.words[4] != 0)
    {
        return refuse(&c, "the header is not SPIR-V 1.6", 0, c.words[1]);
    }
    c.bound = c.words[3];
    if (c.bound == 0 || c.bound > (1u << 22))
    {
        return refuse(&c, "the bound is out of range", 3, c.bound);
    }
    c.ids = (id_info *)tb_calloc(c.bound, sizeof(id_info));
    bool ok = define_ids(&c) && use_ids(&c) && defined_before(&c) && check_blocks(&c) &&
              check_variables(&c);
    if (ok && !tb_spirv_has_capability(code, size, CAPABILITY_SHADER))
    {
        ok = refuse(&c, "the module declares no Shader capability", 0, 0);
    }
    tb_free(c.ids);
    return ok;
}

bool tb_spirv_has_instruction(const void *code, size_t size, uint32_t opcode,
                              const uint32_t *operands, size_t count)
{
    const uint32_t *const words = (const uint32_t *)code;
    const size_t total = size / 4u;
    for (size_t at = HEADER; at < total && length_of(words[at]) > 0; at += length_of(words[at]))
    {
        if (opcode_of(words[at]) == opcode && length_of(words[at]) > count &&
            (count == 0 || memcmp(words + at + 1, operands, count * sizeof(uint32_t)) == 0))
        {
            return true;
        }
    }
    return false;
}

bool tb_spirv_has_capability(const void *code, size_t size, uint32_t capability)
{
    return tb_spirv_has_instruction(code, size, OP_CAPABILITY, &capability, 1);
}

uint32_t tb_spirv_location_of(const void *code, size_t size, const char *text)
{
    const uint32_t *const words = (const uint32_t *)code;
    const size_t total = size / 4u;
    uint32_t id = 0;
    for (size_t at = HEADER; at < total && length_of(words[at]) > 0; at += length_of(words[at]))
    {
        if (opcode_of(words[at]) == OP_NAME && length_of(words[at]) > 2 &&
            tb_str_equal((const char *)(words + at + 2), text))
        {
            id = words[at + 1];
        }
    }
    for (size_t at = HEADER; at < total && length_of(words[at]) > 0 && id != 0;
         at += length_of(words[at]))
    {
        if (opcode_of(words[at]) == OP_DECORATE && length_of(words[at]) == 4 &&
            words[at + 1] == id && words[at + 2] == DECORATION_LOCATION)
        {
            return words[at + 3];
        }
    }
    return UINT32_MAX;
}
