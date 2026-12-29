# Windows and displays

`window.h` is the platform interface for the window a game draws into, the
displays it may fill, and the events the system sends it. Every desktop
platform implements it; any other platform's build reports it as not
implemented.

| Platform | Windowing | How it is reached |
| --- | --- | --- |
| Windows | Win32, per-monitor DPI aware, the process's default too | user32 and gdi32, which the toolchain links by default; shcore loaded at run time |
| Linux and Steam Deck | Wayland where a compositor runs, else X11 | `libwayland-client.so.0`, `libX11.so.6` and `libXrandr.so.2`, loaded at run time; `libwayland-cursor.so.0`, `libxkbcommon.so.0`, `libXi.so.6` and `libXfixes.so.3` too, where they are, for the mouse, text and the clipboard |
| macOS | Cocoa | `libobjc.A.dylib`, AppKit and CoreGraphics, loaded at run time |

A machine without the libraries, or without a display server, gets
`TB_WINDOW_UNAVAILABLE` from `tb_window_system_open()`: a capability that is
missing, never a crash. A program can ask for a backend: X11 under a Wayland
desktop runs through Xwayland, for instance.

## Modes

| Mode | Windows | Linux | macOS |
| --- | --- | --- | --- |
| Windowed | A framed window, centered on its display | Framed; centered on X11, placed by the compositor on Wayland | Framed, centered |
| Borderless | A frameless window covering its display | Fullscreen as the compositor or window manager does it | A frameless window above the menu bar, with the Dock and menu bar hidden |
| Fullscreen | The display in the game's own resolution and refresh rate, given back while the player is in another program | Borderless | Borderless |

