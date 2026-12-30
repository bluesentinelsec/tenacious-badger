/* The foundry as a program: its one scene in the host's shell, which has its pause, its
 * options and its command line. */
#include "badger/host.h"
#include "badger_project.h"

#include <stdbool.h>

#ifdef NDEBUG
#define FOUNDRY_DEVELOPER false
#else
#define FOUNDRY_DEVELOPER true
#endif

extern const tb_host_scene demo_scene_foundry;

int main(int argument_count, char **arguments)
{
    const tb_host_game game = {.name = PROJECT_BINARY,
                               .title = PROJECT_NAME,
                               .description = PROJECT_DESCRIPTION "\n\n",
                               .version = PROJECT_VERSION,
                               .scene = &demo_scene_foundry,
                               .files = &project_files,
                               .developer = FOUNDRY_DEVELOPER};

    return tb_host_play(&game, argument_count, arguments);
}
