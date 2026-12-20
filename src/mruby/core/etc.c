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

MRB_API mrb_int mrb_obj_id(mrb_value obj)
{
    /* An Integer too wide to be immediate is an object of its own each time
     * it is made; its id is its value, so that equal Integers share one, as
     * immediate ones do. */
    if (mrb_integer_p(obj) && !mrb_fixnum_p(obj))
    {
        return mrb_integer(obj);
    }
    return (mrb_int)obj.u;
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
