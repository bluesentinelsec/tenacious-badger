/* The process's arguments, read from the system as UTF-16 rather than from
 * the C runtime, which converts them to the ANSI code page; its standard
 * streams, read and written, as UTF-16 where they are a console; and its
 * standard streams sent to a file. */
#include "process_arguments.h"

#include "badger/assert.h"

#include <fcntl.h>
#include <io.h>
#include <limits.h>
#include <shellapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The bytes of every argument in UTF-8, terminators included; false when
 * they would not fit in a size_t. */
static bool tb_win32_arguments_size(WCHAR *const *wide, int count, size_t *bytes)
{
    *bytes = 0;
    for (int index = 0; index < count; index++)
    {
        const int length = WideCharToMultiByte(CP_UTF8, 0, wide[index], -1, NULL, 0, NULL, NULL);
        /* coverage-off: every argument converts, with U+FFFD for a lone
         * surrogate, and none is near SIZE_MAX bytes */
        if (length <= 0 || *bytes > SIZE_MAX - (size_t)length)
        {
            return false;
        }
        /* coverage-on */
        *bytes += (size_t)length;
    }
    return true;
}

bool tb_win32_arguments_from(const WCHAR *command_line, tb_arguments *arguments)
{
    WCHAR **wide = NULL;
    int count = 0;
    size_t bytes = 0;
    size_t table = 0;
    unsigned char *storage = NULL;
    const char **values = NULL;
    char *text = NULL;
    bool done = false;

    TB_ASSERT(command_line != NULL);
    TB_ASSERT(arguments != NULL);
    wide = CommandLineToArgvW(command_line, &count);
    /* coverage-off: splitting fails only when the system is out of memory */
    if (wide == NULL || count < 1)
    {
        goto cleanup;
    }
    /* coverage-on */
    table = (size_t)count * sizeof(*values);
    /* coverage-off: as tb_win32_arguments_size() */
    if (!tb_win32_arguments_size(wide, count, &bytes) || bytes > SIZE_MAX - table)
    {
        goto cleanup;
    }
    /* coverage-on */
    storage = (unsigned char *)malloc(table + bytes);
    /* coverage-off: allocation fails only when the system is out of memory */
    if (storage == NULL)
    {
        goto cleanup;
    }
    /* coverage-on */
    /* The table of pointers first, then the text, which needs no alignment. */
    values = (const char **)(void *)storage;
    text = (char *)(storage + table);
    for (int index = 0; index < count; index++)
    {
        const int length =
            WideCharToMultiByte(CP_UTF8, 0, wide[index], -1, text,
                                (int)(bytes > INT_MAX ? INT_MAX : bytes), NULL, NULL);
        values[index] = text;
        text += length;
        bytes -= (size_t)length;
    }
    arguments->count = (size_t)count;
    arguments->values = values;
    arguments->storage = storage;
    storage = NULL;
    done = true;
cleanup:
    free(storage);
    if (wide != NULL)
    {
        (void)LocalFree(wide);
    }
    return done;
}

bool tb_process_get_arguments(int count, char **values, tb_arguments *arguments)
{
    /* main's arguments are required here as on every platform, though they
     * are not read: they are in the ANSI code page, and the command line is
     * read again as UTF-16, as SDL_main does. */
    TB_ASSERT(count >= 1 && values != NULL);
    TB_ASSERT(arguments != NULL);
    return tb_win32_arguments_from(GetCommandLineW(), arguments);
}

void tb_process_release_arguments(tb_arguments *arguments)
{
    TB_ASSERT(arguments != NULL);
    free(arguments->storage);
    arguments->count = 0;
    arguments->values = NULL;
    arguments->storage = NULL;
}

/* The UTF-16 of a UTF-8 path, from malloc; NULL when the text is not UTF-8. */
static WCHAR *tb_win32_output_path(const char *path)
{
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    WCHAR *wide = NULL;

    if (needed <= 0)
    {
        return NULL;
    }
    wide = (WCHAR *)malloc((size_t)needed * sizeof(WCHAR));
    /* coverage-off: allocation fails only when the system is out of memory */
    if (wide == NULL)
    {
        return NULL;
    }
    /* coverage-on */
    (void)MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, needed);
    return wide;
}

