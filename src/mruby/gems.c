/* Starts mrblib and the gems of the engine's mruby, and ends the gems when a
 * state closes. mruby's own build writes this file for each configuration;
 * the engine has one configuration, so it is written once, here. */
#include "gems.h"

#include <mruby/error.h>
#include <mruby/irep.h>
#include <mruby/proc.h>

#include <stddef.h>

/* Bytecode with nothing to start in C. */
#define TB_MRUBY_GEM_NO_C NULL

/* Bytecode of a gem that is C alone. */
#define TB_MRUBY_GEM_NO_RUBY NULL

typedef struct tb_mruby_gem
{
    void (*init)(mrb_state *mrb);
    void (*final)(mrb_state *mrb);
    const uint8_t *bytecode;
} tb_mruby_gem;

/* In the order of TB_MRUBY_GEMS: each after the gems it needs. */
static const tb_mruby_gem tb_mruby_gems[] = {
    {TB_MRUBY_GEM_NO_C, TB_MRUBY_GEM_NO_C, gem_mrblib_irep_mruby_compar_ext},
    {TB_MRUBY_GEM_NO_C, TB_MRUBY_GEM_NO_C, gem_mrblib_irep_mruby_enum_ext},
    {mrb_mruby_string_ext_gem_init, mrb_mruby_string_ext_gem_final,
     gem_mrblib_irep_mruby_string_ext},
    {mrb_mruby_numeric_ext_gem_init, mrb_mruby_numeric_ext_gem_final,
     gem_mrblib_irep_mruby_numeric_ext},
    {mrb_mruby_array_ext_gem_init, mrb_mruby_array_ext_gem_final, gem_mrblib_irep_mruby_array_ext},
    {mrb_mruby_hash_ext_gem_init, mrb_mruby_hash_ext_gem_final, gem_mrblib_irep_mruby_hash_ext},
    {mrb_mruby_range_ext_gem_init, mrb_mruby_range_ext_gem_final, gem_mrblib_irep_mruby_range_ext},
    {mrb_mruby_proc_ext_gem_init, mrb_mruby_proc_ext_gem_final, gem_mrblib_irep_mruby_proc_ext},
    {mrb_mruby_symbol_ext_gem_init, mrb_mruby_symbol_ext_gem_final,
     gem_mrblib_irep_mruby_symbol_ext},
    {mrb_mruby_object_ext_gem_init, mrb_mruby_object_ext_gem_final,
     gem_mrblib_irep_mruby_object_ext},
    {mrb_mruby_fiber_gem_init, mrb_mruby_fiber_gem_final, TB_MRUBY_GEM_NO_RUBY},
    {TB_MRUBY_GEM_NO_C, TB_MRUBY_GEM_NO_C, gem_mrblib_irep_mruby_enumerator},
    {mrb_mruby_kernel_ext_gem_init, mrb_mruby_kernel_ext_gem_final, TB_MRUBY_GEM_NO_RUBY},
    {mrb_mruby_class_ext_gem_init, mrb_mruby_class_ext_gem_final, gem_mrblib_irep_mruby_class_ext},
    {mrb_mruby_error_gem_init, mrb_mruby_error_gem_final, TB_MRUBY_GEM_NO_RUBY},
    {mrb_mruby_sprintf_gem_init, mrb_mruby_sprintf_gem_final, gem_mrblib_irep_mruby_sprintf},
    {mrb_mruby_struct_gem_init, mrb_mruby_struct_gem_final, gem_mrblib_irep_mruby_struct},
    {mrb_mruby_math_gem_init, mrb_mruby_math_gem_final, TB_MRUBY_GEM_NO_RUBY},
};

#define TB_MRUBY_GEM_COUNT (sizeof(tb_mruby_gems) / sizeof(tb_mruby_gems[0]))

void mrb_init_mrblib(mrb_state *mrb)
{
    mrb_load_irep(mrb, mrblib_irep);
}

/* Ends the gems from the last of those that started. */
typedef struct tb_mruby_gems_ending
{
    size_t remaining;
    int arena;
} tb_mruby_gems_ending;

static mrb_value tb_mruby_end_gems(mrb_state *mrb, void *userdata)
{
    tb_mruby_gems_ending *ending = (tb_mruby_gems_ending *)userdata;
    while (ending->remaining > 0)
    {
        ending->remaining -= 1;
        const tb_mruby_gem *gem = &tb_mruby_gems[ending->remaining];
        if (gem->final != TB_MRUBY_GEM_NO_C)
        {
            gem->final(mrb);
        }
        mrb_gc_arena_restore(mrb, ending->arena);
    }
    return mrb_nil_value();
}

/* A gem whose final function raises leaves the rest to end in the next pass. */
static void tb_mruby_final_gems(mrb_state *mrb)
{
    tb_mruby_gems_ending ending = {TB_MRUBY_GEM_COUNT, mrb_gc_arena_save(mrb)};
    while (ending.remaining > 0)
    {
        mrb_protect_error(mrb, tb_mruby_end_gems, &ending, NULL);
        mrb_gc_arena_restore(mrb, ending.arena);
    }
}

void mrb_init_mrbgems(mrb_state *mrb)
{
    int arena = mrb_gc_arena_save(mrb);
    for (size_t index = 0; index < TB_MRUBY_GEM_COUNT; index++)
    {
        const tb_mruby_gem *gem = &tb_mruby_gems[index];
        if (gem->init != TB_MRUBY_GEM_NO_C)
        {
            gem->init(mrb);
        }
        if (gem->bytecode != TB_MRUBY_GEM_NO_RUBY)
        {
            mrb_load_irep(mrb, gem->bytecode);
        }
        mrb_gc_arena_restore(mrb, arena);
        mrb_vm_ci_env_clear(mrb, mrb->c->cibase);
        if (mrb->exc != NULL)
        {
            mrb_exc_raise(mrb, mrb_obj_value(mrb->exc));
        }
    }
    mrb_state_atexit(mrb, tb_mruby_final_gems);
}
