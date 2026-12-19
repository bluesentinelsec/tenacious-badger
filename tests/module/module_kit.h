/* What the cases of the kit share: a host that lends a module every
 * registry it may extend, and the checks of a module that adds one entry to
 * each. The kit is examples/module/kit.c, a module from outside the engine,
 * and the checks are the same whether it is linked into the test program
 * (module_kit_test.c) or loaded from its shared library
 * (module_kit_shared_test.c). */
#ifndef TB_TEST_MODULE_KIT_H
#define TB_TEST_MODULE_KIT_H

#include "badger/app.h"
#include "badger/command.h"
#include "badger/data.h"
#include "badger/gui.h"
#include "badger/module.h"
#include "badger/scene.h"
#include "badger/script.h"
#include "badger/vfs.h"

#include <stddef.h>

/* A program's registries, and its registry of modules lent all of them. */
typedef struct kit_host
{
    tb_app_profiles *profiles;
    tb_data_registry *data;
    tb_scene_stack *scenes;
    tb_command_registry *commands;
    tb_gui *gui;
    tb_script_libraries *ruby;
    tb_vfs *vfs; /* holds the scene the cases run */
    tb_module_registry *modules;
} kit_host;

/* How a case takes the kit: by its descriptor, or from its library. */
typedef tb_module_result kit_take_function(tb_module_registry *modules, tb_module_error *error);

void kit_host_open(kit_host *host);
/* Destroys the registry of modules first, which must unload every one. */
void kit_host_close(kit_host *host);

/* The kit is taken; each entry it adds is in its registry and works; while
 * the host uses one, the kit refuses to unload; and unloaded, each entry is
 * gone and the registries are as they were. */
void kit_check_every_entry(kit_take_function *take, bool dynamic);

/* The kit is unloaded and taken again, by hand and by
 * tb_module_registry_reload(), twice each, and nothing is left allocated. */
void kit_check_reloading(kit_take_function *take);

#endif
