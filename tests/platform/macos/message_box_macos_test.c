/* macOS's alert, shown for a second and closed by the system. */
#include "platform/macos/message_box_macos.h"

#include "badger/test.h"

TB_TEST(message_box_macos, an_alert_is_shown_without_an_application)
{
    const tb_message_box_desc desc = {.kind = TB_MESSAGE_BOX_INFORMATION,
                                      .title = "Tenacious Badger",
                                      .message = "A test, which closes by itself."};
    tb_message_box_error error = TB_MESSAGE_BOX_ERROR_INIT;
    const tb_message_box_result result = tb_macos_message_box(&desc, 1.0, &error);

    TB_TEST_EXPECT_UINT(result, ==, error.result);
    if (result == TB_MESSAGE_BOX_UNAVAILABLE)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_MESSAGE_BOX_SHOWN);
    TB_TEST_EXPECT_STRING(error.message, ==, "");
}

/* What a failure says may come from anywhere, and is told all the same. */
TB_TEST(message_box_macos, text_that_is_not_utf_8_is_shown_as_such)
{
    const tb_message_box_desc desc = {
        .kind = TB_MESSAGE_BOX_ERROR, .title = "Tenacious Badger", .message = "\xff\xfe"};
    tb_message_box_error error = TB_MESSAGE_BOX_ERROR_INIT;

    if (tb_macos_message_box(&desc, 0.1, &error) == TB_MESSAGE_BOX_UNAVAILABLE)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_EXPECT_UINT(error.result, ==, TB_MESSAGE_BOX_SHOWN);
}
