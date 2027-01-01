// Where the program starts. Its window is window.cpp, which tests can reach; this file is the
// one that they are built without.
#include "badger/app.h"
#include "badger_project.h"
#include "window.h"

int main(int argument_count, char **arguments)
{
    Window window;
    tb_app_desc description = describe_window(window);

    description.name = PROJECT_NAME;
    description.version = PROJECT_VERSION;
    description.archive = &project_files;
    // The command line sets settings: --graphics.renderer=opengl.
    description.argument_count = argument_count;
    description.arguments = arguments;
    return tb_app_run(&description, nullptr);
}
