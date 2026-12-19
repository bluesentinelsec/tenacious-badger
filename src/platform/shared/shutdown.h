/* What the shared front of the shutdown interface (shutdown.c) and each
 * platform's driver share. The front keeps the requests, the waiters and
 * the listeners; a driver hears the system's requests and hands them to the
 * front. */
#ifndef TB_PLATFORM_SHARED_SHUTDOWN_H
#define TB_PLATFORM_SHARED_SHUTDOWN_H

#include "badger/shutdown.h"

#include <stdbool.h>

/* -------------------------------------------------------------------------
 * What a driver does. Each platform defines both.
 * ------------------------------------------------------------------------- */

/* Begin to hear the system's requests: install the handlers, keeping those
 * they replace, and start whatever delivers a request outside a handler.
 * Called by the first holder, with no driver installed. On any result but
 * TB_SHUTDOWN_OK nothing is installed. */
tb_shutdown_result tb_shutdown_driver_install(void);

/* Stop hearing them: put back the handlers that install replaced, unless
 * another has replaced them since, and stop what install started. When it
 * returns, the driver calls tb_shutdown_announce() no more. */
void tb_shutdown_driver_remove(void);

/* -------------------------------------------------------------------------
 * What the front does for a driver.
 * ------------------------------------------------------------------------- */

/* Record a request of the system's. It only reads and writes atomics, so a
 * signal's handler may call it. Returns false when the request is past the
 * limit of tb_shutdown_set_limit(): it was not recorded, and the driver
 * gives it back to the handler that was there before. */
bool tb_shutdown_note(tb_shutdown_reason reason);

/* Wake the waiters and call the listeners for a request that
 * tb_shutdown_note() recorded. It locks, so it is never called from a
 * signal's handler: a driver calls it from a thread. */
void tb_shutdown_announce(tb_shutdown_reason reason);

#endif
