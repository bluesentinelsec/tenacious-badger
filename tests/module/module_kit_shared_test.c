/* The kit of module_kit_test.c, loaded while the program runs: the same
 * source, examples/module/kit.c, built as a shared library by
 * badger_add_module(... SHARED) and loaded from beside this executable.
 * The checks are the ones the kit linked in passes. This program links the
 * shared runtime, as the module does, so the two share one.
 *
 * The build names the kit's shared library in TB_MODULE_KIT_FILE. */
#include "module_kit.h"

#include "badger/test.h"

#ifndef TB_MODULE_KIT_FILE
#error "The build names the kit module's file in TB_MODULE_KIT_FILE"
#endif

static tb_module_result take_loaded(tb_module_registry *modules, tb_module_error *error)
{
    return tb_module_registry_load(modules, TB_MODULE_KIT_FILE, TB_LIBRARY_SEARCH_APPLICATION,
                                   error);
}

/* Benchmark M, dynamically: a module from outside, loaded while the
 * program runs, adds a profile, a component, a serializer, a command and a
 * widget, each used, and takes them away before its library is closed. */
TB_TEST(module_kit_shared, a_module_loaded_adds_one_entry_to_each_registry)
{
    kit_check_every_entry(take_loaded, true);
}

/* Principle 9, for a module loaded: its library is closed and opened again
 * while the GUI it added a kind and a look to goes on, twice over, and the
 * allocator holds nothing more. */
TB_TEST(module_kit_shared, a_module_loaded_is_reloaded_twice_and_leaks_nothing)
{
    kit_check_reloading(take_loaded);
}
