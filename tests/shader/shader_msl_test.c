#include "badger/arena.h"
#include "badger/shader.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/text.h"
#include "test_data.h"

#include <string.h>

extern const tb_test_file tb_rhi_hlsl_files[];
extern const size_t tb_rhi_hlsl_files_count;

static tb_shader_result compile_stage(const tb_shader_file *file, const char *entry,
                                      tb_shader_stage stage, tb_arena *arena,
                                      tb_shader_compiled *compiled)
{
    const tb_shader_compile_request request = {
        .source = {.path = file->path, .files = file, .file_count = 1},
        .entry_point = entry,
        .stage = stage,
        .target = TB_SHADER_TARGET_MSL};
    return tb_shader_compile(&request, arena, compiled);
}

TB_TEST(shader_msl, triangle_uses_vertex_id_and_draw_constants)
{
    const char *const entries[] = {"MainVS", "MainPS"};
    const tb_shader_stage stages[] = {TB_SHADER_STAGE_VERTEX, TB_SHADER_STAGE_PIXEL};
    const char *const attributes[] = {"[[vertex_id]]", "[[buffer(0)]]"};
    tb_shader_file source = {.path = "/Engine/Private/triangle.hlsl"};
    for (size_t index = 0; index < tb_rhi_hlsl_files_count; index++)
    {
        if (tb_str_equal(tb_rhi_hlsl_files[index].name, "triangle.hlsl"))
        {
            source.text = (const char *)tb_rhi_hlsl_files[index].bytes;
            source.length = tb_rhi_hlsl_files[index].length;
            break;
        }
    }
    TB_TEST_REQUIRE_POINTER(source.text, !=, NULL);
    tb_arena *const arena = tb_arena_create(0);
    for (size_t index = 0; index < 2; index++)
    {
        tb_shader_compiled compiled = TB_ZERO;
        TB_TEST_REQUIRE_UINT(
            compile_stage(&source, entries[index], stages[index], arena, &compiled), ==,
            TB_SHADER_OK);
        char *const text = (char *)tb_arena_calloc(arena, compiled.code_size + 1, 1, 1);
        memcpy(text, compiled.code, compiled.code_size);
        TB_TEST_EXPECT_UINT(tb_str_find(text, 0, compiled.code_size, attributes[index]), !=,
                            TB_TEXT_NOT_FOUND);
    }
    tb_arena_destroy(arena);
}

TB_TEST(shader_msl, unsupported_stage_reports_the_source_location)
{
    const char text[] = "float4 Pixel() : SV_Target { return 1; }";
    const tb_shader_file file = {"/Engine/Private/Compute.hlsl", text, sizeof(text) - 1};
    tb_arena *const arena = tb_arena_create(0);
    tb_shader_compiled compiled = TB_ZERO;
    TB_TEST_REQUIRE_UINT(compile_stage(&file, "Pixel", TB_SHADER_STAGE_GEOMETRY, arena, &compiled),
                         ==, TB_SHADER_FAILED);
    TB_TEST_REQUIRE_UINT(compiled.diagnostic_count, >, 0);
    TB_TEST_EXPECT_STRING(compiled.diagnostics[0].path, ==, file.path);
    TB_TEST_EXPECT_UINT(compiled.diagnostics[0].line, ==, 1);
    TB_TEST_EXPECT_POINTER(compiled.code, ==, NULL);
    tb_arena_destroy(arena);
}

/* Where some text is in the code, which ends without a NUL. */
static size_t find_code(const tb_shader_compiled *compiled, const char *pattern)
{
    return tb_text_find(tb_text_make((const char *)compiled->code, compiled->code_size), 0,
                        TB_TEXT_END, tb_text_from_cstr(pattern));
}

/* A two-sided material asks which face a pixel is of: each language has its
 * own name for it, beside the interpolated inputs, which still say what of
 * the vertex shader's they are. */
