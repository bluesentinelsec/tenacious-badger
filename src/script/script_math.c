/* Badger::Math (badger/math.h): vectors, quaternions and matrices, written
 * in C over that header. A method converts its arguments, calls the one
 * function it is named for, and converts the result. A singular matrix, or
 * a view that cannot be built, raises Badger::Math::Error. */
#include "script_internal.h"

#include "badger/assert.h"
#include "badger/math.h"
#include "badger/memory.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/error.h>
#include <mruby/string.h>

#include <stddef.h>
#include <string.h>

static void tb_script_math_free(mrb_state *mrb, void *data)
{
    (void)mrb;
    tb_free(data);
}

static const mrb_data_type tb_script_vec2_type = {"Badger::Math::Vec2", tb_script_math_free};
static const mrb_data_type tb_script_vec3_type = {"Badger::Math::Vec3", tb_script_math_free};
static const mrb_data_type tb_script_vec4_type = {"Badger::Math::Vec4", tb_script_math_free};
static const mrb_data_type tb_script_quat_type = {"Badger::Math::Quat", tb_script_math_free};
static const mrb_data_type tb_script_mat4_type = {"Badger::Math::Mat4", tb_script_math_free};

static struct RClass *tb_script_math_error(mrb_state *mrb)
{
    return mrb_class_get_under(
        mrb, mrb_module_get_under(mrb, mrb_module_get(mrb, "Badger"), "Math"), "Error");
}

static float tb_script_math_number(mrb_state *mrb, mrb_value value)
{
    if (mrb_float_p(value))
    {
        return (float)mrb_float(value);
    }
    if (mrb_integer_p(value))
    {
        return (float)mrb_integer(value);
    }
    mrb_raisef(mrb, tb_script_math_error(mrb), "a component is a Float, not %!v", value);
}

static struct RClass *tb_script_math_class(mrb_state *mrb, const char *name)
{
    return mrb_class_get_under(
        mrb, mrb_module_get_under(mrb, mrb_module_get(mrb, "Badger"), "Math"), name);
}

static mrb_value tb_script_math_wrap(mrb_state *mrb, const char *name, const mrb_data_type *type,
                                     const void *bytes, size_t size)
{
    void *copy = tb_malloc(size);
    memcpy(copy, bytes, size);
    return mrb_obj_value(mrb_data_object_alloc(mrb, tb_script_math_class(mrb, name), copy, type));
}

static void *tb_script_math_of(mrb_state *mrb, mrb_value value, const mrb_data_type *type,
                               const char *what)
{
    void *data = mrb_data_check_get_ptr(mrb, value, type);
    if (data == NULL)
    {
        mrb_raisef(mrb, tb_script_math_error(mrb), "wanted a %s, got %!v", what, value);
    }
    return data;
}

#define TB_VEC2_OF(value)                                                                          \
    (*(tb_vec2 *)tb_script_math_of(mrb, (value), &tb_script_vec2_type, "Vec2"))
#define TB_VEC3_OF(value)                                                                          \
    (*(tb_vec3 *)tb_script_math_of(mrb, (value), &tb_script_vec3_type, "Vec3"))
#define TB_VEC4_OF(value)                                                                          \
    (*(tb_vec4 *)tb_script_math_of(mrb, (value), &tb_script_vec4_type, "Vec4"))
#define TB_QUAT_OF(value)                                                                          \
    (*(tb_quat *)tb_script_math_of(mrb, (value), &tb_script_quat_type, "Quat"))
#define TB_MAT4_OF(value)                                                                          \
    (*(tb_mat4 *)tb_script_math_of(mrb, (value), &tb_script_mat4_type, "Mat4"))

static mrb_value tb_script_wrap_vec2(mrb_state *mrb, tb_vec2 value)
{
    return tb_script_math_wrap(mrb, "Vec2", &tb_script_vec2_type, &value, sizeof(value));
}

static mrb_value tb_script_wrap_vec3(mrb_state *mrb, tb_vec3 value)
{
    return tb_script_math_wrap(mrb, "Vec3", &tb_script_vec3_type, &value, sizeof(value));
}

static mrb_value tb_script_wrap_vec4(mrb_state *mrb, tb_vec4 value)
{
    return tb_script_math_wrap(mrb, "Vec4", &tb_script_vec4_type, &value, sizeof(value));
}

static mrb_value tb_script_wrap_quat(mrb_state *mrb, tb_quat value)
{
    return tb_script_math_wrap(mrb, "Quat", &tb_script_quat_type, &value, sizeof(value));
}

