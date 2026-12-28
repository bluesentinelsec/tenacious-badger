/* Writing SPIR-V for Vulkan from the compiler's own form, and the module
 * layout the Vulkan backend binds it with.
 *
 * Every module is SPIR-V 1.6 for Vulkan 1.3, in the logical addressing
 * model and the GLSL450 memory model, with one entry point named `main`.
 * The enumerants below are the SPIR-V specification's own values; only those
 * the writer and the backend use are named.
 *
 * Bindless resources follow Shader Model 6.6's heaps. Descriptor set 0 holds
 * the resource heap as arrays indexed by the same heap index, each of
 * the heap's size: sampled images (every 2D, 2D array and cube shape aliases
 * binding 0), storage images (binding 1), byte-address buffers (binding 2),
 * samplers (binding 3), and, on a device that traces rays, acceleration
 * structures (binding 4). `b0` is the push-constant block; `b1` and `b2`
 * are uniform buffers at bindings 0 and 1 of descriptor set 1.
 *
 * Stage inputs and outputs that are not system values are named after their
 * HLSL semantic, `in.var.TEXCOORD0` and `out.var.TEXCOORD0`, as DXC names
 * them, and take locations in the order they are declared. The backend links
 * a pixel shader's inputs to its vertex shader's outputs by those names, and
 * a pipeline's vertex attributes to the vertex shader's inputs. */
#ifndef TB_SHADER_SPIRV_H
#define TB_SHADER_SPIRV_H

#include "badger/shader.h"
#include "shader_form.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TB_SPIRV_MAGIC 0x07230203u
#define TB_SPIRV_VERSION 0x00010600u /* 1.6 */
#define TB_SPIRV_HEADER_WORDS 5u

/* The descriptor sets and bindings of the one layout every pipeline shares. */
#define TB_SPIRV_HEAP_SET 0u
#define TB_SPIRV_SAMPLED_IMAGE_BINDING 0u
#define TB_SPIRV_STORAGE_IMAGE_BINDING 1u
#define TB_SPIRV_BUFFER_BINDING 2u
#define TB_SPIRV_SAMPLER_BINDING 3u
#define TB_SPIRV_ACCELERATION_BINDING 4u
#define TB_SPIRV_HEAP_BINDINGS 5u
#define TB_SPIRV_CONSTANT_SET 1u /* b1 at binding 0, b2 at binding 1. */
#define TB_SPIRV_PUSH_CONSTANT_BYTES 128u

/* Prefixes of the names of stage inputs and outputs. */
#define TB_SPIRV_INPUT_PREFIX "in.var."
#define TB_SPIRV_OUTPUT_PREFIX "out.var."

