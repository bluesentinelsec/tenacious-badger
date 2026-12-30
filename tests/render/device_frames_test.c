/* What the check of a change of the graphics device takes for the same frame. */
#include "render/renderer_internal.h"

#include "badger/test.h"

/* A driver may compile a shader otherwise for a new device, which rounds a value the
 * other way: a step or two in a whole frame. More than that, or a pixel that changed,
 * is a frame that was not kept. */
TB_TEST(renderer_device_check, a_frame_is_kept_to_a_rounding_and_no_further)
{
    const size_t frame = 960u * 540u;
    const size_t small = 64u * 48u;

    TB_TEST_EXPECT(tb_device_frames_match(frame, 0, 0));
    TB_TEST_EXPECT(tb_device_frames_match(frame, 0, 5));
    TB_TEST_EXPECT(!tb_device_frames_match(frame, 0, 6));
    TB_TEST_EXPECT(!tb_device_frames_match(frame, 1, 5));
    TB_TEST_EXPECT(tb_device_frames_match(small, 0, 0));
    TB_TEST_EXPECT(!tb_device_frames_match(small, 0, 1));
    /* Frames of two sizes compare no pixels. */
    TB_TEST_EXPECT(!tb_device_frames_match(0, 0, 0));
}