static mrb_value tb_script_wrap_mat4(mrb_state *mrb, tb_mat4 value)
{
    return tb_script_math_wrap(mrb, "Mat4", &tb_script_mat4_type, &value, sizeof(value));
}

static mrb_value tb_script_math_component(mrb_state *mrb, mrb_value self, float component)
{
    (void)self;
    return mrb_float_value(mrb, (mrb_float)component);
}

static mrb_value tb_script_vec2_x(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_VEC2_OF(self).x);
}
static mrb_value tb_script_vec2_y(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_VEC2_OF(self).y);
}
static mrb_value tb_script_vec3_x(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_VEC3_OF(self).x);
}
static mrb_value tb_script_vec3_y(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_VEC3_OF(self).y);
}
static mrb_value tb_script_vec3_z(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_VEC3_OF(self).z);
}
static mrb_value tb_script_vec4_x(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_VEC4_OF(self).x);
}
static mrb_value tb_script_vec4_y(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_VEC4_OF(self).y);
}
static mrb_value tb_script_vec4_z(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_VEC4_OF(self).z);
}
static mrb_value tb_script_vec4_w(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_VEC4_OF(self).w);
}
static mrb_value tb_script_quat_x(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_QUAT_OF(self).x);
}
static mrb_value tb_script_quat_y(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_QUAT_OF(self).y);
}
static mrb_value tb_script_quat_z(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_QUAT_OF(self).z);
}
static mrb_value tb_script_quat_w(mrb_state *mrb, mrb_value self)
{
    return tb_script_math_component(mrb, self, TB_QUAT_OF(self).w);
}

static mrb_value tb_script_mat4_column(mrb_state *mrb, mrb_value self)
{
    mrb_int index = 0;
    mrb_get_args(mrb, "i", &index);
    if (index < 0 || index > 3)
    {
        mrb_raise(mrb, tb_script_math_error(mrb), "a Mat4 column is 0, 1, 2 or 3");
    }
    return tb_script_wrap_vec4(mrb, TB_MAT4_OF(self).columns[index]);
}

static mrb_value tb_script_math_radians(mrb_state *mrb, mrb_value self)
{
    mrb_value degrees = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "o", &degrees);
    return mrb_float_value(mrb, (mrb_float)tb_radians(tb_script_math_number(mrb, degrees)));
}

static mrb_value tb_script_math_degrees(mrb_state *mrb, mrb_value self)
{
    mrb_value radians = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "o", &radians);
    return mrb_float_value(mrb, (mrb_float)tb_degrees(tb_script_math_number(mrb, radians)));
}

static mrb_value tb_script_math_clamp(mrb_state *mrb, mrb_value self)
{
    mrb_value value = mrb_nil_value();
    mrb_value minimum = mrb_nil_value();
    mrb_value maximum = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "ooo", &value, &minimum, &maximum);
    return mrb_float_value(mrb, (mrb_float)tb_clamp(tb_script_math_number(mrb, value),
                                                    tb_script_math_number(mrb, minimum),
                                                    tb_script_math_number(mrb, maximum)));
}

static mrb_value tb_script_math_lerp(mrb_state *mrb, mrb_value self)
{
    mrb_value from = mrb_nil_value();
    mrb_value to = mrb_nil_value();
    mrb_value t = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "ooo", &from, &to, &t);
    return mrb_float_value(mrb, (mrb_float)tb_lerp(tb_script_math_number(mrb, from),
                                                   tb_script_math_number(mrb, to),
                                                   tb_script_math_number(mrb, t)));
}

static mrb_value tb_script_math_smoothstep(mrb_state *mrb, mrb_value self)
{
    mrb_value edge0 = mrb_nil_value();
    mrb_value edge1 = mrb_nil_value();
    mrb_value value = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "ooo", &edge0, &edge1, &value);
    return mrb_float_value(mrb, (mrb_float)tb_smoothstep(tb_script_math_number(mrb, edge0),
                                                         tb_script_math_number(mrb, edge1),
                                                         tb_script_math_number(mrb, value)));
}

static mrb_value tb_script_math_wrap_angle(mrb_state *mrb, mrb_value self)
{
    mrb_value radians = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "o", &radians);
    return mrb_float_value(mrb, (mrb_float)tb_wrap_angle(tb_script_math_number(mrb, radians)));
}

