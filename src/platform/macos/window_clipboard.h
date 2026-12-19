/* Private to macOS windowing: the clipboard. */
#ifndef TB_MACOS_WINDOW_CLIPBOARD_H
#define TB_MACOS_WINDOW_CLIPBOARD_H

#include "../shared/window.h"

/* The general pasteboard, for tb_window_system::clipboard. */
extern const tb_clipboard_ops tb_cocoa_clipboard_ops;

#endif