TB_TEST(shader_msl, a_pixel_shader_learns_which_face_it_is_of)
{
    static const char text[] =
        "struct In { float4 Position : SV_Position; float2 UV : TEXCOORD0; };\n"
        "float4 MainPS(In input, bool front : SV_IsFrontFace) : SV_Target\n"
        "{ return front ? float4(input.UV, 0, 1) : float4(0, 0, 0, 1); }\n";
    static const struct
    {
        tb_shader_target target;
        const char *name;
    } cases[] = {{TB_SHADER_TARGET_MSL, "[[front_facing]]"},
                 {TB_SHADER_TARGET_MSL, "[[position]]"},
                 {TB_SHADER_TARGET_MSL, "[[user(tb_TEXCOORD0)]]"},
                 {TB_SHADER_TARGET_GLSL, "gl_FrontFacing"}};
    const tb_shader_file file = {"/Engine/Private/Face.hlsl", text, sizeof(text) - 1};

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        tb_arena *const arena = tb_arena_create(0);
        tb_shader_compiled compiled = TB_ZERO;
        const tb_shader_compile_request request = {
            .source = {.path = file.path, .files = &file, .file_count = 1},
            .entry_point = "MainPS",
            .stage = TB_SHADER_STAGE_PIXEL,
            .target = cases[index].target};
        TB_TEST_CONTEXT("%s", cases[index].name);
        TB_TEST_REQUIRE_UINT(tb_shader_compile(&request, arena, &compiled), ==, TB_SHADER_OK);
        TB_TEST_EXPECT_UINT(find_code(&compiled, cases[index].name), !=, TB_TEXT_NOT_FOUND);
        tb_arena_destroy(arena);
    }
}

/* A mesh drawn many times in one call asks which of them a vertex is of, beside what the
 * vertex buffer gives. */
TB_TEST(shader_msl, a_vertex_shader_learns_its_instance_beside_its_vertex)
{
    static const char text[] =
        "struct In { float3 Position : POSITION; float2 UV : TEXCOORD0; };\n"
        "struct Out { float4 Position : SV_Position; float2 UV : TEXCOORD0; };\n"
        "Out MainVS(In input, uint instance : SV_InstanceID)\n"
        "{\n"
        "    Out output;\n"
        "    output.Position = float4(input.Position, 1) + float4(float(instance), 0, 0, 0);\n"
        "    output.UV = input.UV;\n"
        "    return output;\n"
        "}\n";
    static const char *const names[] = {"[[stage_in]]", "[[attribute(0)]]", "[[attribute(1)]]",
                                        "[[instance_id]]"};
    const tb_shader_file file = {"/Engine/Private/Many.hlsl", text, sizeof(text) - 1};
    const tb_shader_compile_request request = {
        .source = {.path = file.path, .files = &file, .file_count = 1},
        .entry_point = "MainVS",
        .stage = TB_SHADER_STAGE_VERTEX,
        .target = TB_SHADER_TARGET_MSL};
    tb_arena *const arena = tb_arena_create(0);
    tb_shader_compiled compiled = TB_ZERO;

    TB_TEST_REQUIRE_UINT(tb_shader_compile(&request, arena, &compiled), ==, TB_SHADER_OK);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        TB_TEST_CONTEXT("%s", names[index]);
        TB_TEST_EXPECT_UINT(find_code(&compiled, names[index]), !=, TB_TEXT_NOT_FOUND);
    }
    tb_arena_destroy(arena);
}