static mrb_value tb_script_math_nearly_equal(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    mrb_value b = mrb_nil_value();
    mrb_value tolerance = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "ooo", &a, &b, &tolerance);
    return mrb_bool_value(tb_nearly_equal(tb_script_math_number(mrb, a),
                                          tb_script_math_number(mrb, b),
                                          tb_script_math_number(mrb, tolerance)));
}

static mrb_value tb_script_math_vec2(mrb_state *mrb, mrb_value self)
{
    mrb_value x = mrb_nil_value();
    mrb_value y = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &x, &y);
    return tb_script_wrap_vec2(
        mrb, TB_LITERAL(tb_vec2){tb_script_math_number(mrb, x), tb_script_math_number(mrb, y)});
}

static mrb_value tb_script_math_vec3(mrb_state *mrb, mrb_value self)
{
    mrb_value x = mrb_nil_value();
    mrb_value y = mrb_nil_value();
    mrb_value z = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "ooo", &x, &y, &z);
    return tb_script_wrap_vec3(mrb, TB_LITERAL(tb_vec3){tb_script_math_number(mrb, x),
                                                        tb_script_math_number(mrb, y),
                                                        tb_script_math_number(mrb, z)});
}

static mrb_value tb_script_math_vec4(mrb_state *mrb, mrb_value self)
{
    mrb_value x = mrb_nil_value();
    mrb_value y = mrb_nil_value();
    mrb_value z = mrb_nil_value();
    mrb_value w = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oooo", &x, &y, &z, &w);
    return tb_script_wrap_vec4(
        mrb, TB_LITERAL(tb_vec4){tb_script_math_number(mrb, x), tb_script_math_number(mrb, y),
                                 tb_script_math_number(mrb, z), tb_script_math_number(mrb, w)});
}

static mrb_value tb_script_math_quat_new(mrb_state *mrb, mrb_value self)
{
    mrb_value x = mrb_nil_value();
    mrb_value y = mrb_nil_value();
    mrb_value z = mrb_nil_value();
    mrb_value w = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oooo", &x, &y, &z, &w);
    return tb_script_wrap_quat(
        mrb, TB_LITERAL(tb_quat){tb_script_math_number(mrb, x), tb_script_math_number(mrb, y),
                                 tb_script_math_number(mrb, z), tb_script_math_number(mrb, w)});
}

static mrb_value tb_script_math_vec2_add(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    mrb_value b = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &a, &b);
    return tb_script_wrap_vec2(mrb, tb_vec2_add(TB_VEC2_OF(a), TB_VEC2_OF(b)));
}

static mrb_value tb_script_math_vec2_sub(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    mrb_value b = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &a, &b);
    return tb_script_wrap_vec2(mrb, tb_vec2_sub(TB_VEC2_OF(a), TB_VEC2_OF(b)));
}

static mrb_value tb_script_math_vec2_scale(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    mrb_value scale = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &a, &scale);
    return tb_script_wrap_vec2(mrb,
                               tb_vec2_scale(TB_VEC2_OF(a), tb_script_math_number(mrb, scale)));
}

static mrb_value tb_script_math_vec2_length(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "o", &a);
    return mrb_float_value(mrb, (mrb_float)tb_vec2_length(TB_VEC2_OF(a)));
}

static mrb_value tb_script_math_vec2_distance(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    mrb_value b = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &a, &b);
    return mrb_float_value(mrb, (mrb_float)tb_vec2_distance(TB_VEC2_OF(a), TB_VEC2_OF(b)));
}

static mrb_value tb_script_math_vec2_normalize(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "o", &a);
    return tb_script_wrap_vec2(mrb, tb_vec2_normalize(TB_VEC2_OF(a)));
}

static mrb_value tb_script_math_vec2_dot(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    mrb_value b = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &a, &b);
    return mrb_float_value(mrb, (mrb_float)tb_vec2_dot(TB_VEC2_OF(a), TB_VEC2_OF(b)));
}

static mrb_value tb_script_math_vec3_add(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    mrb_value b = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &a, &b);
    return tb_script_wrap_vec3(mrb, tb_vec3_add(TB_VEC3_OF(a), TB_VEC3_OF(b)));
}

static mrb_value tb_script_math_vec3_cross(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    mrb_value b = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &a, &b);
    return tb_script_wrap_vec3(mrb, tb_vec3_cross(TB_VEC3_OF(a), TB_VEC3_OF(b)));
}

static mrb_value tb_script_math_vec3_length(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "o", &a);
    return mrb_float_value(mrb, (mrb_float)tb_vec3_length(TB_VEC3_OF(a)));
}

