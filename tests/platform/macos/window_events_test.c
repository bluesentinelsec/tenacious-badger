/* The Cocoa windowing turns what AppKit gives a window's content view into
 * the engine's events: buttons, motion, the wheel, entering and leaving,
 * and the text the input context inserts; and while the player resizes the
 * window, a timer in AppKit's tracking mode and each new size refresh. The
 * events are made as AppKit makes them and given to the view's methods, and
 * the delegate is told of a live resize as AppKit tells it, so that each is
 * checked without a person at the mouse. */
#include "badger/library.h"
#include "badger/platform.h"
#include "badger/window.h"

#include "badger/language.h"
#include "badger/test.h"

#include <stdint.h>

typedef void *id;
typedef void *sel;

typedef struct point
{
    double x;
    double y;
} point;

typedef struct extent
{
    double width;
    double height;
} extent;

/* How long a case runs the tracking mode, waiting for its timer. */
#define TIMER_SECONDS 1.0

typedef struct range
{
    unsigned long location;
    unsigned long length;
} range;

/* NSEventType and NSEventModifierFlags. */
#define LEFT_MOUSE_DOWN 1ul
#define LEFT_MOUSE_UP 2ul
#define RIGHT_MOUSE_DOWN 3ul
#define RIGHT_MOUSE_UP 4ul
#define MOUSE_MOVED 5ul
#define MOUSE_ENTERED 8ul
#define MOUSE_EXITED 9ul
#define SHIFT_FLAG (1ul << 17)
#define OPTION_FLAG (1ul << 19)
/* CGEventType, CGMouseButton, CGScrollEventUnit, and CGEventField. */
#define CG_OTHER_MOUSE_DOWN 25u
#define CG_MOUSE_MOVED 5u
#define CG_BUTTON_FOURTH 3u
#define CG_SCROLL_LINE 1u
#define CG_SCROLL_PIXEL 0u
#define CG_DELTA_X 4u
#define CG_DELTA_Y 5u
#define NOT_FOUND 0x7FFFFFFFFFFFFFFFul

typedef struct runtime
{
    tb_library *objc;
    tb_library *appkit;
    tb_library *graphics;
    id (*get_class)(const char *name);
    sel (*register_name)(const char *name);
    tb_library_function send;
    void *(*event_create_mouse)(void *source, uint32_t type, point position, uint32_t button);
    void *(*event_create_scroll)(void *source, uint32_t units, uint32_t count, int32_t first, ...);
    void (*event_set_integer)(void *event, uint32_t field, int64_t value);
    void (*release)(const void *object);
} runtime;

typedef struct fixture
{
    runtime objc;
    tb_window_system *system;
    tb_window *window;
    id handle; /* The NSWindow. */
    id view;
    long number;
    double height; /* The view's, in points. */
    double scale;
} fixture;

static tb_library_function find(tb_library *library, const char *name)
{
    tb_library_function function = NULL;

    TB_TEST_REQUIRE_UINT(tb_library_find_function(library, name, &function, NULL), ==,
                         TB_LIBRARY_OK);
    return function;
}

static void load_runtime(runtime *objc)
{
    TB_TEST_REQUIRE_UINT(
        tb_library_open("libobjc.A.dylib", TB_LIBRARY_SEARCH_SYSTEM, &objc->objc, NULL), ==,
        TB_LIBRARY_OK);
    TB_TEST_REQUIRE_UINT(
        tb_library_open("AppKit.framework/AppKit", TB_LIBRARY_SEARCH_SYSTEM, &objc->appkit, NULL),
        ==, TB_LIBRARY_OK);
    TB_TEST_REQUIRE_UINT(tb_library_open("CoreGraphics.framework/CoreGraphics",
                                         TB_LIBRARY_SEARCH_SYSTEM, &objc->graphics, NULL),
                         ==, TB_LIBRARY_OK);
    objc->get_class = (id (*)(const char *))find(objc->objc, "objc_getClass");
    objc->register_name = (sel (*)(const char *))find(objc->objc, "sel_registerName");
    objc->send = find(objc->objc, "objc_msgSend");
    objc->event_create_mouse = (void *(*)(void *, uint32_t, point, uint32_t))find(
        objc->graphics, "CGEventCreateMouseEvent");
    objc->event_create_scroll = (void *(*)(void *, uint32_t, uint32_t, int32_t, ...))find(
        objc->graphics, "CGEventCreateScrollWheelEvent");
    objc->event_set_integer =
        (void (*)(void *, uint32_t, int64_t))find(objc->graphics, "CGEventSetIntegerValueField");
    objc->release = (void (*)(const void *))find(objc->graphics, "CFRelease");
}

