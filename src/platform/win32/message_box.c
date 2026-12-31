/* Windows: MessageBoxW, from user32, which is loaded when a box is shown, so
 * that a program that shows none holds nothing of windows. */
#include "../shared/message_box_driver.h"

#include "badger/assert.h"
#include "badger/library.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/utf8.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct tb_win32_message_box_api
{
    int(WINAPI *message_box)(HWND, LPCWSTR, LPCWSTR, UINT);
    HWINSTA(WINAPI *station)(void);
    BOOL(WINAPI *information)(HANDLE, int, PVOID, DWORD, LPDWORD);
} tb_win32_message_box_api;

/* A string of the system's, tb_free()'d by the caller; what is not UTF-8 is
 * said to be so. */
static wchar_t *tb_win32_message_text(const char *text)
{
    size_t length = tb_str_length(text);
    size_t units = 0;

    if (!tb_utf8_to_utf16(text, length, NULL, 0, &units))
    {
        text = "(text that is not UTF-8)";
        length = tb_str_length(text);
        (void)tb_utf8_to_utf16(text, length, NULL, 0, &units);
    }
    wchar_t *const wide = (wchar_t *)tb_calloc(units + 1, sizeof(wchar_t));
    (void)tb_utf8_to_utf16(text, length, (uint16_t *)wide, units, &units);
    return wide;
}

/* A service's window station has no screen: a box there waits for ever. */
static bool tb_win32_is_seen(const tb_win32_message_box_api *api)
{
    USEROBJECTFLAGS flags = {0};
    DWORD needed = 0;

    return !api->information(api->station(), UOI_FLAGS, &flags, sizeof(flags), &needed) ||
           (flags.dwFlags & WSF_VISIBLE) != 0;
}

tb_message_box_result tb_message_box_show(const tb_message_box_desc *desc,
                                          tb_message_box_error *error)
{
    static const UINT icons[] = {MB_ICONINFORMATION, MB_ICONWARNING, MB_ICONERROR};
    tb_win32_message_box_api api = {0};
    tb_library *user = NULL;
    tb_library_error missing = TB_LIBRARY_ERROR_INIT;
    const tb_library_binding bindings[] = {
        {"MessageBoxW", (tb_library_function *)&api.message_box, true},
        {"GetProcessWindowStation", (tb_library_function *)&api.station, true},
        {"GetUserObjectInformationW", (tb_library_function *)&api.information, true}};
    tb_message_box_result result = TB_MESSAGE_BOX_SHOWN;

    TB_ASSERT(desc != NULL && desc->title != NULL && desc->message != NULL);
    (void)tb_message_box_fail(error, TB_MESSAGE_BOX_SHOWN, "");
    if (tb_library_open("user32.dll", TB_LIBRARY_SEARCH_SYSTEM, &user, &missing) != TB_LIBRARY_OK ||
        tb_library_bind(user, bindings, sizeof(bindings) / sizeof(bindings[0]), &missing) !=
            TB_LIBRARY_OK ||
        api.message_box == NULL || api.station == NULL || api.information == NULL)
    {
        result = tb_message_box_fail(error, TB_MESSAGE_BOX_UNAVAILABLE, missing.message);
    }
    else if (!tb_win32_is_seen(&api))
    {
        result = tb_message_box_fail(error, TB_MESSAGE_BOX_UNAVAILABLE,
                                     "the program runs where no user sees it, as a service does");
    }
    else
    {
        wchar_t *const title = tb_win32_message_text(desc->title);
        wchar_t *const message = tb_win32_message_text(desc->message);
        if (api.message_box(NULL, message, title, MB_OK | MB_SETFOREGROUND | icons[desc->kind]) ==
            0)
        {
            result = tb_message_box_fail(error, TB_MESSAGE_BOX_FAILED, "Windows showed no box");
        }
        tb_free(message);
        tb_free(title);
    }
    tb_library_close(user);
    return result;
}