/* Opcodes. */
typedef enum tb_spirv_op
{
    TB_SPV_OP_NAME = 5,
    TB_SPV_OP_EXTENSION = 10,
    TB_SPV_OP_EXT_INST_IMPORT = 11,
    TB_SPV_OP_EXT_INST = 12,
    TB_SPV_OP_MEMORY_MODEL = 14,
    TB_SPV_OP_ENTRY_POINT = 15,
    TB_SPV_OP_EXECUTION_MODE = 16,
    TB_SPV_OP_CAPABILITY = 17,
    TB_SPV_OP_TYPE_VOID = 19,
    TB_SPV_OP_TYPE_BOOL = 20,
    TB_SPV_OP_TYPE_INT = 21,
    TB_SPV_OP_TYPE_FLOAT = 22,
    TB_SPV_OP_TYPE_VECTOR = 23,
    TB_SPV_OP_TYPE_MATRIX = 24,
    TB_SPV_OP_TYPE_IMAGE = 25,
    TB_SPV_OP_TYPE_SAMPLER = 26,
    TB_SPV_OP_TYPE_SAMPLED_IMAGE = 27,
    TB_SPV_OP_TYPE_ARRAY = 28,
    TB_SPV_OP_TYPE_RUNTIME_ARRAY = 29,
    TB_SPV_OP_TYPE_STRUCT = 30,
    TB_SPV_OP_TYPE_POINTER = 32,
    TB_SPV_OP_TYPE_FUNCTION = 33,
    TB_SPV_OP_CONSTANT_TRUE = 41,
    TB_SPV_OP_CONSTANT_FALSE = 42,
    TB_SPV_OP_CONSTANT = 43,
    TB_SPV_OP_CONSTANT_COMPOSITE = 44,
    TB_SPV_OP_FUNCTION = 54,
    TB_SPV_OP_FUNCTION_PARAMETER = 55,
    TB_SPV_OP_FUNCTION_END = 56,
    TB_SPV_OP_FUNCTION_CALL = 57,
    TB_SPV_OP_VARIABLE = 59,
    TB_SPV_OP_LOAD = 61,
    TB_SPV_OP_STORE = 62,
    TB_SPV_OP_ACCESS_CHAIN = 65,
    TB_SPV_OP_DECORATE = 71,
    TB_SPV_OP_MEMBER_DECORATE = 72,
    TB_SPV_OP_VECTOR_EXTRACT_DYNAMIC = 77,
    TB_SPV_OP_VECTOR_SHUFFLE = 79,
    TB_SPV_OP_COMPOSITE_CONSTRUCT = 80,
    TB_SPV_OP_COMPOSITE_EXTRACT = 81,
    TB_SPV_OP_TRANSPOSE = 84,
    TB_SPV_OP_SAMPLED_IMAGE = 86,
    TB_SPV_OP_IMAGE_SAMPLE_IMPLICIT_LOD = 87,
    TB_SPV_OP_IMAGE_SAMPLE_EXPLICIT_LOD = 88,
    TB_SPV_OP_IMAGE_FETCH = 95,
    TB_SPV_OP_IMAGE_READ = 98,
    TB_SPV_OP_IMAGE_WRITE = 99,
    TB_SPV_OP_CONVERT_F_TO_U = 109,
    TB_SPV_OP_CONVERT_F_TO_S = 110,
    TB_SPV_OP_CONVERT_S_TO_F = 111,
    TB_SPV_OP_CONVERT_U_TO_F = 112,
    TB_SPV_OP_BITCAST = 124,
    TB_SPV_OP_S_NEGATE = 126,
    TB_SPV_OP_F_NEGATE = 127,
    TB_SPV_OP_I_ADD = 128,
    TB_SPV_OP_F_ADD = 129,
    TB_SPV_OP_I_SUB = 130,
    TB_SPV_OP_F_SUB = 131,
    TB_SPV_OP_I_MUL = 132,
    TB_SPV_OP_F_MUL = 133,
    TB_SPV_OP_U_DIV = 134,
    TB_SPV_OP_S_DIV = 135,
    TB_SPV_OP_F_DIV = 136,
    TB_SPV_OP_U_MOD = 137,
    TB_SPV_OP_S_REM = 138,
    TB_SPV_OP_F_REM = 140,
    TB_SPV_OP_VECTOR_TIMES_SCALAR = 142,
    TB_SPV_OP_MATRIX_TIMES_SCALAR = 143,
    TB_SPV_OP_VECTOR_TIMES_MATRIX = 144,
    TB_SPV_OP_MATRIX_TIMES_VECTOR = 145,
    TB_SPV_OP_MATRIX_TIMES_MATRIX = 146,
    TB_SPV_OP_DOT = 148,
    TB_SPV_OP_ANY = 154,
    TB_SPV_OP_ALL = 155,
    TB_SPV_OP_IS_NAN = 156,
    TB_SPV_OP_IS_INF = 157,
    TB_SPV_OP_COPY_LOGICAL = 400,
    TB_SPV_OP_LOGICAL_EQUAL = 164,
    TB_SPV_OP_LOGICAL_NOT_EQUAL = 165,
    TB_SPV_OP_LOGICAL_OR = 166,
    TB_SPV_OP_LOGICAL_AND = 167,
    TB_SPV_OP_LOGICAL_NOT = 168,
    TB_SPV_OP_SELECT = 169,
    TB_SPV_OP_I_EQUAL = 170,
    TB_SPV_OP_I_NOT_EQUAL = 171,
    TB_SPV_OP_U_GREATER_THAN = 172,
    TB_SPV_OP_S_GREATER_THAN = 173,
    TB_SPV_OP_U_GREATER_THAN_EQUAL = 174,
    TB_SPV_OP_S_GREATER_THAN_EQUAL = 175,
    TB_SPV_OP_U_LESS_THAN = 176,
    TB_SPV_OP_S_LESS_THAN = 177,
    TB_SPV_OP_U_LESS_THAN_EQUAL = 178,
    TB_SPV_OP_S_LESS_THAN_EQUAL = 179,
    TB_SPV_OP_F_ORD_EQUAL = 180,
    TB_SPV_OP_F_UNORD_NOT_EQUAL = 183,
    TB_SPV_OP_F_ORD_LESS_THAN = 184,
    TB_SPV_OP_F_ORD_GREATER_THAN = 186,
    TB_SPV_OP_F_ORD_LESS_THAN_EQUAL = 188,
    TB_SPV_OP_F_ORD_GREATER_THAN_EQUAL = 190,
    TB_SPV_OP_SHIFT_RIGHT_LOGICAL = 194,
    TB_SPV_OP_SHIFT_RIGHT_ARITHMETIC = 195,
    TB_SPV_OP_SHIFT_LEFT_LOGICAL = 196,
    TB_SPV_OP_BITWISE_OR = 197,
    TB_SPV_OP_BITWISE_XOR = 198,
    TB_SPV_OP_BITWISE_AND = 199,
    TB_SPV_OP_NOT = 200,
    TB_SPV_OP_BIT_REVERSE = 204,
    TB_SPV_OP_BIT_COUNT = 205,
    TB_SPV_OP_DPDX = 207,
    TB_SPV_OP_DPDY = 208,
    TB_SPV_OP_FWIDTH = 209,
    TB_SPV_OP_CONTROL_BARRIER = 224,
    TB_SPV_OP_MEMORY_BARRIER = 225,
    TB_SPV_OP_LOOP_MERGE = 246,
    TB_SPV_OP_SELECTION_MERGE = 247,
    TB_SPV_OP_LABEL = 248,
    TB_SPV_OP_BRANCH = 249,
    TB_SPV_OP_BRANCH_CONDITIONAL = 250,
    TB_SPV_OP_SWITCH = 251,
    TB_SPV_OP_KILL = 252,
    TB_SPV_OP_RETURN = 253,
    TB_SPV_OP_RETURN_VALUE = 254,
    TB_SPV_OP_UNREACHABLE = 255,
    TB_SPV_OP_TYPE_RAY_QUERY = 4472,
    TB_SPV_OP_RAY_QUERY_INITIALIZE = 4473,
    TB_SPV_OP_RAY_QUERY_TERMINATE = 4474,
    TB_SPV_OP_RAY_QUERY_GENERATE_INTERSECTION = 4475,
    TB_SPV_OP_RAY_QUERY_CONFIRM_INTERSECTION = 4476,
    TB_SPV_OP_RAY_QUERY_PROCEED = 4477,
    TB_SPV_OP_RAY_QUERY_INTERSECTION_TYPE = 4479,
    TB_SPV_OP_TYPE_ACCELERATION_STRUCTURE = 5341,
    TB_SPV_OP_DEMOTE_TO_HELPER_INVOCATION = 5380,
    TB_SPV_OP_RAY_QUERY_RAY_T_MIN = 6016,
    TB_SPV_OP_RAY_QUERY_RAY_FLAGS = 6017,
    TB_SPV_OP_RAY_QUERY_T = 6018,
    TB_SPV_OP_RAY_QUERY_INSTANCE_CUSTOM_INDEX = 6019,
    TB_SPV_OP_RAY_QUERY_INSTANCE_ID = 6020,
    TB_SPV_OP_RAY_QUERY_INSTANCE_RECORD_OFFSET = 6021,
    TB_SPV_OP_RAY_QUERY_GEOMETRY_INDEX = 6022,
    TB_SPV_OP_RAY_QUERY_PRIMITIVE_INDEX = 6023,
    TB_SPV_OP_RAY_QUERY_BARYCENTRICS = 6024,
    TB_SPV_OP_RAY_QUERY_FRONT_FACE = 6025,
    TB_SPV_OP_RAY_QUERY_CANDIDATE_AABB_OPAQUE = 6026,
    TB_SPV_OP_RAY_QUERY_OBJECT_RAY_DIRECTION = 6027,
    TB_SPV_OP_RAY_QUERY_OBJECT_RAY_ORIGIN = 6028,
    TB_SPV_OP_RAY_QUERY_WORLD_RAY_DIRECTION = 6029,
    TB_SPV_OP_RAY_QUERY_WORLD_RAY_ORIGIN = 6030,
    TB_SPV_OP_RAY_QUERY_OBJECT_TO_WORLD = 6031,
    TB_SPV_OP_RAY_QUERY_WORLD_TO_OBJECT = 6032
} tb_spirv_op;