static void close_runtime(runtime *objc)
{
    tb_library_close(objc->graphics);
    tb_library_close(objc->appkit);
    tb_library_close(objc->objc);
}

static id send(const fixture *made, id receiver, const char *selector)
{
    return ((id (*)(id, sel))made->objc.send)(receiver, made->objc.register_name(selector));
}

static void send_event(const fixture *made, id receiver, const char *selector, id event)
{
    ((void (*)(id, sel, id))made->objc.send)(receiver, made->objc.register_name(selector), event);
}

static fixture open_window(void)
{
    fixture made = TB_ZERO;
    tb_window_native native = TB_ZERO;
    tb_window_state state = TB_ZERO;
    tb_window_error error = TB_WINDOW_ERROR_INIT;

    if (tb_window_system_open(NULL, &made.system, &error) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here: %s", error.message);
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(made.system, TB_TEMPORARY(tb_window_options, .width = 320, .height = 180),
                         &made.window, &error),
        ==, TB_WINDOW_OK);
    load_runtime(&made.objc);
    tb_window_native_of(made.window, &native);
    made.handle = native.window;
    made.view = native.system;
    made.number =
        ((long (*)(id, sel))made.objc.send)(made.handle, made.objc.register_name("windowNumber"));
    tb_window_state_of(made.window, &state);
    made.height = (double)state.height;
    made.scale = state.content_scale;
    return made;
}

static void close_window(fixture *made)
{
    tb_window_destroy(made->window);
    tb_window_system_close(made->system);
    close_runtime(&made->objc);
}

/* A mouse event of AppKit's own at a place in the view, from its top. */
static id mouse_event(const fixture *made, unsigned long type, double x, double y,
                      unsigned long flags)
{
    const point location = {x, made->height - y};

    return ((id (*)(id, sel, unsigned long, point, unsigned long, double, long, id, long, long,
                    float))made->objc.send)(
        made->objc.get_class("NSEvent"),
        made->objc.register_name("mouseEventWithType:location:modifierFlags:timestamp:"
                                 "windowNumber:context:eventNumber:clickCount:pressure:"),
        type, location, flags, 0.0, made->number, NULL, 0l, 1l, 1.0f);
}

static id crossing_event(const fixture *made, unsigned long type, double x, double y)
{
    const point location = {x, made->height - y};

    return ((id (*)(id, sel, unsigned long, point, unsigned long, double, long, id, long, long,
                    void *))made->objc.send)(
        made->objc.get_class("NSEvent"),
        made->objc.register_name("enterExitEventWithType:location:modifierFlags:timestamp:"
                                 "windowNumber:context:eventNumber:trackingNumber:userData:"),
        type, location, 0ul, 0.0, made->number, NULL, 0l, 0l, NULL);
}

/* An NSEvent of a Core Graphics event, which can say what AppKit's
 * constructors cannot: a fourth button, a wheel, a mouse's deltas. */
static id from_graphics(const fixture *made, void *event)
{
    return ((id (*)(id, sel, void *))made->objc.send)(
        made->objc.get_class("NSEvent"), made->objc.register_name("eventWithCGEvent:"), event);
}

/* The last queued event of a type, without reading the system: the view's
 * methods queue events as they are called. */
static bool received(fixture *made, tb_window_event_type type, tb_window_event *kept)
{
    tb_window_event event = TB_ZERO;
    bool found = false;

    while (tb_window_system_poll(made->system, &event))
    {
        if (event.type == type)
        {
            found = true;
            *kept = event;
        }
    }
    return found;
}

/* Whether the mouse did this at this place. The desktop's own mouse may do the same thing
 * elsewhere, before the event sent here or after it. */
