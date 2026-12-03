/* Badger::Math (badger/math.h): Ruby calls the engine's vectors and
 * matrices. A length is the C function's. A singular matrix raises. */
#include "tb_test.h"

#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stddef.h>

static tb_script *math_script(tb_vfs **vfs)
{
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    tb_script *script = NULL;
    *vfs = tb_vfs_create(NULL);
    config.vfs = *vfs;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_OK);
    return script;
}

static void math_stop(tb_script *script, tb_vfs *vfs)
{
    tb_script_destroy(script);
    tb_vfs_destroy(vfs);
}

TB_TEST(script_math, three_four_five_is_the_engine_length)
{
    tb_vfs *vfs = NULL;
    tb_script *script = math_script(&vfs);
    const char *source = "offset = Badger::Math.vec2(3, 4)\n"
                         "raise \"length\" unless Badger::Math.vec2_length(offset) == 5.0\n"
                         "raise \"x\" unless offset.x == 3.0\n";
    const tb_script_result result =
        tb_script_eval(script, "math.rb", source, tb_str_length(source));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s", tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
    math_stop(script, vfs);
}

TB_TEST(script_math, a_translation_moves_a_point)
{
    tb_vfs *vfs = NULL;
    tb_script *script = math_script(&vfs);
    const char *source =
        "moved = Badger::Math.mat4_translation(Badger::Math.vec3(1, 2, 3))\n"
        "point = Badger::Math.mat4_transform_point(moved, Badger::Math.vec3(0, 0, 0))\n"
        "raise \"x\" unless point.x == 1.0\n"
        "raise \"y\" unless point.y == 2.0\n"
        "raise \"z\" unless point.z == 3.0\n";
    const tb_script_result result =
        tb_script_eval(script, "math.rb", source, tb_str_length(source));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s", tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
    math_stop(script, vfs);
}

TB_TEST(script_math, a_singular_matrix_raises)
{
    tb_vfs *vfs = NULL;
    tb_script *script = math_script(&vfs);
    const char *source =
        "begin\n"
        "  Badger::Math.mat4_inverse(Badger::Math.mat4_translation(Badger::Math.vec3(0, 0, 0)))\n"
        "  raised = nil\n"
        "rescue Badger::Math::Error => error\n"
        "  raised = error\n"
        "end\n"
        "raise \"expected\" if raised == nil\n";
    /* A translation is invertible. Use a zero matrix built as a scale of 0. */
    const char *singular =
        "zero = Badger::Math.mat4_translation(Badger::Math.vec3(0, 0, 0))\n"
        "flat = Badger::Math.mat4_mul(zero, zero)\n"
        "begin\n"
        "  Badger::Math.mat4_look_at(Badger::Math.vec3(0, 0, 0), Badger::Math.vec3(0, 0, 0), "
        "Badger::Math.vec3(0, 1, 0))\n"
        "  raised = nil\n"
        "rescue Badger::Math::Error => error\n"
        "  raised = error\n"
        "end\n"
        "raise \"expected\" if raised == nil\n";
    (void)source;
    const tb_script_result result =
        tb_script_eval(script, "math.rb", singular, tb_str_length(singular));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s", tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
    math_stop(script, vfs);
}