/* Without an inherited handle the UCRT gives the stream a sentinel that
 * _dup2 cannot target. Reopening the FILE gives it a real descriptor. */
static int tb_win32_stream_descriptor(FILE *stream)
{
    if (_fileno(stream) < 0)
    {
        FILE *opened = NULL;
        if (_wfreopen_s(&opened, L"NUL", L"w", stream) != 0)
        {
            return -1;
        }
    }
    return _fileno(stream);
}

bool tb_process_write_output_to(const char *path)
{
    WCHAR *wide = NULL;
    HANDLE file = INVALID_HANDLE_VALUE;
    int descriptor = -1;
    int output = -1;
    int error = -1;
    int saved_output = -1;
    bool moved = false;

    TB_ASSERT(path != NULL);
    wide = tb_win32_output_path(path);
    if (wide == NULL)
    {
        goto cleanup;
    }
    file = CreateFileW(wide, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
    {
        goto cleanup;
    }
    /* The C runtime's descriptor owns the handle from here on. */
    descriptor = _open_osfhandle((intptr_t)file, _O_WRONLY | _O_TEXT);
    /* coverage-off: a descriptor is refused only when the runtime has none left */
    if (descriptor < 0)
    {
        (void)CloseHandle(file);
        goto cleanup;
    }
    /* coverage-on */
    output = tb_win32_stream_descriptor(stdout);
    error = tb_win32_stream_descriptor(stderr);
    if (output < 0 || error < 0)
    {
        goto cleanup;
    }
    /* Save stdout until stderr has moved, so a second duplication failure
     * leaves the original output available for diagnostics. */
    saved_output = _dup(output);
    if (saved_output < 0 || _dup2(descriptor, output) != 0)
    {
        goto cleanup;
    }
    if (_dup2(descriptor, error) != 0)
    {
        (void)_dup2(saved_output, output);
        goto cleanup;
    }
    /* The system's standard handles too, which a crash report writes to. */
    (void)SetStdHandle(STD_OUTPUT_HANDLE, (HANDLE)_get_osfhandle(_fileno(stdout)));
    (void)SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(_fileno(stderr)));
    (void)setvbuf(stdout, NULL, _IONBF, 0);
    (void)setvbuf(stderr, NULL, _IONBF, 0);
    moved = true;
cleanup:
    if (saved_output >= 0)
    {
        (void)_close(saved_output);
    }
    if (descriptor >= 0)
    {
        (void)_close(descriptor);
    }
    free(wide);
    return moved;
}

/* UTF-16 units read from a console at a time: each is at most three bytes
 * of UTF-8, and a surrogate pair four. */
#define TB_WIN32_CONSOLE_UNITS 1024

/* The console a standard handle is, or NULL when it is a file or a pipe. */
static HANDLE tb_win32_console(DWORD which)
{
    HANDLE handle = GetStdHandle(which);
    DWORD mode = 0;
    if (handle == NULL || handle == INVALID_HANDLE_VALUE || !GetConsoleMode(handle, &mode))
    {
        return NULL;
    }
    return handle;
}

/* UTF-8 written to a console at a time: as UTF-16, never more units. */
#define TB_WIN32_CONSOLE_BYTES 1024

/* The bytes of `text` that end on a character's boundary, at most `most`. */
static size_t tb_win32_whole_characters(const char *text, size_t length, size_t most)
{
    if (length <= most)
    {
        return length;
    }
    size_t end = most;
    /* Back over continuation bytes, 10xxxxxx, to a character's first byte. */
    while (end > 0 && ((unsigned char)text[end] & 0xC0) == 0x80)
    {
        end -= 1;
    }
    return end == 0 ? most : end;
}

