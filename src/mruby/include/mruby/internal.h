/**
** @file mruby/internal.h - Functions only called from within the library
**
** See Copyright Notice in mruby.h
*/

#ifndef MRUBY_INTERNAL_H
#define MRUBY_INTERNAL_H

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/irep.h>
#include <mruby/proc.h>
#include <mruby/range.h>

/* Starting and ending the runtime: core/init.c and core/state.c call these,
 * each defined by the part of the core it starts. */
void mrb_init_core(mrb_state *mrb);
void mrb_init_symtbl(mrb_state *mrb);
void mrb_free_symtbl(mrb_state *mrb);
void mrb_init_class(mrb_state *mrb);
void mrb_init_object(mrb_state *mrb);
void mrb_init_kernel(mrb_state *mrb);
void mrb_init_enumerable(mrb_state *mrb);
void mrb_init_symbol(mrb_state *mrb);
void mrb_init_string(mrb_state *mrb);
void mrb_init_exception(mrb_state *mrb);
void mrb_init_proc(mrb_state *mrb);
void mrb_init_array(mrb_state *mrb);
void mrb_init_hash(mrb_state *mrb);
void mrb_init_numeric(mrb_state *mrb);
void mrb_init_range(mrb_state *mrb);
void mrb_init_gc(mrb_state *mrb);
void mrb_init_version(mrb_state *mrb);
void mrb_gc_init(mrb_state *mrb, mrb_gc *gc);
void mrb_gc_destroy(mrb_state *mrb, mrb_gc *gc);
int mrb_core_init_protect(mrb_state *mrb, void (*body)(mrb_state *, void *), void *opaque);
void mrb_core_init_printabort(mrb_state *mrb);
void mrb_protect_atexit(mrb_state *mrb);

/* Exceptions. */
void mrb_exc_set(mrb_state *mrb, mrb_value exc);
void mrb_keep_backtrace(mrb_state *mrb, mrb_value exc);
mrb_noreturn void mrb_raise_nomemory(mrb_state *mrb);

/* Methods that the core defines in one file and binds in another, or that a
 * gem binds too. */
mrb_value mrb_obj_id_m(mrb_state *mrb, mrb_value self);
mrb_value mrb_obj_init_copy(mrb_state *mrb, mrb_value self);
mrb_value mrb_obj_missing(mrb_state *mrb, mrb_value mod);
mrb_value mrb_print_m(mrb_state *mrb, mrb_value self);
mrb_value mrb_ary_delete_at(mrb_state *mrb, mrb_value self);
mrb_value mrb_int_pow(mrb_state *mrb, mrb_value x, mrb_value y);
mrb_bool mrb_num_shift(mrb_state *mrb, mrb_int val, mrb_int width, mrb_int *num);

void mrb_ary_decref(mrb_state *, mrb_shared_array *);
mrb_value mrb_ary_subseq(mrb_state *mrb, mrb_value ary, mrb_int beg, mrb_int len);

mrb_bool mrb_inspect_recursive_p(mrb_state *mrb, mrb_value self);

struct RClass *mrb_vm_define_class(mrb_state *, mrb_value, mrb_value, mrb_sym);
struct RClass *mrb_vm_define_module(mrb_state *, mrb_value, mrb_sym);
mrb_value mrb_instance_new(mrb_state *mrb, mrb_value cv);
void mrb_class_name_class(mrb_state *, struct RClass *, struct RClass *, mrb_sym);
mrb_bool mrb_const_name_p(mrb_state *, const char *, mrb_int);
mrb_value mrb_class_find_path(mrb_state *, struct RClass *);
mrb_value mrb_mod_to_s(mrb_state *, mrb_value);
void mrb_method_added(mrb_state *mrb, struct RClass *c, mrb_sym mid);
mrb_noreturn void mrb_method_missing(mrb_state *mrb, mrb_sym name, mrb_value self, mrb_value args);
mrb_method_t mrb_vm_find_method(mrb_state *mrb, struct RClass *c, struct RClass **cp, mrb_sym mid);
mrb_value mrb_mod_const_missing(mrb_state *mrb, mrb_value mod);
mrb_value mrb_const_missing(mrb_state *mrb, mrb_value mod, mrb_sym sym);
size_t mrb_class_mt_memsize(mrb_state *, struct RClass *);

