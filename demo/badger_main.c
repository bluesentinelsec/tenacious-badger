/* badger, the studio: the runtime's host (badger/host.h) with every demo
 * the build registered (demo/CMakeLists.txt) on its home screen. What it
 * holds of its own is this main and that list; the command line, the
 * settings, the home screen and the shell are the runtime's. */
#include "badger/host.h"

#include <stddef.h>

/* The registry: demo_registry.c, which the build writes from every
 * badger_demo_add(). */
extern const tb_host_entry demo_registry[];
extern const size_t demo_registry_count;
extern const char *const demo_categories[];
extern const size_t demo_category_count;

/* Whether this build is a developer build: every configuration but Release
 * and MinSizeRel, as the build says. */
#ifndef DEMO_DEVELOPER
#define DEMO_DEVELOPER 1
#endif

/* A developer build reads the source tree's content over its copy: the
 * options menu's file, then the host's screens. The build names them. */
#if DEMO_DEVELOPER && defined(DEMO_SOURCE_OPTIONS) && defined(DEMO_SOURCE_CONTENT)
static const char *const badger_source_content[] = {DEMO_SOURCE_OPTIONS, DEMO_SOURCE_CONTENT};
#define BADGER_SOURCE_CONTENT_COUNT 2u
#else
static const char *const badger_source_content[] = {NULL};
#define BADGER_SOURCE_CONTENT_COUNT 0u
#endif

int main(int count, char **values)
{
    const tb_host_program program = {
        .name = "badger",
        .description = "The Tenacious Badger studio, with every demo of the engine on a home "
                       "screen: choose one to play it, Escape or Start to pause it, and return "
                       "home from its menu.",
        .entries = demo_registry,
        .entry_count = demo_registry_count,
        .categories = demo_categories,
        .category_count = demo_category_count,
        .content_directory = "Demo",
        .source_content = badger_source_content,
        .source_content_count = BADGER_SOURCE_CONTENT_COUNT,
        .developer = DEMO_DEVELOPER,
    };

    return tb_host_main(&program, count, values);
}