static bool tb_win32_write_console(HANDLE console, const char *bytes, size_t length)
{
    WCHAR wide[TB_WIN32_CONSOLE_BYTES] = {0};
    size_t done = 0;
    while (done < length)
    {
        size_t piece =
            tb_win32_whole_characters(bytes + done, length - done, TB_WIN32_CONSOLE_BYTES);
        int units =
            MultiByteToWideChar(CP_UTF8, 0, bytes + done, (int)piece, wide, TB_WIN32_CONSOLE_BYTES);
        if (units <= 0)
        {
            return false;
        }
        int written = 0;
        while (written < units)
        {
            DWORD wrote = 0;
            if (!WriteConsoleW(console, wide + written, (DWORD)(units - written), &wrote, NULL) ||
                wrote == 0)
            {
                return false;
            }
            written += (int)wrote;
        }
        done += piece;
    }
    return true;
}

static bool tb_win32_write_file(HANDLE file, const char *bytes, size_t length)
{
    size_t done = 0;
    while (done < length)
    {
        size_t left = length - done;
        DWORD wanted = left > MAXDWORD ? MAXDWORD : (DWORD)left;
        DWORD wrote = 0;
        if (!WriteFile(file, bytes + done, wanted, &wrote, NULL))
        {
            return false;
        }
        done += wrote;
    }
    return true;
}

bool tb_process_write(tb_process_stream stream, const void *bytes, size_t length)
{
    TB_ASSERT(bytes != NULL || length == 0);
    DWORD which = stream == TB_PROCESS_ERROR ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE;
    if (length == 0)
    {
        return true;
    }
    HANDLE console = tb_win32_console(which);
    if (console != NULL)
    {
        return tb_win32_write_console(console, (const char *)bytes, length);
    }
    HANDLE handle = GetStdHandle(which);
    /* A process started detached has no stream: what it writes goes nowhere. */
    if (handle == NULL || handle == INVALID_HANDLE_VALUE)
    {
        return true;
    }
    return tb_win32_write_file(handle, (const char *)bytes, length);
}

/* A console's line, as UTF-8 with "\n" for its "\r\n"; Ctrl+Z at its start
 * ends the input. */
static bool tb_win32_read_console(HANDLE console, char *bytes, size_t capacity, size_t *length)
{
    WCHAR wide[TB_WIN32_CONSOLE_UNITS] = {0};
    size_t room = capacity / 3;
    DWORD wanted = (DWORD)(room < TB_WIN32_CONSOLE_UNITS ? room : TB_WIN32_CONSOLE_UNITS);
    DWORD read = 0;
    if (!ReadConsoleW(console, wide, wanted, &read, NULL))
    {
        return false;
    }
    if (read == 0 || wide[0] == 0x1A)
    {
        return true;
    }
    DWORD kept = 0;
    for (DWORD index = 0; index < read; index++)
    {
        bool carriage = wide[index] == L'\r' && index + 1 < read && wide[index + 1] == L'\n';
        if (!carriage)
        {
            wide[kept] = wide[index];
            kept += 1;
        }
    }
    int made = WideCharToMultiByte(CP_UTF8, 0, wide, (int)kept, bytes, (int)capacity, NULL, NULL);
    if (made <= 0)
    {
        return false;
    }
    *length = (size_t)made;
    return true;
}

bool tb_process_read_input(void *bytes, size_t capacity, size_t *length)
{
    TB_ASSERT(bytes != NULL && length != NULL && capacity >= 8);
    *length = 0;
    if (capacity > (size_t)INT_MAX)
    {
        capacity = (size_t)INT_MAX;
    }
    HANDLE console = tb_win32_console(STD_INPUT_HANDLE);
    if (console != NULL)
    {
        return tb_win32_read_console(console, (char *)bytes, capacity, length);
    }
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (input == NULL || input == INVALID_HANDLE_VALUE)
    {
        return true;
    }
    DWORD read = 0;
    DWORD wanted = capacity > MAXDWORD ? MAXDWORD : (DWORD)capacity;
    if (!ReadFile(input, bytes, wanted, &read, NULL))
    {
        /* The writer of a pipe closing it is its end. */
        return GetLastError() == ERROR_BROKEN_PIPE;
    }
    *length = read;
    return true;
}