mrb_value mrb_obj_equal_m(mrb_state *mrb, mrb_value);

/* debug */
size_t mrb_packed_int_len(uint32_t num);
size_t mrb_packed_int_encode(uint32_t num, uint8_t *p);
uint32_t mrb_packed_int_decode(const uint8_t *p, const uint8_t **newpos);

/* dump */
int mrb_dump_irep(mrb_state *mrb, mrb_irep *irep, uint8_t flags, uint8_t **bin, size_t *bin_size);

/* error */
mrb_value mrb_exc_inspect(mrb_state *mrb, mrb_value exc);
mrb_value mrb_exc_backtrace(mrb_state *mrb, mrb_value exc);
mrb_value mrb_get_backtrace(mrb_state *mrb);
void mrb_exc_mesg_set(mrb_state *mrb, struct RException *exc, mrb_value mesg);
mrb_value mrb_exc_mesg_get(mrb_state *mrb, struct RException *exc);
mrb_value mrb_f_raise(mrb_state *, mrb_value);
mrb_value mrb_make_exception(mrb_state *mrb, mrb_value exc, mrb_value mesg);

struct RBacktrace
{
    MRB_OBJECT_HEADER;
    size_t len;
    struct mrb_backtrace_location *locations;
};

struct mrb_backtrace_location
{
    mrb_sym method_id;
    int32_t idx;
    mrb_irep *irep;
};

/* gc */
size_t mrb_gc_mark_mt(mrb_state *, struct RClass *);
void mrb_gc_free_mt(mrb_state *, struct RClass *);

/* hash */
size_t mrb_hash_memsize(mrb_value obj);
size_t mrb_gc_mark_hash(mrb_state *, struct RHash *);
void mrb_gc_free_hash(mrb_state *, struct RHash *);
mrb_value mrb_hash_first_key(mrb_state *, mrb_value);

/* irep */
struct mrb_insn_data mrb_decode_insn(const mrb_code *pc);
void mrb_irep_free(mrb_state *, struct mrb_irep *);

static inline const struct mrb_irep_catch_handler *mrb_irep_catch_handler_table(
    struct mrb_irep *irep)
{
    if (irep->clen > 0)
    {
        return (const struct mrb_irep_catch_handler *)(irep->iseq + irep->ilen);
    }
    else
    {
        return (const struct mrb_irep_catch_handler *)NULL;
    }
}

/* numeric */
mrb_value mrb_div_int_value(mrb_state *mrb, mrb_int x, mrb_int y);
mrb_int mrb_div_int(mrb_int x, mrb_int y);
mrb_value mrb_int_add(mrb_state *mrb, mrb_value x, mrb_value y);
mrb_value mrb_int_sub(mrb_state *mrb, mrb_value x, mrb_value y);
mrb_value mrb_int_mul(mrb_state *mrb, mrb_value x, mrb_value y);
mrb_noreturn void mrb_int_zerodiv(mrb_state *mrb);
mrb_noreturn void mrb_int_overflow(mrb_state *mrb, const char *reason);
void mrb_check_num_exact(mrb_state *mrb, mrb_float num);

struct RProc *mrb_closure_new(mrb_state *, mrb_irep *);
void mrb_proc_copy(mrb_state *mrb, struct RProc *a, struct RProc *b);
mrb_int mrb_proc_arity(struct RProc *p);
struct REnv *mrb_env_new(mrb_state *mrb, struct mrb_context *c, mrb_callinfo *ci, int nstacks,
                         mrb_value *stack, struct RClass *tc);