static mrb_value tb_script_math_quat_identity(mrb_state *mrb, mrb_value self)
{
    (void)mrb;
    (void)self;
    return tb_script_wrap_quat(mrb, tb_quat_identity());
}

static mrb_value tb_script_math_quat_mul(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    mrb_value b = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &a, &b);
    return tb_script_wrap_quat(mrb, tb_quat_mul(TB_QUAT_OF(a), TB_QUAT_OF(b)));
}

static mrb_value tb_script_math_quat_rotate(mrb_state *mrb, mrb_value self)
{
    mrb_value q = mrb_nil_value();
    mrb_value v = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &q, &v);
    return tb_script_wrap_vec3(mrb, tb_quat_rotate(TB_QUAT_OF(q), TB_VEC3_OF(v)));
}

static mrb_value tb_script_math_quat_from_axis_angle(mrb_state *mrb, mrb_value self)
{
    mrb_value axis = mrb_nil_value();
    mrb_value angle = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &axis, &angle);
    return tb_script_wrap_quat(
        mrb, tb_quat_from_axis_angle(TB_VEC3_OF(axis), tb_script_math_number(mrb, angle)));
}

static mrb_value tb_script_math_mat4_identity(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return tb_script_wrap_mat4(mrb, tb_mat4_identity());
}

static mrb_value tb_script_math_mat4_mul(mrb_state *mrb, mrb_value self)
{
    mrb_value a = mrb_nil_value();
    mrb_value b = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &a, &b);
    return tb_script_wrap_mat4(mrb, tb_mat4_mul(TB_MAT4_OF(a), TB_MAT4_OF(b)));
}

static mrb_value tb_script_math_mat4_translation(mrb_state *mrb, mrb_value self)
{
    mrb_value offset = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "o", &offset);
    return tb_script_wrap_mat4(mrb, tb_mat4_translation(TB_VEC3_OF(offset)));
}

static mrb_value tb_script_math_mat4_transform_point(mrb_state *mrb, mrb_value self)
{
    mrb_value matrix = mrb_nil_value();
    mrb_value point = mrb_nil_value();
    (void)self;
    mrb_get_args(mrb, "oo", &matrix, &point);
    return tb_script_wrap_vec3(mrb, tb_mat4_transform_point(TB_MAT4_OF(matrix), TB_VEC3_OF(point)));
}

static mrb_value tb_script_math_mat4_inverse(mrb_state *mrb, mrb_value self)
{
    mrb_value matrix = mrb_nil_value();
    tb_mat4 inverse = TB_ZERO;
    (void)self;
    mrb_get_args(mrb, "o", &matrix);
    if (!tb_mat4_inverse(TB_MAT4_OF(matrix), &inverse))
    {
        mrb_raise(mrb, tb_script_math_error(mrb), "the matrix is singular");
    }
    return tb_script_wrap_mat4(mrb, inverse);
}

static mrb_value tb_script_math_mat4_look_at(mrb_state *mrb, mrb_value self)
{
    mrb_value eye = mrb_nil_value();
    mrb_value target = mrb_nil_value();
    mrb_value up = mrb_nil_value();
    tb_mat4 view = TB_ZERO;
    (void)self;
    mrb_get_args(mrb, "ooo", &eye, &target, &up);
    if (!tb_mat4_look_at(TB_VEC3_OF(eye), TB_VEC3_OF(target), TB_VEC3_OF(up), &view))
    {
        mrb_raise(mrb, tb_script_math_error(mrb), "the view cannot be built");
    }
    return tb_script_wrap_mat4(mrb, view);
}

