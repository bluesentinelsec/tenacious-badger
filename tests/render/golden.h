/* Golden images, for the tests that compare what the renderer drew with a
 * frame looked at by eye, drawn on WARP (tests/data/golden, docs/testing.md). */
#ifndef TB_TEST_GOLDEN_H
#define TB_TEST_GOLDEN_H

#include "badger/log.h"
#include "badger/rhi.h"
#include "badger/window.h"

#include <stdint.h>

/* The frame of the golden images, in pixels: a size that whole logical
 * sizes reach at display scales of 100%, 125%, 150%, 200% and 250%. */
#define GOLDEN_WIDTH 240u
#define GOLDEN_HEIGHT 180u

/* A window of the golden images' size in pixels, whatever the display's
 * scale, or a skipped case at a scale that cannot make it, the system
 * closed. */
tb_window *golden_window(tb_window_system *system, const char *title);

/* Compare a frame, 4 bytes a pixel in BGRA, with its golden image, within
 * the tolerances; on a difference, or without one, fail and write the
 * frame beside the tests as `<name>.actual.bmp`, to look at or to take as
 * the golden image. */
void expect_golden(const char *name, const uint8_t *pixels, uint32_t width, uint32_t height);

/* Draw a case on a backend: it is skipped where golden_skip_without_backend() says,
 * and asks golden_backend() and golden_adapter() what to make its device with. */
void golden_draw_on(tb_rhi_backend backend, void (*picture)(void));

/* The first half of it, for a case whose picture is its own body. */
void golden_use(tb_rhi_backend backend);

/* What the case draws with: the backend it asked for, and WARP for Direct3D, whose
 * pixels are the same on every machine, or the GPU. OpenGL's and Vulkan's is the driver
 * installed, which is Mesa's in CI. */
tb_rhi_backend golden_backend(void);
tb_rhi_adapter_preference golden_adapter(void);

/* Where a case's renderer or device says what goes wrong: standard error, warnings and
 * worse. A frame that fails gives its caller a result alone, and the graphics API's
 * reason for it goes to the log. The case ends with tb_log_shutdown(), once what it
 * gave the log to is destroyed. */
tb_log *golden_log(void);

/* Skip the case, before it opens anything, where this platform has no such
 * backend, or the backend is OpenGL and the machine has no OpenGL 4.1 core
 * driver, as the hosted runners' stock Windows has not: the warning the
 * renderer would log fails a case that hears validation. */
void golden_skip_without_backend(tb_rhi_backend backend);

#endif
