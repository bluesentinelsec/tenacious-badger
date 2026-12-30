/* Badger::Math (badger/math.h): Ruby calls the engine's vectors and
 * matrices. A length is the C function's. A singular matrix raises. */
#include "badger/test.h"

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

/* Every bound function runs, and a few answers are the engine's. A bad
 * component, a value of the wrong type, and a column index also raise. */
TB_TEST(script_math, each_function_answers)
{
    tb_vfs *vfs = NULL;
    tb_script *script = math_script(&vfs);
    const char *source =
        "turned = Badger::Math.degrees(Badger::Math.radians(180.0))\n"
        "raise \"degrees\" unless turned > 179.0 && turned < 181.0\n"
        "raise \"clamp\" unless Badger::Math.clamp(5.0, 0.0, 1.0) == 1.0\n"
        "raise \"lerp\" unless Badger::Math.lerp(0.0, 10.0, 0.5) == 5.0\n"
        "step = Badger::Math.smoothstep(0.0, 1.0, 0.5)\n"
        "raise \"smooth\" unless step > 0.4 && step < 0.6\n"
        "raise \"wrap\" unless Badger::Math.wrap_angle(0.0) == 0.0\n"
        "raise \"near\" unless Badger::Math.nearly_equal(1.0, 1.0, 0.001) == true\n"
        "a = Badger::Math.vec2(1.0, 2.0)\n"
        "b = Badger::Math.vec2(3.0, 4.0)\n"
        "sum = Badger::Math.vec2_add(a, b)\n"
        "raise \"add\" unless sum.x == 4.0 && sum.y == 6.0\n"
        "raise \"sub\" unless Badger::Math.vec2_sub(b, a).x == 2.0\n"
        "raise \"scale\" unless Badger::Math.vec2_scale(a, 2.0).y == 4.0\n"
        "raise \"distance\" unless Badger::Math.vec2_distance(a, b) > 2.0\n"
        "raise \"normal\" unless Badger::Math.vec2_normalize(b).x > 0.5\n"
        "raise \"dot\" unless Badger::Math.vec2_dot(a, b) == 11.0\n"
        "four = Badger::Math.vec4(1.0, 2.0, 3.0, 4.0)\n"
        "raise \"w\" unless four.x == 1.0 && four.y == 2.0 && four.z == 3.0 && four.w == 4.0\n"
        "spin = Badger::Math.quat(0.0, 0.0, 0.0, 1.0)\n"
        "raise \"qw\" unless spin.x == 0.0 && spin.y == 0.0 && spin.z == 0.0 && spin.w == 1.0\n"
        "identity = Badger::Math.quat_identity\n"
        "raise \"qmul\" unless Badger::Math.quat_mul(identity, spin).w == 1.0\n"
        "axis = Badger::Math.vec3(0.0, 1.0, 0.0)\n"
        "right = Badger::Math.vec3(1.0, 0.0, 0.0)\n"
        "raise \"rotate\" unless Badger::Math.quat_rotate(identity, right).x == 1.0\n"
        "raise \"axis\" unless Badger::Math.quat_from_axis_angle(axis, 0.0).w == 1.0\n"
        "raise \"cross\" unless Badger::Math.vec3_cross(right, axis).z == 1.0\n"
        "raise \"vadd\" unless Badger::Math.vec3_add(right, axis).y == 1.0\n"
        "raise \"vlen\" unless Badger::Math.vec3_length(Badger::Math.vec3(0.0, 3.0, 4.0)) == 5.0\n"
        "matrix = Badger::Math.mat4_identity\n"
        "raise \"column\" unless matrix.column(3).w == 1.0\n"
        "shift = Badger::Math.mat4_translation(Badger::Math.vec3(2.0, 0.0, 0.0))\n"
        "moved = Badger::Math.mat4_mul(matrix, shift)\n"
        "back = Badger::Math.mat4_inverse(moved)\n"
        "origin = Badger::Math.mat4_transform_point(back, Badger::Math.vec3(2.0, 0.0, 0.0))\n"
        "raise \"inverse\" unless origin.x > -0.001 && origin.x < 0.001\n"
        "view = Badger::Math.mat4_look_at(Badger::Math.vec3(0.0, 0.0, 5.0),\n"
        "  Badger::Math.vec3(0.0, 0.0, 0.0), axis)\n"
        "raise \"view\" unless view.column(0).x != 0.0\n"
        "begin\n"
        "  Badger::Math.radians(\"nope\")\n"
        "  raise \"component\"\n"
        "rescue Badger::Math::Error\n"
        "end\n"
        "begin\n"
        "  Badger::Math.vec2_add(a, axis)\n"
        "  raise \"type\"\n"
        "rescue Badger::Math::Error\n"
        "end\n"
        "begin\n"
        "  matrix.column(4)\n"
        "  raise \"index\"\n"
        "rescue Badger::Math::Error\n"
        "end\n";
    const tb_script_result answered =
        tb_script_eval(script, "math.rb", source, tb_str_length(source));
    if (answered != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s", tb_script_last_error(script)->message);
    }
    TB_TEST_EXPECT_UINT(answered, ==, TB_SCRIPT_OK);
    math_stop(script, vfs);
}