/* A bias is added to the level a sampler would take, and is not a level. */
TB_TEST(shader_msl, a_biased_sample_is_not_one_of_a_level)
{
    static const char text[] =
        "struct Constants { uint Map; uint Filter; float Bias; };\n"
        "ConstantBuffer<Constants> Draw : register(b0);\n"
        "struct In { float4 Position : SV_Position; float2 UV : TEXCOORD0; };\n"
        "float4 MainPS(In input) : SV_Target\n"
        "{\n"
        "    Texture2D<float4> map = ResourceDescriptorHeap[Draw.Map];\n"
        "    SamplerState filter = SamplerDescriptorHeap[Draw.Filter];\n"
        "    return map.SampleBias(filter, input.UV, Draw.Bias);\n"
        "}\n";
    static const struct
    {
        tb_shader_target target;
        const char *wanted;
        const char *unwanted;
    } cases[] = {{TB_SHADER_TARGET_MSL, ",bias(", "level("},
                 {TB_SHADER_TARGET_GLSL, "texture(", "textureLod("}};
    const tb_shader_file file = {"/Engine/Private/Bias.hlsl", text, sizeof(text) - 1};

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        tb_arena *const arena = tb_arena_create(0);
        tb_shader_compiled compiled = TB_ZERO;
        const tb_shader_compile_request request = {
            .source = {.path = file.path, .files = &file, .file_count = 1},
            .entry_point = "MainPS",
            .stage = TB_SHADER_STAGE_PIXEL,
            .target = cases[index].target};
        TB_TEST_CONTEXT("%s", cases[index].wanted);
        TB_TEST_REQUIRE_UINT(tb_shader_compile(&request, arena, &compiled), ==, TB_SHADER_OK);
        TB_TEST_EXPECT_UINT(find_code(&compiled, cases[index].wanted), !=, TB_TEXT_NOT_FOUND);
        TB_TEST_EXPECT_UINT(find_code(&compiled, cases[index].unwanted), ==, TB_TEXT_NOT_FOUND);
        tb_arena_destroy(arena);
    }
}

/* Steps of the coordinates choose a level where the pixels' own would be wrong. */
TB_TEST(shader_msl, a_sample_takes_steps_in_place_of_the_pixels_own)
{
    static const char text[] =
        "struct Constants { uint Map; uint Filter; uint Sky; };\n"
        "ConstantBuffer<Constants> Draw : register(b0);\n"
        "struct In { float4 Position : SV_Position; float2 UV : TEXCOORD0; float3 Way : TEXCOORD1; "
        "};\n"
        "float4 MainPS(In input) : SV_Target\n"
        "{\n"
        "    Texture2D<float4> map = ResourceDescriptorHeap[Draw.Map];\n"
        "    SamplerState filter = SamplerDescriptorHeap[Draw.Filter];\n"
        "    return map.SampleGrad(filter, input.UV, float2(0.5, 0), float2(0, 0.25));\n"
        "}\n"
        "float4 CubePS(In input) : SV_Target\n"
        "{\n"
        "    TextureCube<float4> sky = ResourceDescriptorHeap[Draw.Sky];\n"
        "    SamplerState filter = SamplerDescriptorHeap[Draw.Filter];\n"
        "    return sky.SampleGrad(filter, input.Way, float3(0.5, 0, 0), float3(0, 0.25, 0));\n"
        "}\n";
    static const struct
    {
        const char *entry;
        tb_shader_target target;
        const char *wanted;
    } cases[] = {{"MainPS", TB_SHADER_TARGET_MSL, "gradient2d("},
                 {"MainPS", TB_SHADER_TARGET_GLSL, "textureGrad("},
                 {"CubePS", TB_SHADER_TARGET_MSL, "gradientcube("},
                 {"CubePS", TB_SHADER_TARGET_GLSL, "textureGrad("}};
    const tb_shader_file file = {"/Engine/Private/Grad.hlsl", text, sizeof(text) - 1};

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        tb_arena *const arena = tb_arena_create(0);
        tb_shader_compiled compiled = TB_ZERO;
        const tb_shader_compile_request request = {
            .source = {.path = file.path, .files = &file, .file_count = 1},
            .entry_point = cases[index].entry,
            .stage = TB_SHADER_STAGE_PIXEL,
            .target = cases[index].target};
        TB_TEST_CONTEXT("%s, %s", cases[index].entry, cases[index].wanted);
        TB_TEST_REQUIRE_UINT(tb_shader_compile(&request, arena, &compiled), ==, TB_SHADER_OK);
        TB_TEST_EXPECT_UINT(find_code(&compiled, cases[index].wanted), !=, TB_TEXT_NOT_FOUND);
        tb_arena_destroy(arena);
    }
}

/* HLSL's index of a matrix is a row, and a matrix is made of its rows; the
 * native languages' are columns. */