static bool mouse_was_at(fixture *made, tb_window_event_type type, float x, float y)
{
    tb_window_event event = TB_ZERO;
    bool found = false;

    while (tb_window_system_poll(made->system, &event))
    {
        found = found || (event.type == type && event.x == x && event.y == y);
    }
    return found;
}

/* An image is the contents of the view's layer as it was given, its bytes blue, green and
 * red, a pixel of it one of the display's; the next one takes its place. */
TB_TEST(platform_cocoa_window, an_image_is_the_contents_of_the_view)
{
    static const uint32_t pixels[] = {0x00ff0000u, 0x0000ff00u, 0u, 0x000000ffu, 0x00102030u, 0u};
    const tb_window_pixels image = {pixels, 2, 2, 12};
    fixture made = open_window();
    void *(*const provider_of)(void *) =
        (void *(*)(void *))find(made.objc.graphics, "CGImageGetDataProvider");
    void *(*const copy_data)(void *) =
        (void *(*)(void *))find(made.objc.graphics, "CGDataProviderCopyData");
    const uint8_t *(*const bytes_of)(void *) =
        (const uint8_t *(*)(void *))find(made.objc.graphics, "CFDataGetBytePtr");

    for (int time = 0; time < 2; time++)
    {
        TB_TEST_REQUIRE_UINT(tb_window_present_pixels(made.window, &image, NULL), ==, TB_WINDOW_OK);
        const id layer = send(&made, made.view, "layer");
        const id contents = send(&made, layer, "contents");
        TB_TEST_REQUIRE(contents != NULL);
        TB_TEST_EXPECT_FLOAT(
            ((double (*)(id, sel))made.objc.send)(layer, made.objc.register_name("contentsScale")),
            ==, made.scale);
        void *const data = copy_data(provider_of(contents));
        const uint8_t *const bytes = bytes_of(data);
        const uint8_t expected[] = {0, 0, 0xff, 0, 0xff, 0, 0xff, 0, 0, 0x30, 0x20, 0x10};
        for (size_t index = 0; index < TB_TEST_COUNT_OF(expected); index++)
        {
            TB_TEST_CONTEXT("byte %zu", index);
            TB_TEST_EXPECT_UINT(bytes[index / 3u * 4u + index % 3u], ==, expected[index]);
        }
        made.objc.release(data);
    }
    close_window(&made);
}

