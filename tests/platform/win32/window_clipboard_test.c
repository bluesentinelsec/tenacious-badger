/* What the Win32 clipboard makes of the text Windows hands it, which a
 * program may have put there in any state: it ends at its first NUL, and a
 * surrogate that has lost its partner is read as U+FFFD, since UTF-8 has no
 * way to write half a character. No clipboard is opened. */
#include "platform/win32/window_clipboard.h"

#include "badger/memory.h"

#include "badger/test.h"

TB_TEST(platform_win32_clipboard, text_ends_at_its_first_nul)
{
    const wchar_t text[] = L"caf\x00E9\r\nline\0after";
    size_t length = 0;
    char *narrow = tb_win32_clipboard_narrow(text, sizeof(text) / sizeof(text[0]), &length);

    /* The line ending is as Windows gave it. */
    TB_TEST_EXPECT_STRING(narrow, ==, "caf\xC3\xA9\r\nline");
    TB_TEST_EXPECT_UINT(length, ==, 11);
    tb_free(narrow);

    /* A block with no NUL in it is read to its end and no further. */
    narrow = tb_win32_clipboard_narrow(L"abcdef", 3, &length);
    TB_TEST_EXPECT_STRING(narrow, ==, "abc");
    TB_TEST_EXPECT_UINT(length, ==, 3);
    tb_free(narrow);

    narrow = tb_win32_clipboard_narrow(L"", 0, &length);
    TB_TEST_EXPECT_STRING(narrow, ==, "");
    TB_TEST_EXPECT_UINT(length, ==, 0);
    tb_free(narrow);
}

TB_TEST(platform_win32_clipboard, a_surrogate_without_its_partner_is_replaced)
{
    /* A whole pair (U+1F600), then a high half alone, a low half alone, and
     * a high half at the very end. */
    const wchar_t text[] = {0xD83D, 0xDE00, L'a', 0xD83D, L'b', 0xDE00, L'c', 0xD83D, 0};
    size_t length = 0;
    char *const narrow = tb_win32_clipboard_narrow(text, 8, &length);

    TB_TEST_EXPECT_STRING(narrow, ==,
                          "\xF0\x9F\x98\x80"
                          "a\xEF\xBF\xBD"
                          "b\xEF\xBF\xBD"
                          "c\xEF\xBF\xBD");
    TB_TEST_EXPECT_UINT(length, ==, 16);
    tb_free(narrow);
}