mrb_value mrb_proc_get_self(mrb_state *mrb, struct RProc *p, struct RClass **target_class_p);
mrb_bool mrb_proc_eql(mrb_state *mrb, mrb_value self, mrb_value other);

/* range */
mrb_value mrb_get_values_at(mrb_state *mrb, mrb_value obj, mrb_int olen, mrb_int argc,
                            const mrb_value *argv,
                            mrb_value (*func)(mrb_state *, mrb_value, mrb_int));
size_t mrb_gc_mark_range(mrb_state *mrb, struct RRange *r);

/* string */
void mrb_gc_free_str(mrb_state *, struct RString *);
uint32_t mrb_str_hash(mrb_state *mrb, mrb_value str);
mrb_value mrb_str_dump(mrb_state *mrb, mrb_value str);
mrb_value mrb_str_inspect(mrb_state *mrb, mrb_value str);
mrb_bool mrb_str_beg_len(mrb_int str_len, mrb_int *begp, mrb_int *lenp);
mrb_value mrb_str_byte_subseq(mrb_state *mrb, mrb_value str, mrb_int beg, mrb_int len);
mrb_value mrb_str_aref(mrb_state *mrb, mrb_value str, mrb_value idx, mrb_value len);
uint32_t mrb_byte_hash(const uint8_t *, mrb_int);
uint32_t mrb_byte_hash_step(const uint8_t *, mrb_int, uint32_t);

mrb_int mrb_utf8len(const char *str, const char *end);
mrb_int mrb_utf8_strlen(const char *str, mrb_int byte_len);

/* variable */
mrb_value mrb_vm_special_get(mrb_state *, mrb_sym);
void mrb_vm_special_set(mrb_state *, mrb_sym, mrb_value);
mrb_value mrb_vm_cv_get(mrb_state *, mrb_sym);
void mrb_vm_cv_set(mrb_state *, mrb_sym, mrb_value);
mrb_value mrb_vm_const_get(mrb_state *, mrb_sym);
void mrb_vm_const_set(mrb_state *, mrb_sym, mrb_value);
size_t mrb_obj_iv_tbl_memsize(mrb_value);
mrb_value mrb_obj_iv_inspect(mrb_state *, struct RObject *);
void mrb_obj_iv_set_force(mrb_state *mrb, struct RObject *obj, mrb_sym sym, mrb_value v);
mrb_value mrb_mod_constants(mrb_state *mrb, mrb_value mod);
mrb_value mrb_f_global_variables(mrb_state *mrb, mrb_value self);
mrb_value mrb_obj_instance_variables(mrb_state *, mrb_value);
mrb_value mrb_mod_class_variables(mrb_state *, mrb_value);
mrb_value mrb_mod_cv_get(mrb_state *mrb, struct RClass *c, mrb_sym sym);
mrb_bool mrb_mod_cv_defined(mrb_state *mrb, struct RClass *c, mrb_sym sym);
mrb_bool mrb_ident_p(const char *s, mrb_int len);
mrb_value mrb_exc_const_get(mrb_state *mrb, mrb_sym sym);

/* GC functions */
void mrb_gc_mark_gv(mrb_state *);
void mrb_gc_free_gv(mrb_state *);
size_t mrb_gc_mark_iv(mrb_state *, struct RObject *);
void mrb_gc_free_iv(mrb_state *, struct RObject *);

/* VM */
mrb_int mrb_ci_bidx(mrb_callinfo *ci);
mrb_int mrb_ci_nregs(mrb_callinfo *ci);
mrb_value mrb_exec_irep(mrb_state *mrb, mrb_value self, struct RProc *p);
mrb_value mrb_obj_instance_eval(mrb_state *, mrb_value);
mrb_value mrb_object_exec(mrb_state *mrb, mrb_value self, struct RClass *target_class);
mrb_value mrb_mod_module_eval(mrb_state *, mrb_value);
mrb_value mrb_f_send(mrb_state *mrb, mrb_value self);

#endif /* MRUBY_INTERNAL_H */
