/* Where the program starts. Its window is window.c, which tests can reach; this file is
 * the one that they are built without. */
#include "badger/app.h"
#include "badger_project.h"
#include "window.h"

int main(int argument_count, char **arguments)
{
    window state = {0};
    tb_app_desc description = window_describe(&state);

    description.name = PROJECT_NAME;
    description.version = PROJECT_VERSION;
    description.archive = &project_files;
    /* The command line sets settings: --graphics.renderer=opengl. */
    description.argument_count = argument_count;
    description.arguments = arguments;
    return tb_app_run(&description, NULL);
}
