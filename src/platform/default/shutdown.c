#include "badger/shutdown.h"

#include "not_implemented.h"

/* Standard C has signal(), and says nothing of what a handler may do beyond
 * setting a flag, of which thread it runs on, or of what asks a program to
 * stop: each system's own. */

tb_shutdown_result tb_shutdown_acquire(void)
{
    tb_default_not_implemented("platform.shutdown", "tb_shutdown_acquire");
}

void tb_shutdown_release(void)
{
    tb_default_not_implemented("platform.shutdown", "tb_shutdown_release");
}

tb_shutdown_reason tb_shutdown_requested(void)
{
    tb_default_not_implemented("platform.shutdown", "tb_shutdown_requested");
}

size_t tb_shutdown_request_count(void)
{
    tb_default_not_implemented("platform.shutdown", "tb_shutdown_request_count");
}

tb_shutdown_reason tb_shutdown_wait(uint64_t nanoseconds)
{
    (void)nanoseconds;
    tb_default_not_implemented("platform.shutdown", "tb_shutdown_wait");
}

void tb_shutdown_request(tb_shutdown_reason reason)
{
    (void)reason;
    tb_default_not_implemented("platform.shutdown", "tb_shutdown_request");
}

void tb_shutdown_clear(void)
{
    tb_default_not_implemented("platform.shutdown", "tb_shutdown_clear");
}

void tb_shutdown_set_limit(size_t requests)
{
    (void)requests;
    tb_default_not_implemented("platform.shutdown", "tb_shutdown_set_limit");
}

tb_shutdown_result tb_shutdown_listen(tb_shutdown_listener *listener, void *context)
{
    (void)listener;
    (void)context;
    tb_default_not_implemented("platform.shutdown", "tb_shutdown_listen");
}

void tb_shutdown_unlisten(tb_shutdown_listener *listener, void *context)
{
    (void)listener;
    (void)context;
    tb_default_not_implemented("platform.shutdown", "tb_shutdown_unlisten");
}
