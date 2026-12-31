/* macOS: CFUserNotificationDisplayAlert, which the system shows for a
 * process that has no application object and from any thread, where NSAlert
 * wants both an application and its main thread. CoreFoundation is loaded at
 * run time. */
#include "message_box_macos.h"

#include "../shared/message_box_driver.h"

#include "badger/assert.h"
#include "badger/library.h"

#include <CoreFoundation/CoreFoundation.h>

typedef struct tb_macos_message_box_api
{
    SInt32 (*display)(CFTimeInterval, CFOptionFlags, CFURLRef, CFURLRef, CFURLRef, CFStringRef,
                      CFStringRef, CFStringRef, CFStringRef, CFStringRef, CFOptionFlags *);
    CFStringRef (*string)(CFAllocatorRef, const char *, CFStringEncoding);
    void (*release)(CFTypeRef);
} tb_macos_message_box_api;

static CFStringRef tb_macos_message_text(const tb_macos_message_box_api *api, const char *text)
{
    const CFStringRef made = api->string(NULL, text, kCFStringEncodingUTF8);

    return made != NULL ? made
                        : api->string(NULL, "(text that is not UTF-8)", kCFStringEncodingUTF8);
}

tb_message_box_result tb_macos_message_box(const tb_message_box_desc *desc, double seconds,
                                           tb_message_box_error *error)
{
    static const CFOptionFlags levels[] = {kCFUserNotificationNoteAlertLevel,
                                           kCFUserNotificationCautionAlertLevel,
                                           kCFUserNotificationStopAlertLevel};
    tb_macos_message_box_api api = {0};
    tb_library *foundation = NULL;
    tb_library_error missing = TB_LIBRARY_ERROR_INIT;
    const tb_library_binding bindings[] = {
        {"CFUserNotificationDisplayAlert", (tb_library_function *)&api.display, true},
        {"CFStringCreateWithCString", (tb_library_function *)&api.string, true},
        {"CFRelease", (tb_library_function *)&api.release, true}};
    CFOptionFlags answer = 0;
    tb_message_box_result result = TB_MESSAGE_BOX_SHOWN;

    TB_ASSERT(desc != NULL && desc->title != NULL && desc->message != NULL);
    (void)tb_message_box_fail(error, TB_MESSAGE_BOX_SHOWN, "");
    if (tb_library_open("CoreFoundation.framework/CoreFoundation", TB_LIBRARY_SEARCH_SYSTEM,
                        &foundation, &missing) != TB_LIBRARY_OK ||
        tb_library_bind(foundation, bindings, sizeof(bindings) / sizeof(bindings[0]), &missing) !=
            TB_LIBRARY_OK)
    {
        result = tb_message_box_fail(error, TB_MESSAGE_BOX_UNAVAILABLE, missing.message);
    }
    else
    {
        const CFStringRef title = tb_macos_message_text(&api, desc->title);
        const CFStringRef message = tb_macos_message_text(&api, desc->message);
        if (api.display(seconds, levels[desc->kind], NULL, NULL, NULL, title, message, NULL, NULL,
                        NULL, &answer) != 0)
        {
            result = tb_message_box_fail(error, TB_MESSAGE_BOX_UNAVAILABLE,
                                         "macOS shows no alert here, as in a session with no "
                                         "screen");
        }
        api.release(message);
        api.release(title);
    }
    tb_library_close(foundation);
    return result;
}

/* coverage-off: this box waits for a person to answer it */
tb_message_box_result tb_message_box_show(const tb_message_box_desc *desc,
                                          tb_message_box_error *error)
{
    return tb_macos_message_box(desc, 0.0, error);
}
/* coverage-on */