TB_TEST(shader_msl, an_index_of_a_matrix_is_its_row)
{
    static const char text[] =
        "struct Constants { float4x4 Model; uint Row; };\n"
        "ConstantBuffer<Constants> Draw : register(b1);\n"
        "struct In { float4 Position : SV_Position; };\n"
        "float4 RowPS(In input) : SV_Target\n"
        "{ return Draw.Model[2] + Draw.Model[Draw.Row]; }\n"
        "float4 MadePS(In input) : SV_Target\n"
        "{ const float4x4 made = float4x4(input.Position, float4(1, 2, 3, 4),\n"
        "      float4(5, 6, 7, 8), float4(0, 0, 0, 1)); return mul(made, input.Position); }\n"
        "float4 WrittenPS(In input) : SV_Target\n"
        "{ float4x4 made = Draw.Model; made[1] = input.Position;\n"
        "  return mul(made, input.Position); }\n";
    static const struct
    {
        const char *entry;
        tb_shader_target target;
        const char *holds; /* NULL when it is refused */
    } cases[] = {{"RowPS", TB_SHADER_TARGET_GLSL, "[3][2])"},
                 {"RowPS", TB_SHADER_TARGET_MSL, "[3][2])"},
                 {"MadePS", TB_SHADER_TARGET_GLSL, "transpose(mat4("},
                 {"MadePS", TB_SHADER_TARGET_MSL, "transpose(float4x4("},
                 {"WrittenPS", TB_SHADER_TARGET_GLSL, NULL},
                 {"WrittenPS", TB_SHADER_TARGET_MSL, NULL}};
    const tb_shader_file file = {"/Engine/Private/Rows.hlsl", text, sizeof(text) - 1};

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        tb_arena *const arena = tb_arena_create(0);
        tb_shader_compiled compiled = TB_ZERO;
        const tb_shader_compile_request request = {
            .source = {.path = file.path, .files = &file, .file_count = 1},
            .entry_point = cases[index].entry,
            .stage = TB_SHADER_STAGE_PIXEL,
            .target = cases[index].target};
        const tb_shader_result result = tb_shader_compile(&request, arena, &compiled);
        TB_TEST_CONTEXT("case %zu", index);
        TB_TEST_EXPECT_UINT(result, ==,
                            cases[index].holds != NULL ? TB_SHADER_OK : TB_SHADER_FAILED);
        if (result == TB_SHADER_OK && cases[index].holds != NULL)
        {
            TB_TEST_EXPECT_UINT(find_code(&compiled, cases[index].holds), !=, TB_TEXT_NOT_FOUND);
        }
        tb_arena_destroy(arena);
    }
}

/* A pixel shader of depth alone gives nothing: it cuts out what a texture's
 * alpha does, as a shadow map's does, and is written without an output. */
TB_TEST(shader_msl, a_pixel_shader_may_only_discard)
{
    static const char text[] =
        "struct In { float4 Position : SV_Position; float2 UV : TEXCOORD0; };\n"
        "void MainPS(In input) { if (input.UV.x < 0.5) { discard; } }\n";
    static const struct
    {
        tb_shader_target target;
        const char *holds;
    } cases[] = {{TB_SHADER_TARGET_MSL, "fragment void"},
                 {TB_SHADER_TARGET_MSL, "discard_fragment()"},
                 {TB_SHADER_TARGET_GLSL, "discard"},
                 {TB_SHADER_TARGET_SPIRV, NULL}};
    const tb_shader_file file = {"/Engine/Private/Cut.hlsl", text, sizeof(text) - 1};

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        tb_arena *const arena = tb_arena_create(0);
        tb_shader_compiled compiled = TB_ZERO;
        const tb_shader_compile_request request = {
            .source = {.path = file.path, .files = &file, .file_count = 1},
            .entry_point = "MainPS",
            .stage = TB_SHADER_STAGE_PIXEL,
            .target = cases[index].target};
        TB_TEST_CONTEXT("case %zu", index);
        TB_TEST_REQUIRE_UINT(tb_shader_compile(&request, arena, &compiled), ==, TB_SHADER_OK);
        TB_TEST_EXPECT_UINT(compiled.code_size, >, 0);
        if (cases[index].holds != NULL)
        {
            TB_TEST_EXPECT_UINT(find_code(&compiled, cases[index].holds), !=, TB_TEXT_NOT_FOUND);
        }
        tb_arena_destroy(arena);
    }
}

