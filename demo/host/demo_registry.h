/* The demos the build registered: demo_registry.c, which CMake writes from
 * every badger_demo_add() (demo/CMakeLists.txt), in the order they were
 * added.
 *
 * Threading: thread-safe; the table is constant. */
#ifndef DEMO_REGISTRY_H
#define DEMO_REGISTRY_H

#include "demo.h"

#include <stddef.h>

extern const demo_entry demo_registry[];
extern const size_t demo_registry_count;

#endif
