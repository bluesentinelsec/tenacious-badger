#include "badger/watch.h"

#include "not_implemented.h"

/* Standard C cannot ask a system what changed in a directory: that is each
 * system's own. */

tb_watch_result tb_watch_open(tb_path_view directory, const tb_watch_options *options,
                              tb_watch **watch)
{
    (void)directory;
    (void)options;
    (void)watch;
    tb_default_not_implemented("platform.watch", "tb_watch_open");
}

void tb_watch_close(tb_watch *watch)
{
    (void)watch;
    tb_default_not_implemented("platform.watch", "tb_watch_close");
}

tb_watch_result tb_watch_next(tb_watch *watch, uint64_t nanoseconds, tb_watch_event *event)
{
    (void)watch;
    (void)nanoseconds;
    (void)event;
    tb_default_not_implemented("platform.watch", "tb_watch_next");
}