/* The lowest bit set, which a mask's bits are gone through by: of none set, HLSL
 * says all bits are, and each language is made to agree. */
TB_TEST(shader_msl, the_lowest_bit_of_none_is_all_of_them)
{
    static const char text[] =
        "struct In { float4 Position : SV_Position; };\n"
        "float4 MainPS(In input) : SV_Target\n"
        "{ const uint bits = (uint)input.Position.x; const uint low = firstbitlow(bits);\n"
        "  return float4(log2(input.Position.y), (float)low, 0, 1); }\n";
    static const struct
    {
        tb_shader_target target;
        const char *lowest;
    } cases[] = {{TB_SHADER_TARGET_MSL, "~0u"}, {TB_SHADER_TARGET_GLSL, "uint(findLSB("}};
    const tb_shader_file file = {"/Engine/Private/Bits.hlsl", text, sizeof(text) - 1};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        tb_arena *const arena = tb_arena_create(0);
        tb_shader_compiled compiled = TB_ZERO;
        const tb_shader_compile_request request = {
            .source = {.path = file.path, .files = &file, .file_count = 1},
            .entry_point = "MainPS",
            .stage = TB_SHADER_STAGE_PIXEL,
            .target = cases[index].target};
        TB_TEST_REQUIRE_UINT(tb_shader_compile(&request, arena, &compiled), ==, TB_SHADER_OK);
        TB_TEST_EXPECT_UINT(find_code(&compiled, cases[index].lowest), !=, TB_TEXT_NOT_FOUND);
        TB_TEST_EXPECT_UINT(find_code(&compiled, "log2("), !=, TB_TEXT_NOT_FOUND);
        tb_arena_destroy(arena);
    }
}

/* A byte buffer is read and written by one word and by several, and a function HLSL
 * names otherwise by the native language's name. */
TB_TEST(shader_msl, words_and_functions_have_their_native_forms)
{
    static const char text[] =
        "struct Indices { uint From; uint To; };\n"
        "ConstantBuffer<Indices> Push : register(b0);\n"
        "[numthreads(1, 1, 1)]\n"
        "void MainCS(uint3 thread : SV_DispatchThreadID)\n"
        "{\n"
        "    ByteAddressBuffer from = ResourceDescriptorHeap[Push.From];\n"
        "    RWByteAddressBuffer to = ResourceDescriptorHeap[Push.To];\n"
        "    to.Store2(0, from.Load2(0));\n"
        "    to.Store3(8, from.Load3(8));\n"
        "    to.Store4(20, asuint(frac(asfloat(from.Load4(20)))));\n"
        "}\n"
        "struct In { float4 Position : SV_Position; };\n"
        "float4 MainPS(In input) : SV_Target\n"
        "{\n"
        "    ByteAddressBuffer from = ResourceDescriptorHeap[Push.From];\n"
        "    return float4(from.Load4(4)) + frac(atan2(input.Position, input.Position.wzyx));\n"
        "}\n";
    static const struct
    {
        const char *entry;
        tb_shader_stage stage;
        tb_shader_target target;
        const char *holds[3];
    } cases[] = {{"MainCS",
                  TB_SHADER_STAGE_COMPUTE,
                  TB_SHADER_TARGET_MSL,
                  {"as_type<uint2>(uint2(", "as_type<float4>(", "fract("}},
                 {"MainPS",
                  TB_SHADER_STAGE_PIXEL,
                  TB_SHADER_TARGET_MSL,
                  {"as_type<uint4>(uint4(", "atan2(", "fract("}},
                 {"MainPS",
                  TB_SHADER_STAGE_PIXEL,
                  TB_SHADER_TARGET_GLSL,
                  {"uvec4(uvec4(", "atan(", "fract("}}};
    const tb_shader_file file = {"/Engine/Private/Words.hlsl", text, sizeof(text) - 1};

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        tb_arena *const arena = tb_arena_create(0);
        tb_shader_compiled compiled = TB_ZERO;
        const tb_shader_compile_request request = {
            .source = {.path = file.path, .files = &file, .file_count = 1},
            .entry_point = cases[index].entry,
            .stage = cases[index].stage,
            .target = cases[index].target};
        const tb_shader_result result = tb_shader_compile(&request, arena, &compiled);
        TB_TEST_CONTEXT("case %zu: %s", index,
                        compiled.diagnostic_count > 0 ? compiled.diagnostics[0].message : "");
        TB_TEST_REQUIRE_UINT(result, ==, TB_SHADER_OK);
        for (size_t part = 0; part < 3; part++)
        {
            TB_TEST_EXPECT_UINT(find_code(&compiled, cases[index].holds[part]), !=,
                                TB_TEXT_NOT_FOUND);
        }
        tb_arena_destroy(arena);
    }
}

