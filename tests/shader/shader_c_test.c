/* What the compiler writes as C for the software renderer, and what it refuses,
 * each with a reason and a place. What the C does is tests/rhi/software's. */
#include "badger/arena.h"
#include "badger/shader.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/text.h"

static tb_shader_result compile_c(const char *text, const char *entry, tb_shader_stage stage,
                                  tb_arena *arena, tb_shader_compiled *compiled)
{
    const tb_shader_file file = {"/Game/Test.hlsl", text, tb_str_length(text)};
    const tb_shader_compile_request request = {
        .source = {.path = file.path, .files = &file, .file_count = 1},
        .entry_point = entry,
        .stage = stage,
        .target = TB_SHADER_TARGET_C};

    return tb_shader_compile(&request, arena, compiled);
}

static bool has(const tb_shader_compiled *compiled, const char *pattern)
{
    return tb_text_find(tb_text_make((const char *)compiled->code, compiled->code_size), 0,
                        TB_TEXT_END, tb_text_from_cstr(pattern)) != TB_TEXT_NOT_FOUND;
}

TB_TEST(shader_c, a_value_the_same_for_every_pixel_is_made_once)
{
    const char text[] = "struct Data { float Scale; };\n"
                        "ConstantBuffer<Data> Draw : register(b0);\n"
                        "float4 Pixel(float4 at : SV_Position) : SV_Target\n"
                        "{ return at * sqrt(Draw.Scale); }\n";
    tb_arena *const arena = tb_arena_create(0);
    tb_shader_compiled compiled = TB_ZERO;

    TB_TEST_REQUIRE_UINT(compile_c(text, "Pixel", TB_SHADER_STAGE_PIXEL, arena, &compiled), ==,
                         TB_SHADER_OK);
    const tb_text code = tb_text_make((const char *)compiled.code, compiled.code_size);
    const size_t root = tb_text_find(code, 0, TB_TEXT_END, TB_TEXT("tb_lanes_sqrt_f"));
    const size_t loop = tb_text_find(code, 0, TB_TEXT_END, TB_TEXT("for (size_t at"));
    TB_TEST_REQUIRE_UINT(root, !=, TB_TEXT_NOT_FOUND);
    TB_TEST_EXPECT_UINT(root, <, loop);
    TB_TEST_EXPECT(has(&compiled, "{\"SV_Position\", 4, false}"));
    TB_TEST_EXPECT_UINT(compiled.reflection.input_count, ==, 1u);
    tb_arena_destroy(arena);
}

/* A shader the software renderer cannot have, and part of the reason. */
typedef struct refusal
{
    const char *text;
    tb_shader_stage stage;
    const char *reason;
} refusal;

TB_TEST(shader_c, what_it_cannot_write_is_refused_with_a_reason)
{
    static const refusal refusals[] = {
        {"[numthreads(1, 1, 1)] void Main() {}", TB_SHADER_STAGE_COMPUTE, "vertex and pixel"},
        {"float4 Main(nointerpolation uint kind : KIND) : SV_Target\n"
         "{ switch (kind) { case 1: return 1; default: break; } return 0; }",
         TB_SHADER_STAGE_PIXEL, "switch"},
        {"float4 Main(nointerpolation uint kind : KIND) : SV_Target\n"
         "{ Texture2D<float4> image = ResourceDescriptorHeap[NonUniformResourceIndex(kind)];\n"
         "return image.Load(int3(0, 0, 0)); }",
         TB_SHADER_STAGE_PIXEL, "a draw's constants"},
        {"float4 Main(float4 at : SV_Position) : SV_Target { return determinant(float2x2(at)); }",
         TB_SHADER_STAGE_PIXEL, "determinant"}};

    for (size_t index = 0; index < sizeof(refusals) / sizeof(refusals[0]); index++)
    {
        tb_arena *const arena = tb_arena_create(0);
        tb_shader_compiled compiled = TB_ZERO;
        TB_TEST_CONTEXT("%s", refusals[index].text);
        TB_TEST_REQUIRE_UINT(
            compile_c(refusals[index].text, "Main", refusals[index].stage, arena, &compiled), ==,
            TB_SHADER_FAILED);
        TB_TEST_REQUIRE_UINT(compiled.diagnostic_count, ==, 1u);
        TB_TEST_EXPECT_POINTER(compiled.code, ==, NULL);
        TB_TEST_EXPECT_STRING(compiled.diagnostics[0].path, ==, "/Game/Test.hlsl");
        TB_TEST_EXPECT_UINT(compiled.diagnostics[0].line, >, 0u);
        TB_TEST_EXPECT_UINT(tb_text_find(tb_text_from_cstr(compiled.diagnostics[0].message), 0,
                                         TB_TEXT_END, tb_text_from_cstr(refusals[index].reason)),
                            !=, TB_TEXT_NOT_FOUND);
        tb_arena_destroy(arena);
    }
}
