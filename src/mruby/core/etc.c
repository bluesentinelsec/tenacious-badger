/*
** etc.c
**
** See Copyright Notice in mruby.h
*/

#include <mruby.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/internal.h>
#include <mruby/numeric.h>
#include <mruby/string.h>

MRB_API struct RData *mrb_data_object_alloc(mrb_state *mrb, struct RClass *klass, void *ptr,
                                            const mrb_data_type *type)
{
    struct RData *data = MRB_OBJ_ALLOC(mrb, MRB_TT_CDATA, klass);

    data->data = ptr;
    data->type = type;

    return data;
}

MRB_API void mrb_data_check_type(mrb_state *mrb, mrb_value obj, const mrb_data_type *type)
{
    if (!mrb_data_p(obj))
    {
        mrb_check_type(mrb, obj, MRB_TT_CDATA);
    }
    if (DATA_TYPE(obj) != type)
    {
        const mrb_data_type *t2 = DATA_TYPE(obj);

        if (t2)
        {
            mrb_raisef(mrb, E_TYPE_ERROR, "wrong argument type %s (expected %s)", t2->struct_name,
                       type->struct_name);
        }
        else
        {
            mrb_raisef(mrb, E_TYPE_ERROR, "uninitialized %t (expected %s)", obj, type->struct_name);
        }
    }
}

MRB_API void *mrb_data_check_get_ptr(mrb_state *mrb, mrb_value obj, const mrb_data_type *type)
{
    (void)mrb;
    if (!mrb_data_p(obj))
    {
        return NULL;
    }
    if (DATA_TYPE(obj) != type)
    {
        return NULL;
    }
    return DATA_PTR(obj);
}

MRB_API void *mrb_data_get_ptr(mrb_state *mrb, mrb_value obj, const mrb_data_type *type)
{
    mrb_data_check_type(mrb, obj, type);
    return DATA_PTR(obj);
}

MRB_API mrb_sym mrb_obj_to_sym(mrb_state *mrb, mrb_value name)
{
    if (mrb_symbol_p(name))
    {
        return mrb_symbol(name);
    }
    if (mrb_string_p(name))
    {
        return mrb_intern_str(mrb, name);
    }
    mrb_raisef(mrb, E_TYPE_ERROR, "%!v is not a symbol nor a string", name);
}

static mrb_int mrb_float_id(mrb_float f)
{
    /* normalize -0.0 to 0.0 */
    if (f == 0)
    {
        f = 0.0;
    }
    return (mrb_int)mrb_byte_hash((uint8_t *)&f, sizeof(f));
}

MRB_API mrb_int mrb_obj_id(mrb_value obj)
{
    if (!mrb_immediate_p(obj))
    {
        if (mrb_integer_p(obj))
        {
            return mrb_integer(obj);
        }
        if (mrb_float_p(obj))
        {
            return mrb_float_id(mrb_float(obj));
        }
    }
    return (mrb_int)obj.w;
}

MRB_API mrb_value mrb_word_boxing_float_value(mrb_state *mrb, mrb_float f)
{
    (void)mrb;
    union mrb_value_ v;

    v.f = f;
    v.w = (v.w & ~(uintptr_t)3) | 2;
    return v.value;
}

MRB_API mrb_float mrb_word_boxing_value_float(mrb_value v)
{
    union mrb_value_ u;
    u.value = v;
    u.w &= ~(uintptr_t)3;
    return u.f;
}

MRB_API mrb_value mrb_word_boxing_cptr_value(mrb_state *mrb, void *p)
{
    mrb_value v;
    struct RCptr *cptr = MRB_OBJ_ALLOC(mrb, MRB_TT_CPTR, mrb->object_class);

    SET_OBJ_VALUE(v, cptr);
    cptr->p = p;
    return v;
}

MRB_API mrb_value mrb_boxing_int_value(mrb_state *mrb, mrb_int n)
{
    if (FIXABLE(n))
    {
        return mrb_fixnum_value(n);
    }
    else
    {
        mrb_value v;
        struct RInteger *p =
            (struct RInteger *)mrb_obj_alloc(mrb, MRB_TT_INTEGER, mrb->integer_class);
        p->i = n;
        p->frozen = 1;
        SET_OBJ_VALUE(v, p);
        return v;
    }
}