/* A shader that traces reaches its scene through an argument buffer, which only the
 * second tier has, and says so to the first; what Metal's query does not answer is
 * refused by name, as every ray is in GLSL. */
TB_TEST(shader_msl, a_ray_query_is_metals_own)
{
    static const char text[] =
        "struct Constants { uint Scene; uint Buffer; };\n"
        "ConstantBuffer<Constants> Push : register(b0);\n"
        "uint Asked(float2 at)\n"
        "{\n"
        "    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[Push.Scene];\n"
        "    RayQuery<RAY_FLAG_CULL_BACK_FACING_TRIANGLES> query;\n"
        "    RayDesc ray;\n"
        "    ray.Origin = float3(at, 10.0);\n"
        "    ray.Direction = float3(0.0, 0.0, -1.0);\n"
        "    ray.TMin = 0.0;\n"
        "    ray.TMax = 100.0;\n"
        "    query.TraceRayInline(scene, RAY_FLAG_FORCE_OPAQUE, 0xFF, ray);\n"
        "    query.Proceed();\n"
        "#ifdef FLAGS\n"
        "    return query.RayFlags();\n"
        "#else\n"
        "    return query.CommittedStatus();\n"
        "#endif\n"
        "}\n"
        "struct In { float4 Position : SV_Position; };\n"
        "float4 MainPS(In input) : SV_Target\n"
        "{ return (float)Asked(input.Position.xy); }\n";
    const tb_shader_file file = {"/Engine/Private/Rays.hlsl", text, sizeof(text) - 1};
    const tb_shader_define flags = {.name = "FLAGS", .value = "1"};
    tb_arena *const arena = tb_arena_create(0);
    tb_shader_compiled compiled = TB_ZERO;
    tb_shader_compile_request request = {
        .source = {.path = file.path, .files = &file, .file_count = 1},
        .entry_point = "MainPS",
        .stage = TB_SHADER_STAGE_PIXEL,
        .target = TB_SHADER_TARGET_MSL};

    TB_TEST_REQUIRE_UINT(tb_shader_compile(&request, arena, &compiled), ==, TB_SHADER_OK);
    TB_TEST_EXPECT_UINT(find_code(&compiled, "// tb_dynamic"), !=, TB_TEXT_NOT_FOUND);
    TB_TEST_EXPECT_UINT(find_code(&compiled, "| 16u, 255u"), !=, TB_TEXT_NOT_FOUND);

    request.source.defines = &flags;
    request.source.define_count = 1;
    TB_TEST_EXPECT_UINT(tb_shader_compile(&request, arena, &compiled), ==, TB_SHADER_FAILED);
    TB_TEST_REQUIRE_UINT(compiled.diagnostic_count, >, 0);
    TB_TEST_EXPECT(tb_str_find(compiled.diagnostics[0].message, 0, TB_STR_END, "RayFlags") !=
                   TB_STR_NOT_FOUND);
    request.source.define_count = 0;
    request.target = TB_SHADER_TARGET_GLSL;
    TB_TEST_EXPECT_UINT(tb_shader_compile(&request, arena, &compiled), ==, TB_SHADER_FAILED);
    tb_arena_destroy(arena);
}