/* Decorations. */
typedef enum tb_spirv_decoration
{
    TB_SPV_DECORATION_BLOCK = 2,
    TB_SPV_DECORATION_ROW_MAJOR = 4,
    TB_SPV_DECORATION_COL_MAJOR = 5,
    TB_SPV_DECORATION_ARRAY_STRIDE = 6,
    TB_SPV_DECORATION_MATRIX_STRIDE = 7,
    TB_SPV_DECORATION_BUILT_IN = 11,
    TB_SPV_DECORATION_NO_PERSPECTIVE = 13,
    TB_SPV_DECORATION_FLAT = 14,
    TB_SPV_DECORATION_CENTROID = 16,
    TB_SPV_DECORATION_SAMPLE = 17,
    TB_SPV_DECORATION_NON_WRITABLE = 24,
    TB_SPV_DECORATION_LOCATION = 30,
    TB_SPV_DECORATION_BINDING = 33,
    TB_SPV_DECORATION_DESCRIPTOR_SET = 34,
    TB_SPV_DECORATION_OFFSET = 35,
    TB_SPV_DECORATION_NON_UNIFORM = 5300
} tb_spirv_decoration;

/* Built-in variables. */
typedef enum tb_spirv_builtin
{
    TB_SPV_BUILTIN_POSITION = 0,
    TB_SPV_BUILTIN_FRAG_COORD = 15,
    TB_SPV_BUILTIN_FRONT_FACING = 17,
    TB_SPV_BUILTIN_FRAG_DEPTH = 22,
    TB_SPV_BUILTIN_WORKGROUP_ID = 26,
    TB_SPV_BUILTIN_LOCAL_INVOCATION_ID = 27,
    TB_SPV_BUILTIN_GLOBAL_INVOCATION_ID = 28,
    TB_SPV_BUILTIN_LOCAL_INVOCATION_INDEX = 29,
    TB_SPV_BUILTIN_VERTEX_INDEX = 42,
    TB_SPV_BUILTIN_INSTANCE_INDEX = 43,
    TB_SPV_BUILTIN_BASE_INSTANCE = 4425
} tb_spirv_builtin;