static mrb_value tb_script_math_define_body(mrb_state *mrb, void *userdata)
{
    (void)userdata;
    struct RClass *badger = mrb_module_get(mrb, "Badger");
    struct RClass *error = mrb_class_get_under(mrb, badger, "Error");
    struct RClass *math = mrb_define_module_under(mrb, badger, "Math");
    struct RClass *vec2 = mrb_define_class_under(mrb, math, "Vec2", mrb->object_class);
    struct RClass *vec3 = mrb_define_class_under(mrb, math, "Vec3", mrb->object_class);
    struct RClass *vec4 = mrb_define_class_under(mrb, math, "Vec4", mrb->object_class);
    struct RClass *quat = mrb_define_class_under(mrb, math, "Quat", mrb->object_class);
    struct RClass *mat4 = mrb_define_class_under(mrb, math, "Mat4", mrb->object_class);
    mrb_define_class_under(mrb, math, "Error", error);
    mrb_define_method(mrb, vec2, "x", tb_script_vec2_x, MRB_ARGS_NONE());
    mrb_define_method(mrb, vec2, "y", tb_script_vec2_y, MRB_ARGS_NONE());
    mrb_define_method(mrb, vec3, "x", tb_script_vec3_x, MRB_ARGS_NONE());
    mrb_define_method(mrb, vec3, "y", tb_script_vec3_y, MRB_ARGS_NONE());
    mrb_define_method(mrb, vec3, "z", tb_script_vec3_z, MRB_ARGS_NONE());
    mrb_define_method(mrb, vec4, "x", tb_script_vec4_x, MRB_ARGS_NONE());
    mrb_define_method(mrb, vec4, "y", tb_script_vec4_y, MRB_ARGS_NONE());
    mrb_define_method(mrb, vec4, "z", tb_script_vec4_z, MRB_ARGS_NONE());
    mrb_define_method(mrb, vec4, "w", tb_script_vec4_w, MRB_ARGS_NONE());
    mrb_define_method(mrb, quat, "x", tb_script_quat_x, MRB_ARGS_NONE());
    mrb_define_method(mrb, quat, "y", tb_script_quat_y, MRB_ARGS_NONE());
    mrb_define_method(mrb, quat, "z", tb_script_quat_z, MRB_ARGS_NONE());
    mrb_define_method(mrb, quat, "w", tb_script_quat_w, MRB_ARGS_NONE());
    mrb_define_method(mrb, mat4, "column", tb_script_mat4_column, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, math, "radians", tb_script_math_radians, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, math, "degrees", tb_script_math_degrees, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, math, "clamp", tb_script_math_clamp, MRB_ARGS_REQ(3));
    mrb_define_module_function(mrb, math, "lerp", tb_script_math_lerp, MRB_ARGS_REQ(3));
    mrb_define_module_function(mrb, math, "smoothstep", tb_script_math_smoothstep, MRB_ARGS_REQ(3));
    mrb_define_module_function(mrb, math, "wrap_angle", tb_script_math_wrap_angle, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, math, "nearly_equal", tb_script_math_nearly_equal,
                               MRB_ARGS_REQ(3));
    mrb_define_module_function(mrb, math, "vec2", tb_script_math_vec2, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "vec3", tb_script_math_vec3, MRB_ARGS_REQ(3));
    mrb_define_module_function(mrb, math, "vec4", tb_script_math_vec4, MRB_ARGS_REQ(4));
    mrb_define_module_function(mrb, math, "quat", tb_script_math_quat_new, MRB_ARGS_REQ(4));
    mrb_define_module_function(mrb, math, "vec2_add", tb_script_math_vec2_add, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "vec2_sub", tb_script_math_vec2_sub, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "vec2_scale", tb_script_math_vec2_scale, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "vec2_dot", tb_script_math_vec2_dot, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "vec2_length", tb_script_math_vec2_length,
                               MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, math, "vec2_distance", tb_script_math_vec2_distance,
                               MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "vec2_normalize", tb_script_math_vec2_normalize,
                               MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, math, "vec3_add", tb_script_math_vec3_add, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "vec3_cross", tb_script_math_vec3_cross, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "vec3_length", tb_script_math_vec3_length,
                               MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, math, "quat_identity", tb_script_math_quat_identity,
                               MRB_ARGS_NONE());
    mrb_define_module_function(mrb, math, "quat_mul", tb_script_math_quat_mul, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "quat_rotate", tb_script_math_quat_rotate,
                               MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "quat_from_axis_angle",
                               tb_script_math_quat_from_axis_angle, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "mat4_identity", tb_script_math_mat4_identity,
                               MRB_ARGS_NONE());
    mrb_define_module_function(mrb, math, "mat4_mul", tb_script_math_mat4_mul, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "mat4_translation", tb_script_math_mat4_translation,
                               MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, math, "mat4_transform_point",
                               tb_script_math_mat4_transform_point, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, math, "mat4_inverse", tb_script_math_mat4_inverse,
                               MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, math, "mat4_look_at", tb_script_math_mat4_look_at,
                               MRB_ARGS_REQ(3));
    return mrb_nil_value();
}

tb_script_result tb_script_math_define(tb_script *script)
{
    mrb_state *mrb = script->mrb;
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_math_define_body, NULL, &raised);
    if (!raised)
    {
        return TB_SCRIPT_OK;
    }
    script->mrb->exc = mrb_obj_ptr(exception);
    return tb_script_fail_raised(script);
}
