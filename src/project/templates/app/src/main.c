/* Where the program starts. The game is game.c, which tests can reach; this file is
 * the one that they are built without. */
#include "badger/app.h"
#include "badger_project.h"
#include "game.h"

int main(int argument_count, char **arguments)
{
    game state = {0};
    tb_app_desc description = game_describe(&state);

    description.name = PROJECT_NAME;
    description.version = PROJECT_VERSION;
    description.archive = &project_files;
    /* The command line sets settings: --display.window_mode=windowed. */
    description.argument_count = argument_count;
    description.arguments = arguments;
    return tb_app_run(&description, NULL);
}
