/* The SPIR-V the shader compiler writes for Vulkan: every module it writes
 * keeps the structural rules spirv_check.h checks, and its stage variables,
 * blocks and heaps are where the Vulkan backend binds them. */
#include "badger/arena.h"
#include "badger/shader.h"
#include "badger/str.h"
#include "badger/test.h"
#include "spirv_check.h"
#include "test_data.h"

#include <string.h>

extern const tb_test_file tb_rhi_hlsl_files[];
extern const size_t tb_rhi_hlsl_files_count;
extern const tb_test_file tb_shader_reflection_files[];
extern const size_t tb_shader_reflection_files_count;

enum
{
    OP_EXECUTION_MODE = 16,
    OP_DECORATE = 71,
    OP_MEMBER_DECORATE = 72,
    OP_VECTOR_TIMES_MATRIX = 144,
    OP_DEMOTE = 5380,
    MODE_ORIGIN_UPPER_LEFT = 7,
    MODE_LOCAL_SIZE = 17,
    DECORATION_ROW_MAJOR = 4,
    DECORATION_FLAT = 14,
    CAPABILITY_RUNTIME_DESCRIPTOR_ARRAY = 5302,
    CAPABILITY_RAY_QUERY = 4472,
    CAPABILITY_DEMOTE = 5379
};

static tb_shader_file rhi_source(const char *name)
{
    tb_shader_file file = {.path = "/Engine/Private/test.hlsl"};
    for (size_t i = 0; i < tb_rhi_hlsl_files_count; i++)
    {
        if (tb_str_equal(tb_rhi_hlsl_files[i].name, name))
        {
            file.text = (const char *)tb_rhi_hlsl_files[i].bytes;
            file.length = tb_rhi_hlsl_files[i].length;
        }
    }
    return file;
}

static tb_shader_result compile(const tb_shader_file *file, const char *entry,
                                tb_shader_stage stage, tb_arena *arena,
                                tb_shader_compiled *compiled)
{
    const tb_shader_compile_request request = {
        .source = {.path = file->path, .files = file, .file_count = 1},
        .entry_point = entry,
        .stage = stage,
        .target = TB_SHADER_TARGET_SPIRV};
    return tb_shader_compile(&request, arena, compiled);
}

/* Compile, require success, and require the module to check. */
static tb_shader_compiled compile_checked(const tb_shader_file *file, const char *entry,
                                          tb_shader_stage stage, tb_arena *arena)
{
    tb_shader_compiled compiled = TB_ZERO;
    const tb_shader_result result = compile(file, entry, stage, arena, &compiled);
    if (result != TB_SHADER_OK && compiled.diagnostic_count > 0)
    {
        TB_TEST_CONTEXT("%s", compiled.diagnostics[0].message);
    }
    TB_TEST_REQUIRE_UINT(result, ==, TB_SHADER_OK);
    TB_TEST_REQUIRE_UINT(compiled.code_size % 4u, ==, 0);
    TB_TEST_REQUIRE_UINT(((uintptr_t)compiled.code) % 4u, ==, 0);
    char why[256] = {0};
    const bool checked = tb_spirv_check(compiled.code, compiled.code_size, why, sizeof(why));
    TB_TEST_CONTEXT("%s", why);
    TB_TEST_REQUIRE(checked);
    return compiled;
}

TB_TEST(shader_spirv, triangle_reads_push_constants_and_draws_from_the_vertex_index)
{
    const tb_shader_file file = rhi_source("triangle.hlsl");
    TB_TEST_REQUIRE_POINTER(file.text, !=, NULL);
    tb_arena *const arena = tb_arena_create(0);
    const tb_shader_compiled vertex =
        compile_checked(&file, "MainVS", TB_SHADER_STAGE_VERTEX, arena);
    const tb_shader_compiled pixel = compile_checked(&file, "MainPS", TB_SHADER_STAGE_PIXEL, arena);
    /* A pixel shader's origin is the top left, as D3D's is. */
    const uint32_t mode = MODE_ORIGIN_UPPER_LEFT;
    TB_TEST_EXPECT(
        !tb_spirv_has_instruction(vertex.code, vertex.code_size, OP_EXECUTION_MODE, NULL, 0));
    const uint32_t *const words = (const uint32_t *)pixel.code;
    bool upper_left = false;
    for (size_t at = 5; at < pixel.code_size / 4u; at += words[at] >> 16)
    {
        upper_left = upper_left || ((words[at] & 0xFFFFu) == OP_EXECUTION_MODE &&
                                    (words[at] >> 16) == 3 && words[at + 2] == mode);
    }
    TB_TEST_EXPECT(upper_left);
    tb_arena_destroy(arena);
}

