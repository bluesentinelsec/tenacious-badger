/* The text editor demo's documents, without its GUI: a file's text read
 * and written with its line endings kept, the language a file's name says
 * it is in, a tab's title, and every match of a text replaced. It knows
 * nothing of widgets, so that it is tested alone. */
#ifndef TEXT_DOCUMENT_H
#define TEXT_DOCUMENT_H

#include "badger/file.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The largest file the editor opens, in bytes. */
#define TEXT_FILE_LIMIT ((size_t)16 * 1024 * 1024)
/* Bytes of a tab's title, and of a reason a file was not read or written. */
#define TEXT_TITLE_CAPACITY ((size_t)96)
#define TEXT_REASON_CAPACITY ((size_t)160)

/* What a document is written in, for its colors. */
typedef enum text_language
{
    TEXT_LANGUAGE_PLAIN,
    TEXT_LANGUAGE_C,
    TEXT_LANGUAGE_JSON,
    TEXT_LANGUAGE_COUNT
} text_language;

/* The language of a file, by its name's extension: ".c" and ".h" are C,
 * ".json" is JSON, in either case; anything else, or no name, is plain. */
text_language text_language_of(const char *path);

/* What a status bar calls a language: "C", "JSON", "Plain text". */
const char *text_language_name(text_language language);

/* A file's text as the editor holds it. */
typedef struct text_file
{
    char *text;    /* owned; terminated; its lines end in "\n" alone */
    size_t length; /* without the terminator */
    bool crlf;     /* the file's lines ended in "\r\n": written back so */
} text_file;

/* Read a file as text. Its line endings are made "\n", and remembered.
 * False, with the reason written and `file` left zero, for a file that
 * cannot be read, is larger than TEXT_FILE_LIMIT, or is not UTF-8 text.
 * The caller frees `file->text` with text_file_free(). */
bool text_file_read(const char *path, text_file *file, char *reason, size_t reason_capacity);

/* Write text to a file, replacing it in one step, its lines ending as
 * `crlf` says. False, with the reason written, when it cannot be written. */
bool text_file_write(const char *path, const char *text, size_t length, bool crlf, char *reason,
                     size_t reason_capacity);

void text_file_free(text_file *file);

/* A tab's title: the last part of a path, or "untitled N" for a document
 * with none, with a mark before it while it holds changes not saved. */
void text_document_title(const char *path, int32_t number, bool modified, char *title,
                         size_t capacity);

/* How text is looked for. */
typedef struct text_search
{
    bool match_case;
    bool whole_word;
} text_search;

/* How many times a text is found in another, matches that overlap counted
 * once: what Replace All would replace. */
size_t text_count_matches(const char *text, size_t length, const char *needle,
                          const text_search *search);

/* Every match replaced: a new text, terminated, for the caller to free with
 * tb_free(); `replaced` says how many. NULL, and 0, when there is none, or
 * nothing to look for. */
char *text_replace_all(const char *text, size_t length, const char *needle, const char *replacement,
                       const text_search *search, size_t *new_length, size_t *replaced);

#endif