Exclusive fullscreen of a game's own resolution is a Windows capability: on
the other platforms a window asked for it is borderless, and its state says
so. Modes, displays and sizes change at any time with `tb_window_configure()`.
The game loop switches a window between windowed and borderless when the
player presses Alt+Enter, or Control+Command+F on a Mac
([The game loop](game-loop.md#switching-to-fullscreen)); on Windows, a key
pressed with Alt is never a menu's, so it does not beep.

Known gaps, each a Wayland limitation or work for later:

- A Wayland client cannot place its windows, so a new window is wherever the
  compositor puts it.
- Wayland windows have decorations only where the compositor offers
  xdg-decoration; GNOME does not, so a windowed `badger` there has no frame.
- Wayland scale is the integer scale of the outputs a window is on;
  fractional scales arrive with `wp_fractional_scale_v1`.
- Wayland reports no minimizing.
- X11 reports no refresh rate.
- Linux has no system dialog to ask a question with, so `tb_window_confirm()`
  is unavailable there until the engine's interface draws its own.

## Showing an image

`tb_window_present_pixels()` shows an image that the processor drew, with no
graphics API: GDI on Windows, `XPutImage()` on X11, shared memory
(`wl_shm`) on Wayland, and a layer's contents on macOS. A pixel is 4 bytes,
blue first, and one of the image is one of the window: draw at the state's
`pixel_width` and `pixel_height`, and again after a resize. It is not timed to
the display, so a program that shows many images a second paces itself, as the
[game loop](game-loop.md) does. An X server whose screen has fewer than 8 bits
of a color is the one that cannot, and the call says so.

## Sizes and scale

A window's size is in logical units; its pixels are that size times its
display's content scale. A renderer renders at the pixels, and an interface
lays itself out in logical units, so text is as large on a 4K monitor at 200%
as on a 1080p one at 100%. Moving a window to a display of another scale
sends `TB_WINDOW_EVENT_SCALE_CHANGED` with the new pixels.

Where in its pixels an app draws is the [display policy's](display.md):
a game's design resolution is fitted to the window's pixels, kept whole
between bars or expanded, whatever the window's size and shape. The window
itself is not resized or placed by it.

Each display reports its physical size where the system knows it. The Steam
Deck reports a scale of 1 for a 7-inch 1280x800 screen, so an interface that
uses only the scale would be small there; the physical size lets it be
readable at arm's length.

A window given no size is the largest 16:9 size up to 1280 by 720 that fits in
85% of its display's usable area. A display index that no display has, as a
settings file may name a monitor since unplugged, is the primary display.

## Limits on resizing

A windowed window's options give the least size the player may drag it to,
`min_width` and `min_height` in logical units, and an aspect it keeps while
dragged, `aspect_width` to `aspect_height`, such as 16 to 9. A minimum of 0
is the engine's least, 64 units; an aspect of 0 is any aspect, the default.
A game opts into an aspect: one designed for 16:9 sets it, and a tool that
lays itself out at any size leaves it free. The engine's settings give
them from `display.window_min_width` and `display.window_min_height`, 640 by
360 by default, and `display.window_aspect_width` and
`display.window_aspect_height` ([Settings](settings.md#display)).

The windowed size a window is created or configured with is fitted to them:
raised to the least size, unless the display's usable area is smaller, and,
with an aspect, given the height that its width calls for, or less where the
display is not tall enough. Both apply only to windowed mode; a borderless
or fullscreen window fills its display whatever its aspect.

| | Least size | Aspect |
| --- | --- | --- |
| Windows | `WM_GETMINMAXINFO`, the frame around the least client area at the window's DPI | `WM_SIZING`: the dragged edge moves to keep the client area's aspect, and the edge beside it follows |
| X11 | `PMinSize` of `WM_NORMAL_HINTS`, in pixels at Xft.dpi | `PAspect`, the same minimum and maximum aspect |
| Wayland | `xdg_toplevel.set_min_size` | None: unavailable |
| macOS | `contentMinSize` | `contentAspectRatio` |

xdg-shell has no hint of an aspect, so a Wayland window is sized freely above
its least size: an unavailable capability, which `tb_window_state`'s
`aspect_locked` reports as false. A game that needs its aspect on Wayland
keeps it within the window, letterboxing what it draws. Windows and
X11 window managers may still give a window a size of another aspect when it
is maximized or tiled.

## Live resizing

While the player drags a window's border, the picture follows at the new
size. Windows and macOS make that harder: during the drag they hold the
thread in a loop of their own, inside `tb_window_system_poll()`, which
returns only when the player lets go. A program sets a refresh with
`tb_window_system_set_refresh()`, and the window system calls it from inside
that loop, at each new size and about once a frame between, to run a frame
of the program's own. The game loop sets one for itself
([The game loop](game-loop.md#while-the-window-is-dragged)); a program with
a loop of its own may set one, or none, and then its picture stands still
while the player drags.

| | The system's loop | The refresh |
| --- | --- | --- |
| Windows | `DefWindowProc()`'s, from `WM_ENTERSIZEMOVE` to `WM_EXITSIZEMOVE` while the border or title bar is dragged, and from `WM_ENTERMENULOOP` to `WM_EXITMENULOOP` while the system menu is open | A `SetTimer()` timer for as long as the loop runs, and each `WM_SIZE` |
| macOS | AppKit's tracking loop, in `NSEventTrackingRunLoopMode`, from the delegate's `windowWillStartLiveResize:` to `windowDidEndLiveResize:` | An `NSTimer` in that mode, at 120 Hz, and each `windowDidResize:` |
| X11 | None: resizes arrive as `ConfigureNotify` events between frames | Never called |
| Wayland | None. Between frames the client acknowledges each `xdg_surface.configure` and commits a buffer with the accepted geometry. An activation change that repeats an older floating size preserves a newer client resize. | Never called |

Calls never nest. Inside a refresh, `tb_window_system_poll()` returns the
events queued without reading the system's messages, and
`tb_window_system_wait()` returns at once; a refresh that falls due inside
one is dropped. A minimized window's size messages call no refresh.

D3D12 swap chains show their images unscaled (`DXGI_SCALING_NONE`), from the
window's top-left corner, so a frame drawn before the renderer resized its
images to the window is never stretched: what it leaves uncovered is the
window's black, until the next frame, which the renderer draws at the new
size.

## Events

`tb_window_system_poll()` reads what the system sent and returns it as events:
close requests, which leave the window open for the game to decide; resizes
and scale changes; focus; minimizing; display changes; keys; the mouse; and
text. Keys are named by their place on the keyboard, whatever its layout,
with the system's own code alongside for keys `tb_key` does not name, and
the modifiers held; the full key set arrives with the input module.

`tb_window_system_wait()` blocks until a message comes, and another thread
ends the wait with `tb_window_system_wake()`.

## The mouse and text

A window reports the mouse's buttons (left, right, middle, and the two side
buttons), its motion, its wheel, and its entering and leaving. Each position
is from the client area's top-left corner, in logical units and in pixels,
whichever the system reads it in: Windows and X11 read pixels, Wayland and
macOS logical units. While a button is down the window holds the mouse, so a
drag that leaves it still reports. The wheel's turn is in notches, with
fractions from a wheel or touchpad of finer resolution; positive `delta_y`
scrolls up.

Typed text comes as `TB_WINDOW_EVENT_TEXT_INPUT`, apart from keys, in UTF-8
that the system composed: a dead key and the letter after it are one
character. Control characters (Backspace, Enter, Tab, Escape) are keys and
never text.

| | Windows | X11 | Wayland | macOS |
| --- | --- | --- | --- | --- |
| Mouse | Window messages | Core events | `wl_pointer` | The content view's mouse events |
| Wheel | `WM_MOUSEWHEEL`, in 120ths of a notch | Buttons 4 to 7, whole notches | `axis_value120`, else the axis distance | Scrolling deltas; a touchpad's in points |
| Relative motion | Raw Input, unaccelerated | XInput2 raw motion, unaccelerated | `zwp_relative_pointer_v1`, unaccelerated | The events' deltas, accelerated by the system |
| Holding the mouse | `ClipCursor` while focused | A pointer grab while focused | `zwp_locked_pointer_v1` | `CGAssociateMouseAndMouseCursorPosition` while key |
| Cursor shapes | The system's cursors | The cursor font, which a theme draws | `wp_cursor_shape_v1`, else the cursor theme | `NSCursor` |
| Text | `WM_CHAR`, surrogate pairs joined | The X input method (`Xutf8LookupString`) | xkbcommon's keymap and compose sequences | The input context, through `NSTextInputClient` |

Relative mouse mode, for a first-person camera, is turned on with
`tb_window_set_relative_mouse()`: the cursor is hidden and held in the
window, and `TB_WINDOW_EVENT_MOUSE_RELATIVE_MOTION` replaces
`TB_WINDOW_EVENT_MOUSE_MOVED`. The system lets the cursor go while the player
is in another window. A Wayland compositor without the relative-pointer and
pointer-constraints protocols, or a seat without a mouse, has no such mode:
the call says it is unavailable. `tb_window_set_cursor()` and
`tb_window_show_cursor()` set the cursor over the client area.

On Wayland, repeatable keys follow the compositor's repeat rate and delay.
A repeated key-down carries the repeat flag and emits text using the current
modifiers. Releasing the key or losing keyboard focus stops the repeat.

Known gaps:

- Input method editors' compositions (Chinese, Japanese, Korean) are not
  reported as they are composed; their committed text arrives as text.
- X11's wheel is in whole notches; XInput2's smooth scrolling is not read.
- Wayland's theme cursors, without `wp_cursor_shape_v1`, are drawn at 24
  units in the default theme, not scaled to the display.

## The clipboard

A window system reaches the system's clipboard: what Copy puts and Paste
takes in every program. Four functions are the whole of it, and they are
the primitive layer: each does one thing and reports what happened.

| Function | What it does |
| --- | --- |
| `tb_clipboard_write()` | Puts content on the clipboard, in one format or several, in place of what it held; nothing empties it |
| `tb_clipboard_read()` | Takes a copy of the content in a format, allocated for the caller, with a NUL after it |
| `tb_clipboard_query()` | Says whether a format is there, without fetching it: what an Edit menu asks to offer Paste |
| `tb_clipboard_change_count()` | A number that is another once the content changed: how a program tells that another program copied |

```c
const tb_clipboard_item item = {TB_CLIPBOARD_TEXT, "copied", 6};
void *text = NULL;
size_t length = 0;

(void)tb_clipboard_write(system, TB_CLIPBOARD_SYSTEM, &item, 1);
if (tb_clipboard_read(system, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &text, &length) ==
    TB_CLIPBOARD_OK)
{
    insert(text, length);
    tb_free(text);
}
```

The productivity layer over them is the GUI's: `tb_gui_use_system_clipboard()`
gives a GUI a window system's clipboard for the Cut, Copy and Paste of every
text widget, with the GUI's own clipboard as the fallback
([The GUI](gui.md#the-clipboard)). The functions need a window system and
no window.

**A format is a name.** What a clipboard holds is offered in one format or
several, each named by a string, a MIME type. Two names are translated to
what each system's programs exchange; any other is a format of the
program's own, exchanged with programs that know its name. A new kind of
content, a list of files or styled text, is a new name, not a new function.

| Format | Windows | macOS | X11 and Wayland |
| --- | --- | --- | --- |
| `TB_CLIPBOARD_TEXT` | `CF_UNICODETEXT`, converted to and from UTF-8 | `public.utf8-plain-text` | `UTF8_STRING`, `text/plain;charset=utf-8`, `text/plain`, `STRING` (Latin-1, converted), `TEXT`: offered under all of them, asked for by the best the other program has |
| `TB_CLIPBOARD_PNG` | The format registered as `PNG` | `public.png` | `image/png` |
| Any other name | The format registered by that name | The pasteboard type of that name | The target, or MIME type, of that name |

Text is UTF-8 with no NUL inside it. Its line endings are left as they were
given, both ways: a Windows program usually puts `\r\n`, and the GUI's
Paste makes them `\n`.

**The result says which of several things happened**, and
`tb_clipboard_result_name()` names it:

| Result | Meaning |
| --- | --- |
| `TB_CLIPBOARD_OK` | Done; for a query, the format is there |
| `TB_CLIPBOARD_EMPTY` | The clipboard holds nothing |
| `TB_CLIPBOARD_NO_FORMAT` | It holds something, in no format that was asked for: an image, where text was |
| `TB_CLIPBOARD_INVALID` | A name that is no format's, a format given twice, or text that is not UTF-8 or holds a NUL |
| `TB_CLIPBOARD_TOO_LARGE` | More than the system exchanges: a gibibyte on X11 and Wayland, what Windows has memory for |
| `TB_CLIPBOARD_UNAVAILABLE` | The window system has no such clipboard: a capability, not a fault |
| `TB_CLIPBOARD_BUSY` | Another program holds the clipboard open, on Windows: try again |
| `TB_CLIPBOARD_TIMED_OUT` | The program that holds the content did not answer, on X11 and Wayland |
| `TB_CLIPBOARD_OS_ERROR` | The system refused |

**Who holds the content** differs, and with it what each platform cannot
do:

| | How | What it cannot do |
| --- | --- | --- |
| Windows | `OpenClipboard()` for the window system's hidden window, tried for a tenth of a second while another program has the clipboard open, then busy. Windows takes each block of memory over, so the content outlives the program. The count is `GetClipboardSequenceNumber()` | No primary selection. A format's bytes are kept in blocks whose size Windows may round up, and never of no bytes: a format of the program's own should carry its length. Text ends at its first NUL |
| macOS | `NSPasteboard`'s general pasteboard, through the Objective-C runtime; the pasteboard server takes a copy, which outlives the program. The count is its `changeCount` | No primary selection |
| X11 | ICCCM selections, `CLIPBOARD` and `PRIMARY`, owned by a hidden window. The content stays with the program: its window system answers `SelectionRequest` from its pump, `TARGETS` and each target. Reading asks the owner and waits for `SelectionNotify`, pumping the other events meanwhile, a second at most without progress. Content larger than a request holds is sent and received in parts (INCR). The count comes from XFixes (`libXfixes.so.3`), else from who the owner is | The content goes when the window system closes, unless a clipboard manager runs: the manager is then asked to take it over (`SAVE_TARGETS` of `CLIPBOARD_MANAGER`), for three seconds at most. A program must keep pumping to be pasted from. `MULTIPLE` is not answered |
| Wayland | The core protocol's data device: a `wl_data_source` offers the MIME types, with the serial of the last key or mouse button; a `wl_data_offer` is read through a pipe, without holding the thread, a second at most without progress | Unavailable where the compositor has no `wl_data_device_manager` or no seat, and for copying before the program has had any input. A program without the keyboard is told nothing and finds the clipboard empty. The content goes with the program, unless a clipboard manager took a copy. No primary selection yet ([#678](https://github.com/bluesentinelsec/tenacious-badger/issues/678)) |

What other programs exchange under names of their own on each system, a
list of files and styled text, is not translated yet
([#681](https://github.com/bluesentinelsec/tenacious-badger/issues/681)).

`tb_clipboard_read()` on X11 and Wayland reads the window system's
messages while it waits for the other program, so events may be queued by
it; they come from `tb_window_system_poll()` as ever. A change made by
another program is counted at once on Windows and macOS, and on X11 and
Wayland when `tb_window_system_poll()` has read the system's message about
it.

## Threading

Every function but `tb_window_system_wake()` belongs to the thread that opened
the window system, which on macOS must be the main thread.

## Testing

The window tests run every case on each windowing that opens. Live resizing
is tested with a window system whose backend holds the thread for a number
of refreshes, as a drag does, on every platform; on Windows by sending the
window the messages of a drag; on macOS by calling the delegate's
live-resize methods and running the tracking mode's timers; and on D3D12 by
resizing a swap chain, and a renderer's window, many times in a row. CI's Linux
coverage job starts an X server (Xvfb) and a Wayland compositor (Weston,
headless) so that both backends are run; the Windows and macOS runners have
displays of their own. On Windows the message handling is also tested by
sending a window the messages Windows would; on X11 by sending the window
events through the X server; and on macOS by giving the content view events
made as AppKit makes them. Raw Input, which Windows sends only to the window
in front, and the Wayland seat, which the headless compositor lacks, are
tested through the functions that translate them.

The clipboard's rules are tested with no window and no clipboard of the
machine's: the front with a backend of the test's own; the names text goes
by, the store of what a program offers, and the assembly of content that
comes in parts, which are standard C, on every platform; Windows' text with
a surrogate that lost its partner; and the pipes of Wayland's clipboard,
between two threads, on Linux. The real clipboard is tested on every
windowing that opens, and on X11 between two connections, one on a thread
of its own, both ways, with content large enough to go in parts. Those
cases change the clipboard of whoever is logged in, so they run only where
`CI` is set, or where a developer sets `TB_TEST_CLIPBOARD`; they put back
the text that was there, and take turns across test programs. CI's Wayland
compositor has no seat, so Wayland's data device is tested there only as
unavailable
([#679](https://github.com/bluesentinelsec/tenacious-badger/issues/679)).