TB_TEST(shader_spirv, vertex_attributes_and_varyings_are_named_by_semantic)
{
    const tb_shader_file file = rhi_source("vertex_color.hlsl");
    TB_TEST_REQUIRE_POINTER(file.text, !=, NULL);
    tb_arena *const arena = tb_arena_create(0);
    const tb_shader_compiled vertex =
        compile_checked(&file, "MainVS", TB_SHADER_STAGE_VERTEX, arena);
    const tb_shader_compiled pixel = compile_checked(&file, "MainPS", TB_SHADER_STAGE_PIXEL, arena);
    TB_TEST_EXPECT_UINT(tb_spirv_location_of(vertex.code, vertex.code_size, "in.var.POSITION"), ==,
                        0);
    TB_TEST_EXPECT_UINT(tb_spirv_location_of(vertex.code, vertex.code_size, "in.var.COLOR0"), ==,
                        1);
    TB_TEST_EXPECT_UINT(tb_spirv_location_of(vertex.code, vertex.code_size, "out.var.COLOR0"), ==,
                        0);
    TB_TEST_EXPECT_UINT(tb_spirv_location_of(pixel.code, pixel.code_size, "in.var.COLOR0"), ==, 0);
    TB_TEST_EXPECT_UINT(tb_spirv_location_of(pixel.code, pixel.code_size, "in.var.POSITION"), ==,
                        UINT32_MAX);
    tb_arena_destroy(arena);
}

/* Every method of a RayQuery writes a module that checks and says it traces, in a
 * stage other than compute too. */
