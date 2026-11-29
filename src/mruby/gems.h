/* The gems of the engine's mruby: what each gem's C defines, and the
 * bytecode of each gem's Ruby, which the build compiles from it.
 *
 * gems.c starts them in the order of TB_MRUBY_GEMS in CMakeLists.txt, each
 * after the gems it needs, and ends them in the reverse order when the state
 * closes. A gem's init function defines its classes and methods; its final
 * function releases what init made outside the state's heap, and is called
 * whether or not the gem defines anything to release. */
#ifndef TB_MRUBY_GEMS_H
#define TB_MRUBY_GEMS_H

#include <mruby.h>

#include <stdint.h>

/* The bytecode of mrblib, the core's own Ruby. */
extern const uint8_t mrblib_irep[];

void mrb_mruby_string_ext_gem_init(mrb_state *mrb);
void mrb_mruby_string_ext_gem_final(mrb_state *mrb);
extern const uint8_t gem_mrblib_irep_mruby_string_ext[];

void mrb_mruby_numeric_ext_gem_init(mrb_state *mrb);
void mrb_mruby_numeric_ext_gem_final(mrb_state *mrb);
extern const uint8_t gem_mrblib_irep_mruby_numeric_ext[];

void mrb_mruby_array_ext_gem_init(mrb_state *mrb);
void mrb_mruby_array_ext_gem_final(mrb_state *mrb);
extern const uint8_t gem_mrblib_irep_mruby_array_ext[];

void mrb_mruby_hash_ext_gem_init(mrb_state *mrb);
void mrb_mruby_hash_ext_gem_final(mrb_state *mrb);
extern const uint8_t gem_mrblib_irep_mruby_hash_ext[];

void mrb_mruby_range_ext_gem_init(mrb_state *mrb);
void mrb_mruby_range_ext_gem_final(mrb_state *mrb);
extern const uint8_t gem_mrblib_irep_mruby_range_ext[];

void mrb_mruby_proc_ext_gem_init(mrb_state *mrb);
void mrb_mruby_proc_ext_gem_final(mrb_state *mrb);
extern const uint8_t gem_mrblib_irep_mruby_proc_ext[];

void mrb_mruby_symbol_ext_gem_init(mrb_state *mrb);
void mrb_mruby_symbol_ext_gem_final(mrb_state *mrb);
extern const uint8_t gem_mrblib_irep_mruby_symbol_ext[];

void mrb_mruby_object_ext_gem_init(mrb_state *mrb);
void mrb_mruby_object_ext_gem_final(mrb_state *mrb);
extern const uint8_t gem_mrblib_irep_mruby_object_ext[];

void mrb_mruby_fiber_gem_init(mrb_state *mrb);
void mrb_mruby_fiber_gem_final(mrb_state *mrb);

void mrb_mruby_kernel_ext_gem_init(mrb_state *mrb);
void mrb_mruby_kernel_ext_gem_final(mrb_state *mrb);

void mrb_mruby_class_ext_gem_init(mrb_state *mrb);
void mrb_mruby_class_ext_gem_final(mrb_state *mrb);
extern const uint8_t gem_mrblib_irep_mruby_class_ext[];

void mrb_mruby_error_gem_init(mrb_state *mrb);
void mrb_mruby_error_gem_final(mrb_state *mrb);

void mrb_mruby_sprintf_gem_init(mrb_state *mrb);
void mrb_mruby_sprintf_gem_final(mrb_state *mrb);
extern const uint8_t gem_mrblib_irep_mruby_sprintf[];

void mrb_mruby_struct_gem_init(mrb_state *mrb);
void mrb_mruby_struct_gem_final(mrb_state *mrb);
extern const uint8_t gem_mrblib_irep_mruby_struct[];

void mrb_mruby_math_gem_init(mrb_state *mrb);
void mrb_mruby_math_gem_final(mrb_state *mrb);

/* Gems of Ruby alone. */
extern const uint8_t gem_mrblib_irep_mruby_compar_ext[];
extern const uint8_t gem_mrblib_irep_mruby_enum_ext[];
extern const uint8_t gem_mrblib_irep_mruby_enumerator[];

/* Called by mrb_init_core() and mrb_open_allocf() (core/init.c, core/state.c). */
void mrb_init_mrblib(mrb_state *mrb);
void mrb_init_mrbgems(mrb_state *mrb);

#endif
