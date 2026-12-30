/* A renderer with neither a shader library nor a shader compiler cannot be
 * made. A program outside the engine's tree meets this first, on D3D12 on a
 * machine with no DXC: its error must name the file that was looked for and
 * say how a program gets it, and say so before the compiler's own reason,
 * which an error's capacity may cut. */
#include "render/renderer_internal.h"

#include "badger/rhi.h"
#include "badger/str.h"

#include "badger/test.h"

static bool mentions(const char *sentence, const char *words)
{
    return tb_str_find(sentence, 0, TB_STR_END, words) != TB_STR_NOT_FOUND;
}

TB_TEST(render_missing_shaders, the_error_names_the_file_and_what_to_do)
{
    char message[TB_RHI_MESSAGE_CAPACITY] = {0};

    (void)tb_renderer_describe_missing_shaders(message, sizeof(message), "Shaders/d3d12.tbsl", true,
                                               "dxcompiler.dll was not found");
    TB_TEST_EXPECT(mentions(message, "Shaders/d3d12.tbsl is not in the shader files given"));
    TB_TEST_EXPECT(mentions(message, "badger_target_shaders()"));
    TB_TEST_EXPECT(mentions(message, "docs/consuming.md"));
    TB_TEST_EXPECT(mentions(message, "dxcompiler.dll was not found"));
}

/* A program that gave the renderer nowhere to look is told that, and not
 * that a file is missing from a place it never named. */
TB_TEST(render_missing_shaders, a_renderer_given_no_shader_files_is_told_so)
{
    char message[TB_RHI_MESSAGE_CAPACITY] = {0};

    (void)tb_renderer_describe_missing_shaders(message, sizeof(message), "Shaders/d3d12.tbsl",
                                               false, "dxcompiler.dll was not found");
    TB_TEST_EXPECT(mentions(message, "no shader files were given to find Shaders/d3d12.tbsl in"));
    TB_TEST_EXPECT(mentions(message, "tb_renderer_options::shader_vfs"));
    TB_TEST_EXPECT(mentions(message, "badger_target_shaders()"));
}

/* The compiler's reason may be as long as an error itself. What to do comes
 * first, so it is what survives. */
TB_TEST(render_missing_shaders, a_long_compiler_reason_does_not_cut_what_to_do)
{
    char message[TB_RHI_MESSAGE_CAPACITY] = {0};
    char reason[TB_RHI_MESSAGE_CAPACITY * 2] = {0};

    for (size_t index = 0; index + 1 < sizeof(reason); index++)
    {
        reason[index] = 'x';
    }
    const size_t whole = tb_renderer_describe_missing_shaders(message, sizeof(message),
                                                              "Shaders/d3d12.tbsl", true, reason);
    TB_TEST_EXPECT_UINT(whole, >=, sizeof(message));
    TB_TEST_EXPECT_UINT(tb_str_length(message), ==, sizeof(message) - 1);
    TB_TEST_EXPECT(mentions(message, "Shaders/d3d12.tbsl"));
    TB_TEST_EXPECT(mentions(message, "badger_target_shaders()"));
    TB_TEST_EXPECT(mentions(message, "there is no shader compiler: x"));
}