TB_TEST(shader_spirv, ray_queries_answer_every_method)
{
    static const char text[] =
        "struct Constants { uint Scene; uint Buffer; };\n"
        "ConstantBuffer<Constants> Push : register(b0);\n"
        "float Asked(RayDesc ray)\n"
        "{\n"
        "    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[Push.Scene];\n"
        "    RayQuery<RAY_FLAG_CULL_BACK_FACING_TRIANGLES> q;\n"
        "    q.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, ray);\n"
        "    float sum = 0.0;\n"
        "    while (q.Proceed())\n"
        "    {\n"
        "        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)\n"
        "        {\n"
        "            sum += q.CandidateObjectToWorld3x4()[0][3] + "
        "q.CandidateObjectToWorld4x3()[3][0];\n"
        "            sum += q.CandidateWorldToObject3x4()[0][3] + "
        "q.CandidateWorldToObject4x3()[3][0];\n"
        "            sum += q.CandidateTriangleFrontFace() ? 1.0 : 0.0;\n"
        "            sum += q.CandidateTriangleBarycentrics().x + q.CandidateTriangleRayT();\n"
        "            sum += (float)(q.CandidateInstanceIndex() + q.CandidateInstanceID());\n"
        "            sum += (float)(q.CandidateGeometryIndex() + q.CandidatePrimitiveIndex());\n"
        "            sum += q.CandidateObjectRayOrigin().x + q.CandidateObjectRayDirection().x;\n"
        "            sum += (float)q.CandidateInstanceContributionToHitGroupIndex();\n"
        "            q.CommitNonOpaqueTriangleHit();\n"
        "        }\n"
        "        else if (q.CandidateProceduralPrimitiveNonOpaque())\n"
        "        {\n"
        "            q.CommitProceduralPrimitiveHit(1.0);\n"
        "        }\n"
        "        else\n"
        "        {\n"
        "            q.Abort();\n"
        "        }\n"
        "    }\n"
        "    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT)\n"
        "    {\n"
        "        sum += q.CommittedObjectToWorld3x4()[0][3] + "
        "q.CommittedObjectToWorld4x3()[3][0];\n"
        "        sum += q.CommittedWorldToObject3x4()[0][3] + "
        "q.CommittedWorldToObject4x3()[3][0];\n"
        "        sum += q.CommittedTriangleFrontFace() ? 1.0 : 0.0;\n"
        "        sum += q.CommittedTriangleBarycentrics().x + q.CommittedRayT();\n"
        "        sum += (float)(q.CommittedInstanceIndex() + q.CommittedInstanceID());\n"
        "        sum += (float)(q.CommittedGeometryIndex() + q.CommittedPrimitiveIndex());\n"
        "        sum += q.CommittedObjectRayOrigin().x + q.CommittedObjectRayDirection().x;\n"
        "        sum += (float)q.CommittedInstanceContributionToHitGroupIndex();\n"
        "    }\n"
        "    return sum + (float)q.RayFlags() + q.WorldRayOrigin().x + q.WorldRayDirection().x +\n"
        "           q.RayTMin();\n"
        "}\n"
        "RayDesc Down(float2 at)\n"
        "{\n"
        "    RayDesc ray;\n"
        "    ray.Origin = float3(at, 10.0);\n"
        "    ray.Direction = float3(0.0, 0.0, -1.0);\n"
        "    ray.TMin = 0.0;\n"
        "    ray.TMax = 100.0;\n"
        "    return ray;\n"
        "}\n"
        "[numthreads(8, 1, 1)]\n"
        "void MainCS(uint3 thread : SV_DispatchThreadID)\n"
        "{\n"
        "    RWByteAddressBuffer output = ResourceDescriptorHeap[Push.Buffer];\n"
        "    output.Store(thread.x * 4, asuint(Asked(Down(float2(thread.xy)))));\n"
        "}\n"
        "float4 MainPS(float4 at : SV_Position) : SV_Target\n"
        "{\n"
        "    return Asked(Down(at.xy)).xxxx;\n"
        "}\n";
    const tb_shader_file file = {"/Engine/Private/ray.hlsl", text, sizeof(text) - 1};
    tb_arena *const arena = tb_arena_create(0);
    const tb_shader_compiled compute =
        compile_checked(&file, "MainCS", TB_SHADER_STAGE_COMPUTE, arena);
    TB_TEST_EXPECT(tb_spirv_has_capability(compute.code, compute.code_size, CAPABILITY_RAY_QUERY));
    TB_TEST_EXPECT(tb_spirv_has_capability(compute.code, compute.code_size,
                                           CAPABILITY_RUNTIME_DESCRIPTOR_ARRAY));
    const tb_shader_compiled pixel = compile_checked(&file, "MainPS", TB_SHADER_STAGE_PIXEL, arena);
    TB_TEST_EXPECT(tb_spirv_has_capability(pixel.code, pixel.code_size, CAPABILITY_RAY_QUERY));
    tb_arena_destroy(arena);
}

/* Rays that skip a kind of primitive need what the backend does not ask a device
 * for, so a shader of them says so. */
TB_TEST(shader_spirv, ray_queries_that_skip_primitives_are_refused)
{
    static const char text[] =
        "[numthreads(1, 1, 1)]\n"
        "void MainCS(uint3 thread : SV_DispatchThreadID)\n"
        "{\n"
        "    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[thread.x];\n"
        "    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;\n"
        "    RayDesc ray = (RayDesc)0;\n"
        "    q.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, ray);\n"
        "}\n";
    const tb_shader_file file = {"/Engine/Private/ray.hlsl", text, sizeof(text) - 1};
    tb_arena *const arena = tb_arena_create(0);
    tb_shader_compiled compiled = TB_ZERO;
    TB_TEST_REQUIRE_UINT(compile(&file, "MainCS", TB_SHADER_STAGE_COMPUTE, arena, &compiled), ==,
                         TB_SHADER_FAILED);
    TB_TEST_REQUIRE_UINT(compiled.diagnostic_count, >, 0);
    TB_TEST_CONTEXT("%s", compiled.diagnostics[0].message);
    TB_TEST_EXPECT(tb_str_find(compiled.diagnostics[0].message, 0,
                               tb_str_length(compiled.diagnostics[0].message),
                               "skip a kind of primitive") != TB_STR_NOT_FOUND);
    tb_arena_destroy(arena);
}