/* Storage classes. */
typedef enum tb_spirv_storage
{
    TB_SPV_STORAGE_UNIFORM_CONSTANT = 0,
    TB_SPV_STORAGE_INPUT = 1,
    TB_SPV_STORAGE_UNIFORM = 2,
    TB_SPV_STORAGE_OUTPUT = 3,
    TB_SPV_STORAGE_WORKGROUP = 4,
    TB_SPV_STORAGE_PRIVATE = 6,
    TB_SPV_STORAGE_FUNCTION = 7,
    TB_SPV_STORAGE_PUSH_CONSTANT = 9,
    TB_SPV_STORAGE_STORAGE_BUFFER = 12
} tb_spirv_storage;

/* Execution models and modes. */
typedef enum tb_spirv_execution
{
    TB_SPV_EXECUTION_VERTEX = 0,
    TB_SPV_EXECUTION_FRAGMENT = 4,
    TB_SPV_EXECUTION_GL_COMPUTE = 5,
    TB_SPV_MODE_ORIGIN_UPPER_LEFT = 7,
    TB_SPV_MODE_DEPTH_REPLACING = 12,
    TB_SPV_MODE_LOCAL_SIZE = 17
} tb_spirv_execution;

/* Capabilities. */
typedef enum tb_spirv_capability
{
    TB_SPV_CAPABILITY_SHADER = 1,
    TB_SPV_CAPABILITY_SAMPLED_IMAGE_ARRAY_DYNAMIC_INDEXING = 29,
    TB_SPV_CAPABILITY_STORAGE_BUFFER_ARRAY_DYNAMIC_INDEXING = 30,
    TB_SPV_CAPABILITY_STORAGE_IMAGE_ARRAY_DYNAMIC_INDEXING = 31,
    TB_SPV_CAPABILITY_DERIVATIVE_CONTROL = 51,
    TB_SPV_CAPABILITY_STORAGE_IMAGE_READ_WITHOUT_FORMAT = 55,
    TB_SPV_CAPABILITY_STORAGE_IMAGE_WRITE_WITHOUT_FORMAT = 56,
    TB_SPV_CAPABILITY_DRAW_PARAMETERS = 4427,
    TB_SPV_CAPABILITY_RAY_QUERY = 4472,
    TB_SPV_CAPABILITY_SHADER_NON_UNIFORM = 5301,
    TB_SPV_CAPABILITY_RUNTIME_DESCRIPTOR_ARRAY = 5302,
    TB_SPV_CAPABILITY_SAMPLED_IMAGE_ARRAY_NON_UNIFORM_INDEXING = 5307,
    TB_SPV_CAPABILITY_STORAGE_BUFFER_ARRAY_NON_UNIFORM_INDEXING = 5308,
    TB_SPV_CAPABILITY_STORAGE_IMAGE_ARRAY_NON_UNIFORM_INDEXING = 5309,
    TB_SPV_CAPABILITY_DEMOTE_TO_HELPER_INVOCATION = 5379
} tb_spirv_capability;

/* Write the SPIR-V module of one extracted vertex, pixel or compute entry
 * point. On success `*code` holds `*size` bytes, a multiple of 4, aligned to
 * 4, in `arena`, and the result is true. On failure `*reason` says what the
 * form uses that Vulkan output does not write, and `*location` where in the
 * sources it was written. */
bool tb_shader_write_spirv(const tb_shader_form *form, const tb_shader_reflection *reflection,
                           tb_arena *arena, const void **code, size_t *size,
                           tb_shader_location *location, const char **reason);

#endif
