// Where the program starts. The game is game.cpp, which tests can reach; this file is the
// one that they are built without.
#include "badger/app.h"
#include "badger_project.h"
#include "game.h"

int main(int argument_count, char **arguments)
{
    Game game;
    tb_app_desc description = describe_game(game);

    description.name = PROJECT_NAME;
    description.version = PROJECT_VERSION;
    description.archive = &project_files;
    // The command line sets settings: --display.window_mode=windowed.
    description.argument_count = argument_count;
    description.arguments = arguments;
    return tb_app_run(&description, nullptr);
}