TB_TEST(shader_spirv, heap_indices_reach_runtime_descriptor_arrays)
{
    const tb_shader_file file = rhi_source("textured.hlsl");
    tb_arena *const arena = tb_arena_create(0);
    const tb_shader_compiled pixel = compile_checked(&file, "MainPS", TB_SHADER_STAGE_PIXEL, arena);
    TB_TEST_EXPECT(
        tb_spirv_has_capability(pixel.code, pixel.code_size, CAPABILITY_RUNTIME_DESCRIPTOR_ARRAY));
    (void)compile_checked(&file, "MainVS", TB_SHADER_STAGE_VERTEX, arena);
    tb_arena_destroy(arena);
}

TB_TEST(shader_spirv, compute_runs_its_thread_group_and_writes_a_buffer)
{
    const tb_shader_file file = rhi_source("fill.hlsl");
    tb_arena *const arena = tb_arena_create(0);
    const tb_shader_compiled compute =
        compile_checked(&file, "MainCS", TB_SHADER_STAGE_COMPUTE, arena);
    const uint32_t *const words = (const uint32_t *)compute.code;
    bool local_size = false;
    for (size_t at = 5; at < compute.code_size / 4u; at += words[at] >> 16)
    {
        local_size =
            local_size || ((words[at] & 0xFFFFu) == OP_EXECUTION_MODE && (words[at] >> 16) == 6 &&
                           words[at + 2] == MODE_LOCAL_SIZE && words[at + 3] == 64 &&
                           words[at + 4] == 1 && words[at + 5] == 1);
    }
    TB_TEST_EXPECT(local_size);
    tb_arena_destroy(arena);
}

TB_TEST(shader_spirv, matrices_are_rows_of_hlsl_as_dxc_writes_them)
{
    const char text[] = "struct C { float4x4 Clip; };\n"
                        "ConstantBuffer<C> Draw : register(b1);\n"
                        "float4 Main(float3 p : POSITION) : SV_Position\n"
                        "{ return mul(Draw.Clip, float4(p, 1)); }\n";
    const tb_shader_file file = {"/Engine/Private/m.hlsl", text, sizeof(text) - 1};
    tb_arena *const arena = tb_arena_create(0);
    const tb_shader_compiled vertex = compile_checked(&file, "Main", TB_SHADER_STAGE_VERTEX, arena);
    TB_TEST_EXPECT(
        tb_spirv_has_instruction(vertex.code, vertex.code_size, OP_VECTOR_TIMES_MATRIX, NULL, 0));
    const uint32_t *const words = (const uint32_t *)vertex.code;
    bool row_major = false;
    for (size_t at = 5; at < vertex.code_size / 4u; at += words[at] >> 16)
    {
        row_major = row_major || ((words[at] & 0xFFFFu) == OP_MEMBER_DECORATE &&
                                  words[at + 3] == DECORATION_ROW_MAJOR);
    }
    TB_TEST_EXPECT(row_major);
    tb_arena_destroy(arena);
}

