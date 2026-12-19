/* The text editor demo's interface: documents in tabs, each a text box
 * with a gutter of line numbers and a scroll bar; menus whose accelerators
 * the menu bar answers; a Find bar; file dialogs; and preferences kept
 * between runs. It is built in a GUI it is given, and knows nothing of
 * windows or renderers, so that it is built and driven in a test. */
#ifndef TEXT_EDITOR_APP_H
#define TEXT_EDITOR_APP_H

#include "badger/gui.h"
#include "badger/settings.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct text_editor text_editor;

typedef struct text_editor_options
{
    /* The file its preferences are kept in between runs; NULL keeps none. */
    const char *settings_path;
    /* Where its file dialogs begin; NULL is the process's directory. */
    const char *directory;
    /* The look and the appearance it is drawn in, when a host has settings
     * for them: a text setting of a look's name, and a choice of light and
     * dark. NULL for either makes it a preference of the editor's own. */
    tb_setting *look;
    tb_setting *appearance;
    /* Begin with two documents that show its colors, in place of one empty. */
    bool samples;
} text_editor_options;

/* Build the editor in a GUI's root. The GUI outlives it. */
text_editor *text_editor_create(tb_gui *gui, const text_editor_options *options);
void text_editor_destroy(text_editor *editor);

/* Open a file in a tab, as File > Open does with the path its dialog
 * answers; a file open already is shown. False, with a message shown,
 * when it cannot be read. */
bool text_editor_open_file(text_editor *editor, const char *path);

/* Its documents, by their place among its tabs' slots. */
size_t text_editor_document_count(const text_editor *editor);
/* The slot of the document its commands act on; SIZE_MAX for none. */
size_t text_editor_current(const text_editor *editor);
/* The slot of the nth document, from 0; SIZE_MAX past the last. */
size_t text_editor_document_at(const text_editor *editor, size_t nth);
tb_widget text_editor_text_box(const text_editor *editor, size_t slot);
/* A document's file; "" for one not saved yet. */
const char *text_editor_path(const text_editor *editor, size_t slot);
bool text_editor_modified(const text_editor *editor, size_t slot);

/* A part of it, by name: "dock", "find_bar", "find", "replace",
 * "match_case", "whole_word", "matches", "status", "position", "language",
 * "preferences" (the dialog, while it is shown). None for any other. */
tb_widget text_editor_widget(const text_editor *editor, const char *name);

/* The editor's own settings: "editor.font_size" and the rest. */
tb_settings *text_editor_settings(text_editor *editor);

/* Whether Escape is the editor's now: a dialog, a menu or the Find bar is
 * shown. A host that pauses on Escape leaves it alone then. */
bool text_editor_wants_escape(const text_editor *editor);

#endif