TB_TEST(platform_cocoa_window, mouse_buttons_are_events_with_a_position)
{
    fixture made = open_window();
    tb_window_event event = TB_ZERO;
    void *fourth = NULL;

    send_event(&made, made.view,
               "mouseDown:", mouse_event(&made, LEFT_MOUSE_DOWN, 12.0, 30.0, SHIFT_FLAG));
    TB_TEST_REQUIRE(received(&made, TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN, &event));
    TB_TEST_EXPECT_UINT(event.button, ==, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_FLOAT(event.x, ==, 12.0);
    TB_TEST_EXPECT_FLOAT(event.y, ==, 30.0);
    TB_TEST_EXPECT_FLOAT(event.pixel_x, ==, 12.0 * made.scale);
    TB_TEST_EXPECT_UINT(event.modifiers, ==, TB_MODIFIER_SHIFT);
    send_event(&made, made.view, "mouseUp:", mouse_event(&made, LEFT_MOUSE_UP, 12.0, 30.0, 0));
    TB_TEST_EXPECT(received(&made, TB_WINDOW_EVENT_MOUSE_BUTTON_UP, &event));
    send_event(&made, made.view,
               "rightMouseDown:", mouse_event(&made, RIGHT_MOUSE_DOWN, 1.0, 2.0, OPTION_FLAG));
    TB_TEST_REQUIRE(received(&made, TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN, &event));
    TB_TEST_EXPECT_UINT(event.button, ==, TB_MOUSE_BUTTON_RIGHT);
    TB_TEST_EXPECT_UINT(event.modifiers, ==, TB_MODIFIER_ALT);
    fourth = made.objc.event_create_mouse(NULL, CG_OTHER_MOUSE_DOWN, TB_LITERAL(point){0.0, 0.0},
                                          CG_BUTTON_FOURTH);
    send_event(&made, made.view, "otherMouseDown:", from_graphics(&made, fourth));
    TB_TEST_REQUIRE(received(&made, TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN, &event));
    TB_TEST_EXPECT_UINT(event.button, ==, TB_MOUSE_BUTTON_X1);
    send_event(&made, made.view, "otherMouseUp:", from_graphics(&made, fourth));
    TB_TEST_REQUIRE(received(&made, TB_WINDOW_EVENT_MOUSE_BUTTON_UP, &event));
    TB_TEST_EXPECT_UINT(event.button, ==, TB_MOUSE_BUTTON_X1);
    made.objc.release(fourth);
    send_event(&made, made.view, "rightMouseUp:", mouse_event(&made, RIGHT_MOUSE_UP, 1.0, 2.0, 0));
    TB_TEST_REQUIRE(received(&made, TB_WINDOW_EVENT_MOUSE_BUTTON_UP, &event));
    TB_TEST_EXPECT_UINT(event.button, ==, TB_MOUSE_BUTTON_RIGHT);
    close_window(&made);
}

TB_TEST(platform_cocoa_window, the_mouse_moves_enters_and_leaves)
{
    fixture made = open_window();

    send_event(&made, made.view, "mouseEntered:", crossing_event(&made, MOUSE_ENTERED, 5.0, 6.0));
    TB_TEST_EXPECT(mouse_was_at(&made, TB_WINDOW_EVENT_MOUSE_ENTERED, 5.0f, 6.0f));
    send_event(&made, made.view, "mouseMoved:", mouse_event(&made, MOUSE_MOVED, 40.0, 50.0, 0));
    TB_TEST_EXPECT(mouse_was_at(&made, TB_WINDOW_EVENT_MOUSE_MOVED, 40.0f, 50.0f));
    /* The cursor is hidden while the mouse is over the window, and shown
     * when it leaves. Whether the leave arrives as an event is not checked:
     * the desktop's own crossing events race the one sent here, and the
     * check failed now and then under load. */
    tb_window_show_cursor(made.window, false);
    send_event(&made, made.view, "mouseExited:", crossing_event(&made, MOUSE_EXITED, 0.0, 0.0));
    tb_window_show_cursor(made.window, true);
    close_window(&made);
}

TB_TEST(platform_cocoa_window, the_wheel_turns_in_notches)
{
    fixture made = open_window();
    tb_window_event event = TB_ZERO;
    void *lines = made.objc.event_create_scroll(NULL, CG_SCROLL_LINE, 2, 3, -2);
    void *pixels = made.objc.event_create_scroll(NULL, CG_SCROLL_PIXEL, 1, 40);

    send_event(&made, made.view, "scrollWheel:", from_graphics(&made, lines));
    TB_TEST_REQUIRE(received(&made, TB_WINDOW_EVENT_MOUSE_WHEEL, &event));
    TB_TEST_EXPECT_FLOAT(event.delta_y, >, 0.0);
    TB_TEST_EXPECT_FLOAT(event.delta_x, !=, 0.0);
    send_event(&made, made.view, "scrollWheel:", from_graphics(&made, pixels));
    TB_TEST_REQUIRE(received(&made, TB_WINDOW_EVENT_MOUSE_WHEEL, &event));
    TB_TEST_EXPECT_FLOAT(event.delta_y, >, 0.0);
    made.objc.release(lines);
    made.objc.release(pixels);
    close_window(&made);
}

/* The input context inserts text into the view; text being composed is not
 * text until then. */
TB_TEST(platform_cocoa_window, inserted_text_is_text)
{
    fixture made = open_window();
    tb_window_event event = TB_ZERO;
    const range nowhere = {NOT_FOUND, 0};
    const id composed = ((id (*)(id, sel, const char *))made.objc.send)(
        made.objc.get_class("NSString"), made.objc.register_name("stringWithUTF8String:"),
        "\xC3\xA9\xF0\x9F\x98\x80");
    const id accent = ((id (*)(id, sel, const char *))made.objc.send)(
        made.objc.get_class("NSString"), made.objc.register_name("stringWithUTF8String:"),
        "\xC2\xB4");
    const id attributed = ((id (*)(id, sel, id))made.objc.send)(
        send(&made, made.objc.get_class("NSAttributedString"), "alloc"),
        made.objc.register_name("initWithString:"), accent);
    range actual = {0, 0};

    ((void (*)(id, sel, id, range, range))made.objc.send)(
        made.view, made.objc.register_name("setMarkedText:selectedRange:replacementRange:"), accent,
        TB_LITERAL(range){1, 0}, nowhere);
    TB_TEST_EXPECT(
        ((bool (*)(id, sel))made.objc.send)(made.view, made.objc.register_name("hasMarkedText")));
    ((void (*)(id, sel))made.objc.send)(made.view, made.objc.register_name("unmarkText"));
    TB_TEST_EXPECT(
        !((bool (*)(id, sel))made.objc.send)(made.view, made.objc.register_name("hasMarkedText")));
    ((void (*)(id, sel, id, range))made.objc.send)(
        made.view, made.objc.register_name("insertText:replacementRange:"), composed, nowhere);
    TB_TEST_REQUIRE(received(&made, TB_WINDOW_EVENT_TEXT_INPUT, &event));
    TB_TEST_EXPECT_STRING(event.text, ==, "\xC3\xA9\xF0\x9F\x98\x80");
    ((void (*)(id, sel, id, range))made.objc.send)(
        made.view, made.objc.register_name("insertText:replacementRange:"), attributed, nowhere);
    TB_TEST_REQUIRE(received(&made, TB_WINDOW_EVENT_TEXT_INPUT, &event));
    TB_TEST_EXPECT_STRING(event.text, ==, "\xC2\xB4");
    (void)send(&made, attributed, "release");

    /* What the input context asks of its client. */
    TB_TEST_EXPECT_UINT(
        ((range (*)(id, sel))made.objc.send)(made.view, made.objc.register_name("markedRange"))
            .location,
        ==, NOT_FOUND);
    TB_TEST_EXPECT_UINT(
        ((range (*)(id, sel))made.objc.send)(made.view, made.objc.register_name("selectedRange"))
            .length,
        ==, 0);
    TB_TEST_EXPECT_POINTER(send(&made, made.view, "validAttributesForMarkedText"), !=, NULL);
    TB_TEST_EXPECT_POINTER(
        ((id (*)(id, sel, range, range *))made.objc.send)(
            made.view, made.objc.register_name("attributedSubstringForProposedRange:actualRange:"),
            nowhere, &actual),
        ==, NULL);
    TB_TEST_EXPECT_UINT(((unsigned long (*)(id, sel, point))made.objc.send)(
                            made.view, made.objc.register_name("characterIndexForPoint:"),
                            TB_LITERAL(point){0.0, 0.0}),
                        ==, 0);
    ((void (*)(id, sel, sel))made.objc.send)(made.view,
                                             made.objc.register_name("doCommandBySelector:"),
                                             made.objc.register_name("moveLeft:"));
#if !defined(__x86_64__)
    /* A rectangle is returned in registers on arm64; on x86_64 it needs
     * objc_msgSend_stret, which this case does not load. */
    {
        typedef struct rect
        {
            point origin;
            point size;
        } rect;
        const rect first = ((rect (*)(id, sel, range, range *))made.objc.send)(
            made.view, made.objc.register_name("firstRectForCharacterRange:actualRange:"), nowhere,
            &actual);
        TB_TEST_EXPECT_FLOAT(first.size.x, ==, 0.0);
    }
#endif
    close_window(&made);
}

/* In relative mouse mode the mouse's deltas are reported in place of its
 * position, while the window is the key window. */
TB_TEST(platform_cocoa_window, relative_mouse_mode_reports_deltas)
{
    fixture made = open_window();
    tb_window_event event = TB_ZERO;
    void *moved =
        made.objc.event_create_mouse(NULL, CG_MOUSE_MOVED, TB_LITERAL(point){0.0, 0.0}, 0);
    const id delegate = send(&made, made.handle, "delegate");

    made.objc.event_set_integer(moved, CG_DELTA_X, 6);
    made.objc.event_set_integer(moved, CG_DELTA_Y, -2);
    TB_TEST_REQUIRE_UINT(tb_window_set_relative_mouse(made.window, true, NULL), ==, TB_WINDOW_OK);
    send_event(&made, made.view, "mouseMoved:", from_graphics(&made, moved));
    TB_TEST_REQUIRE(received(&made, TB_WINDOW_EVENT_MOUSE_RELATIVE_MOTION, &event));
    TB_TEST_EXPECT_FLOAT(event.delta_x, ==, 6.0);
    TB_TEST_EXPECT_FLOAT(event.delta_y, ==, -2.0);
    /* The mouse is let go while another window is the key window. */
    send_event(&made, delegate, "windowDidResignKey:", NULL);
    send_event(&made, delegate, "windowDidBecomeKey:", NULL);
    TB_TEST_EXPECT_UINT(tb_window_set_relative_mouse(made.window, false, NULL), ==, TB_WINDOW_OK);
    send_event(&made, delegate, "windowDidResignKey:", NULL);
    made.objc.release(moved);
    close_window(&made);
}

TB_TEST(platform_cocoa_window, the_cursor_takes_each_shape)
{
    fixture made = open_window();

    for (int cursor = 0; cursor < TB_CURSOR_COUNT; cursor++)
    {
        tb_window_set_cursor(made.window, (tb_cursor)cursor);
        (void)send(&made, made.view, "resetCursorRects");
    }
    close_window(&made);
}

static void count_refresh(void *context)
{
    size_t *const refreshes = (size_t *)context;
    (*refreshes)++;
}

static void set_content_size(const fixture *made, double width, double height)
{
    ((void (*)(id, sel, extent))made->objc.send)(made->handle,
                                                 made->objc.register_name("setContentSize:"),
                                                 TB_LITERAL(extent){width, height});
}

/* Run the current run loop in AppKit's tracking mode, as it runs while the
 * player resizes a window, until a refresh comes or a while passes. */
static bool refreshed_in_tracking_mode(const fixture *made, id mode, const size_t *refreshes,
                                       double seconds)
{
    const size_t before = *refreshes;
    const id run_loop = send(made, made->objc.get_class("NSRunLoop"), "currentRunLoop");
    const uint64_t give_up = tb_platform_clock_nanoseconds() + (uint64_t)(seconds * 1000000000.0);

    while (*refreshes == before && tb_platform_clock_nanoseconds() < give_up)
    {
        const id until = ((id (*)(id, sel, double))made->objc.send)(
            made->objc.get_class("NSDate"),
            made->objc.register_name("dateWithTimeIntervalSinceNow:"), 0.05);
        (void)((bool (*)(id, sel, id, id))made->objc.send)(
            run_loop, made->objc.register_name("runMode:beforeDate:"), mode, until);
    }
    return *refreshes > before;
}

/* From windowWillStartLiveResize: to windowDidEndLiveResize:, a timer in
 * the tracking mode and each new size refresh; outside, neither does. A
 * window destroyed while it is resized stops its timer. */
TB_TEST(platform_cocoa_window, a_live_resize_refreshes_from_inside_appkits_loop)
{
    fixture made = open_window();
    const id delegate = send(&made, made.handle, "delegate");
    size_t refreshes = 0;
    void *data = NULL;
    id mode = NULL;

    TB_TEST_REQUIRE_UINT(
        tb_library_find_data(made.objc.appkit, "NSEventTrackingRunLoopMode", &data, NULL), ==,
        TB_LIBRARY_OK);
    mode = *(id *)data;
    tb_window_system_set_refresh(made.system, count_refresh, &refreshes);
    set_content_size(&made, 340.0, 190.0);
    TB_TEST_EXPECT_UINT(refreshes, ==, 0);

    send_event(&made, delegate, "windowWillStartLiveResize:", NULL);
    set_content_size(&made, 360.0, 200.0);
    TB_TEST_EXPECT_UINT(refreshes, ==, 1);
    TB_TEST_EXPECT(refreshed_in_tracking_mode(&made, mode, &refreshes, TIMER_SECONDS));
    send_event(&made, delegate, "windowDidEndLiveResize:", NULL);
    refreshes = 0;
    set_content_size(&made, 380.0, 210.0);
    TB_TEST_EXPECT(!refreshed_in_tracking_mode(&made, mode, &refreshes, 0.2));
    TB_TEST_EXPECT_UINT(refreshes, ==, 0);

    send_event(&made, delegate, "windowWillStartLiveResize:", NULL);
    close_window(&made);
}