TB_TEST(shader_spirv, discard_demotes_and_integer_varyings_are_flat)
{
    const char text[] = "struct V { float4 P : SV_Position; uint F : TEXCOORD0; };\n"
                        "float4 Main(V v) : SV_Target\n"
                        "{\n"
                        "    for (uint i = 0; i < v.F; i++) { if (i == 3) { discard; } }\n"
                        "    switch (v.F) { case 1: return 1; case 2: case 3: return 2; "
                        "default: break; }\n"
                        "    return float4(v.P.xy, 0, 1);\n"
                        "}\n";
    const tb_shader_file file = {"/Engine/Private/d.hlsl", text, sizeof(text) - 1};
    tb_arena *const arena = tb_arena_create(0);
    const tb_shader_compiled pixel = compile_checked(&file, "Main", TB_SHADER_STAGE_PIXEL, arena);
    TB_TEST_EXPECT(tb_spirv_has_capability(pixel.code, pixel.code_size, CAPABILITY_DEMOTE));
    TB_TEST_EXPECT(tb_spirv_has_instruction(pixel.code, pixel.code_size, OP_DEMOTE, NULL, 0));
    TB_TEST_EXPECT_UINT(tb_spirv_location_of(pixel.code, pixel.code_size, "in.var.TEXCOORD0"), ==,
                        0);
    const uint32_t *const words = (const uint32_t *)pixel.code;
    bool flat = false;
    for (size_t at = 5; at < pixel.code_size / 4u; at += words[at] >> 16)
    {
        flat = flat || ((words[at] & 0xFFFFu) == OP_DECORATE && words[at + 2] == DECORATION_FLAT);
    }
    TB_TEST_EXPECT(flat);
    tb_arena_destroy(arena);
}

TB_TEST(shader_spirv, what_vulkan_output_lacks_is_reported_where_it_is_written)
{
    const char text[] = "Texture2D t : register(t0);\nSamplerState s : register(s0);\n"
                        "float4 Main(float2 uv : TEXCOORD0) : SV_Target\n"
                        "{ return t.Sample(s, uv); }\n";
    const tb_shader_file file = {"/Engine/Private/r.hlsl", text, sizeof(text) - 1};
    tb_arena *const arena = tb_arena_create(0);
    tb_shader_compiled compiled = TB_ZERO;
    TB_TEST_REQUIRE_UINT(compile(&file, "Main", TB_SHADER_STAGE_PIXEL, arena, &compiled), ==,
                         TB_SHADER_FAILED);
    TB_TEST_REQUIRE_UINT(compiled.diagnostic_count, >, 0);
    TB_TEST_EXPECT_STRING(compiled.diagnostics[0].path, ==, file.path);
    TB_TEST_EXPECT(tb_str_find(compiled.diagnostics[0].message, 0,
                               tb_str_length(compiled.diagnostics[0].message),
                               "descriptor heaps") != TB_STR_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(compiled.code, ==, NULL);
    compiled = TB_LITERAL(tb_shader_compiled) TB_ZERO;
    TB_TEST_REQUIRE_UINT(compile(&file, "Main", TB_SHADER_STAGE_GEOMETRY, arena, &compiled), ==,
                         TB_SHADER_FAILED);
    tb_arena_destroy(arena);
}

/* A shader of most of HLSL's intrinsics, operators, conversions and
 * control flow writes, for each of its stages, a module that checks. */
TB_TEST(shader_spirv, the_intrinsics_shader_writes_each_stage)
{
    const tb_shader_file file = rhi_source("intrinsics.hlsl");
    TB_TEST_REQUIRE_POINTER(file.text, !=, NULL);
    tb_arena *const arena = tb_arena_create(0);
    (void)compile_checked(&file, "MainVS", TB_SHADER_STAGE_VERTEX, arena);
    const tb_shader_compiled pixel = compile_checked(&file, "MainPS", TB_SHADER_STAGE_PIXEL, arena);
    (void)compile_checked(&file, "MainCS", TB_SHADER_STAGE_COMPUTE, arena);
    TB_TEST_EXPECT(tb_spirv_has_capability(pixel.code, pixel.code_size, CAPABILITY_DEMOTE));
    tb_arena_destroy(arena);
}

static bool read_first_line(const char *text, tb_shader_stage *stage, char *entry, size_t size)
{
    static const struct
    {
        const char *profile;
        tb_shader_stage stage;
    } profiles[] = {{"vs_", TB_SHADER_STAGE_VERTEX},
                    {"ps_", TB_SHADER_STAGE_PIXEL},
                    {"cs_", TB_SHADER_STAGE_COMPUTE}};
    const size_t end = tb_str_find(text, 0, tb_str_length(text), "\n");
    const size_t profile = tb_str_find(text, 0, end, "-T ");
    const size_t name = tb_str_find(text, 0, end, "-E ");
    if (profile == TB_STR_NOT_FOUND || name == TB_STR_NOT_FOUND)
    {
        return false;
    }
    bool known = false;
    for (size_t i = 0; i < sizeof(profiles) / sizeof(profiles[0]); i++)
    {
        if (memcmp(text + profile + 3, profiles[i].profile, 3) == 0)
        {
            *stage = profiles[i].stage;
            known = true;
        }
    }
    size_t length = 0;
    while (name + 3 + length < end && text[name + 3 + length] != ' ' &&
           text[name + 3 + length] != '\r' && length + 1 < size)
    {
        entry[length] = text[name + 3 + length];
        length++;
    }
    entry[length] = '\0';
    return known;
}

/* Each shader of the reflection corpus Vulkan output writes keeps the rules
 * of SPIR-V; each it does not write says why, where. */
TB_TEST(shader_spirv, the_reflection_corpus_writes_valid_modules_or_says_why_not)
{
    size_t written = 0;
    for (size_t index = 0; index < tb_shader_reflection_files_count; index++)
    {
        const tb_test_file *const shader = &tb_shader_reflection_files[index];
        if (!tb_str_ends_with(shader->name, ".hlsl"))
        {
            continue;
        }
        const char *const text = (const char *)shader->bytes;
        tb_shader_stage stage = TB_SHADER_STAGE_PIXEL;
        char entry[64] = {0};
        if (!read_first_line(text, &stage, entry, sizeof(entry)))
        {
            continue;
        }
        TB_TEST_CONTEXT("shader %s", shader->name);
        const tb_shader_file file = {"/Engine/Private/corpus.hlsl", text, shader->length};
        tb_arena *const arena = tb_arena_create(0);
        tb_shader_compiled compiled = TB_ZERO;
        const tb_shader_result result = compile(&file, entry, stage, arena, &compiled);
        if (result == TB_SHADER_OK)
        {
            char why[256] = {0};
            const bool checked =
                tb_spirv_check(compiled.code, compiled.code_size, why, sizeof(why));
            TB_TEST_CONTEXT("%s", why);
            TB_TEST_EXPECT(checked);
            written++;
        }
        else
        {
            TB_TEST_EXPECT_UINT(result, ==, TB_SHADER_FAILED);
            TB_TEST_EXPECT_UINT(compiled.diagnostic_count, >, 0);
        }
        tb_arena_destroy(arena);
    }
    TB_TEST_EXPECT_UINT(written, >, 0);
}

TB_TEST(shader_spirv, the_checker_refuses_broken_modules)
{
    const tb_shader_file file = rhi_source("triangle.hlsl");
    tb_arena *const arena = tb_arena_create(0);
    const tb_shader_compiled vertex =
        compile_checked(&file, "MainVS", TB_SHADER_STAGE_VERTEX, arena);
    uint32_t *const copy = (uint32_t *)tb_arena_alloc(arena, vertex.code_size, 4);
    char why[256] = {0};
    memcpy(copy, vertex.code, vertex.code_size);
    copy[0] = 0;
    TB_TEST_EXPECT(!tb_spirv_check(copy, vertex.code_size, why, sizeof(why)));
    memcpy(copy, vertex.code, vertex.code_size);
    copy[3] = 2; /* A bound below the ids the module defines. */
    TB_TEST_EXPECT(!tb_spirv_check(copy, vertex.code_size, why, sizeof(why)));
    /* Without its last word, the last function's end is gone. */
    memcpy(copy, vertex.code, vertex.code_size);
    TB_TEST_EXPECT(!tb_spirv_check(copy, vertex.code_size - 4u, why, sizeof(why)));
    TB_TEST_EXPECT(!tb_spirv_check(copy, 6, why, sizeof(why)));
    tb_arena_destroy(arena);
}
