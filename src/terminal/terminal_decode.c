/* The decoder of what terminals send. It knows the C0 control keys, UTF-8,
 * Escape as Alt, the CSI and SS3 sequences of xterm, the Linux console's
 * function keys, the CSI u form of kitty and fixterms, SGR mouse reports,
 * focus reports and bracketed paste. */
#include "terminal_decode.h"

#include "badger/assert.h"
#include "badger/utf8.h"

#include <string.h>

#define TB_DECODE_ESCAPE 0x1Bu
#define TB_DECODE_DELETE 0x7Fu
#define TB_DECODE_REPLACEMENT 0xFFFDu

/* The most parameters of a sequence that are read; later ones are ignored. */
#define TB_DECODE_PARAMETERS 4

/* What ends a bracketed paste. */
static const char tb_decode_paste_end[] = "\x1b[201~";
#define TB_DECODE_PASTE_END_LENGTH (sizeof(tb_decode_paste_end) - 1)

/* The paste's start and end, as numbers of a CSI ~ sequence. */
#define TB_DECODE_PASTE_START_CODE 200u
#define TB_DECODE_PASTE_END_CODE 201u

/* Bits of an SGR mouse report's first parameter. */
#define TB_DECODE_MOUSE_BUTTONS 3u
#define TB_DECODE_MOUSE_SHIFT 4u
#define TB_DECODE_MOUSE_ALT 8u
#define TB_DECODE_MOUSE_CONTROL 16u
#define TB_DECODE_MOUSE_MOTION 32u
#define TB_DECODE_MOUSE_WHEEL 64u

typedef enum tb_decode_outcome
{
    TB_DECODE_EVENT,      /* An event, of `used` bytes. */
    TB_DECODE_NOTHING,    /* `used` bytes that mean nothing to a program. */
    TB_DECODE_INCOMPLETE, /* The bytes stop before their end. */
    TB_DECODE_PASTE_START /* `used` bytes that start a bracketed paste. */
} tb_decode_outcome;

/* The parameters of a CSI sequence: its private marker, if any, and up to
 * TB_DECODE_PARAMETERS numbers, the first part of each where parts are
 * separated by ':'. A number that is absent is 0. */
typedef struct tb_decode_csi
{
    unsigned char marker;
    uint32_t values[TB_DECODE_PARAMETERS];
    size_t count;
    unsigned char final;
} tb_decode_csi;

void tb_terminal_decoder_init(tb_terminal_decoder *decoder, const tb_allocator *allocator)
{
    TB_ASSERT(decoder != NULL);
    *decoder = TB_LITERAL(tb_terminal_decoder) TB_ZERO;
    decoder->paste = TB_ARRAY_CREATE(allocator, char);
}

void tb_terminal_decoder_release(tb_terminal_decoder *decoder)
{
    TB_ASSERT(decoder != NULL);
    tb_array_destroy(decoder->paste);
    *decoder = TB_LITERAL(tb_terminal_decoder) TB_ZERO;
}

static void tb_decode_key(tb_terminal_event *event, tb_terminal_key key, uint32_t modifiers)
{
    *event = TB_LITERAL(tb_terminal_event) TB_ZERO;
    event->type = TB_TERMINAL_EVENT_KEY;
    event->key = key;
    event->modifiers = modifiers;
}

static void tb_decode_character(tb_terminal_event *event, uint32_t scalar, uint32_t modifiers)
{
    tb_decode_key(event, TB_TERMINAL_KEY_CHARACTER, modifiers);
    if (tb_utf8_encoded_size(scalar) == 0)
    {
        scalar = TB_DECODE_REPLACEMENT;
    }
    event->scalar = scalar;
    (void)tb_utf8_encode(scalar, event->text, sizeof(event->text) - 1);
}

/* The modifiers of xterm's parameter: 1 plus a bit each for Shift, Alt,
 * Control and Meta, which is taken as Alt. */
static uint32_t tb_decode_modifiers(uint32_t parameter)
{
    uint32_t modifiers = 0;
    if (parameter < 2)
    {
        return 0;
    }
    const uint32_t bits = parameter - 1u;
    if ((bits & 1u) != 0)
    {
        modifiers |= TB_TERMINAL_MODIFIER_SHIFT;
    }
    if ((bits & (2u | 8u)) != 0)
    {
        modifiers |= TB_TERMINAL_MODIFIER_ALT;
    }
    if ((bits & 4u) != 0)
    {
        modifiers |= TB_TERMINAL_MODIFIER_CONTROL;
    }
    return modifiers;
}

/* A byte below 0x80: a control key or a character. */
static void tb_decode_ascii(unsigned char byte, tb_terminal_event *event)
{
    if (byte == '\r' || byte == '\n')
    {
        tb_decode_key(event, TB_TERMINAL_KEY_ENTER, 0);
    }
    else if (byte == '\t')
    {
        tb_decode_key(event, TB_TERMINAL_KEY_TAB, 0);
    }
    else if (byte == TB_DECODE_DELETE || byte == '\b')
    {
        tb_decode_key(event, TB_TERMINAL_KEY_BACKSPACE, 0);
    }
    else if (byte == TB_DECODE_ESCAPE)
    {
        tb_decode_key(event, TB_TERMINAL_KEY_ESCAPE, 0);
    }
    else if (byte == 0)
    {
        /* Ctrl+Space, and Ctrl+@ on keyboards that have it. */
        tb_decode_character(event, ' ', TB_TERMINAL_MODIFIER_CONTROL);
    }
    else if (byte <= 0x1Au)
    {
        tb_decode_character(event, (uint32_t)'a' + byte - 1u, TB_TERMINAL_MODIFIER_CONTROL);
    }
    else if (byte < 0x20u)
    {
        /* 0x1C to 0x1F: Ctrl with backslash, ], ^ and _. */
        tb_decode_character(event, (uint32_t)'\\' + byte - 0x1Cu, TB_TERMINAL_MODIFIER_CONTROL);
    }
    else
    {
        tb_decode_character(event, byte, 0);
    }
}

/* The bytes of a UTF-8 sequence that starts with `lead`; 0 for a byte that
 * starts none. */
static size_t tb_decode_utf8_length(unsigned char lead)
{
    if (lead >= 0xC2u && lead <= 0xDFu)
    {
        return 2;
    }
    if (lead >= 0xE0u && lead <= 0xEFu)
    {
        return 3;
    }
    if (lead >= 0xF0u && lead <= 0xF4u)
    {
        return 4;
    }
    return 0;
}

static tb_decode_outcome tb_decode_utf8(const unsigned char *bytes, size_t length, bool final,
                                        tb_terminal_event *event, size_t *used)
{
    const size_t needed = tb_decode_utf8_length(bytes[0]);
    uint32_t scalar = 0;
    size_t next = 0;

    *used = 1;
    if (needed == 0)
    {
        tb_decode_character(event, TB_DECODE_REPLACEMENT, 0);
        return TB_DECODE_EVENT;
    }
    for (size_t index = 1; index < needed && index < length; index++)
    {
        if ((bytes[index] & 0xC0u) != 0x80u)
        {
            tb_decode_character(event, TB_DECODE_REPLACEMENT, 0);
            return TB_DECODE_EVENT;
        }
    }
    if (length < needed)
    {
        if (final)
        {
            tb_decode_character(event, TB_DECODE_REPLACEMENT, 0);
            return TB_DECODE_EVENT;
        }
        return TB_DECODE_INCOMPLETE;
    }
    if (!tb_utf8_decode((const char *)bytes, needed, 0, &scalar, &next))
    {
        /* An overlong form or a surrogate. */
        tb_decode_character(event, TB_DECODE_REPLACEMENT, 0);
        return TB_DECODE_EVENT;
    }
    *used = next;
    tb_decode_character(event, scalar, 0);
    return TB_DECODE_EVENT;
}

/* Read a CSI sequence's parameters, from after its '[' to its final byte.
 * Returns the bytes from the start of `bytes` through the final byte, or 0
 * when the final byte has not come, or SIZE_MAX when a byte that belongs in
 * no sequence comes first. */
static size_t tb_decode_csi_parse(const unsigned char *bytes, size_t length, size_t start,
                                  tb_decode_csi *csi)
{
    size_t index = start;
    bool in_part = false;

    *csi = TB_LITERAL(tb_decode_csi){0};
    if (index < length &&
        (bytes[index] == '<' || bytes[index] == '?' || bytes[index] == '>' || bytes[index] == '='))
    {
        csi->marker = bytes[index];
        index++;
    }
    csi->count = 1;
    for (; index < length; index++)
    {
        const unsigned char byte = bytes[index];
        if (byte >= '0' && byte <= '9')
        {
            const size_t slot = csi->count - 1u;
            if (!in_part && slot < TB_DECODE_PARAMETERS && csi->values[slot] < UINT32_MAX / 10u)
            {
                csi->values[slot] = csi->values[slot] * 10u + (uint32_t)(byte - '0');
            }
        }
        else if (byte == ';')
        {
            csi->count++;
            in_part = false;
        }
        else if (byte == ':')
        {
            in_part = true;
        }
        else if (byte >= 0x20u && byte <= 0x3Fu)
        {
            /* Other parameter and intermediate bytes: no key uses them. */
        }
        else if (byte >= 0x40u && byte <= 0x7Eu)
        {
            csi->final = byte;
            if (csi->count > TB_DECODE_PARAMETERS)
            {
                csi->count = TB_DECODE_PARAMETERS;
            }
            return index + 1u;
        }
        else
        {
            return SIZE_MAX;
        }
    }
    return 0;
}

static tb_decode_outcome tb_decode_mouse(const tb_decode_csi *csi, tb_terminal_event *event)
{
    const uint32_t code = csi->values[0];
    *event = TB_LITERAL(tb_terminal_event) TB_ZERO;
    event->type = TB_TERMINAL_EVENT_MOUSE;
    if ((code & TB_DECODE_MOUSE_SHIFT) != 0)
    {
        event->modifiers |= TB_TERMINAL_MODIFIER_SHIFT;
    }
    if ((code & TB_DECODE_MOUSE_ALT) != 0)
    {
        event->modifiers |= TB_TERMINAL_MODIFIER_ALT;
    }
    if ((code & TB_DECODE_MOUSE_CONTROL) != 0)
    {
        event->modifiers |= TB_TERMINAL_MODIFIER_CONTROL;
    }
    const uint32_t button = code & TB_DECODE_MOUSE_BUTTONS;
    if ((code & TB_DECODE_MOUSE_WHEEL) != 0)
    {
        event->button = button == 0 ? TB_TERMINAL_MOUSE_WHEEL_UP : TB_TERMINAL_MOUSE_WHEEL_DOWN;
    }
    else if (button == 3u)
    {
        event->button = TB_TERMINAL_MOUSE_NONE;
    }
    else
    {
        event->button = (tb_terminal_mouse_button)(TB_TERMINAL_MOUSE_LEFT + button);
    }
    if ((code & TB_DECODE_MOUSE_MOTION) != 0)
    {
        event->action = TB_TERMINAL_MOUSE_MOVE;
    }
    else if (csi->final == 'm')
    {
        event->action = TB_TERMINAL_MOUSE_RELEASE;
    }
    else
    {
        event->action = TB_TERMINAL_MOUSE_PRESS;
    }
    /* Cells are counted from 1 in the report. */
    event->column = csi->values[1] > 0 ? csi->values[1] - 1u : 0;
    event->row = csi->values[2] > 0 ? csi->values[2] - 1u : 0;
    return TB_DECODE_EVENT;
}

/* The key of a CSI ~ sequence's number; false for a number of none. */
static bool tb_decode_tilde_key(uint32_t number, tb_terminal_key *key)
{
    static const struct
    {
        uint32_t number;
        tb_terminal_key key;
    } keys[] = {
        {1, TB_TERMINAL_KEY_HOME}, {2, TB_TERMINAL_KEY_INSERT},  {3, TB_TERMINAL_KEY_DELETE},
        {4, TB_TERMINAL_KEY_END},  {5, TB_TERMINAL_KEY_PAGE_UP}, {6, TB_TERMINAL_KEY_PAGE_DOWN},
        {7, TB_TERMINAL_KEY_HOME}, {8, TB_TERMINAL_KEY_END},     {11, TB_TERMINAL_KEY_F1},
        {12, TB_TERMINAL_KEY_F2},  {13, TB_TERMINAL_KEY_F3},     {14, TB_TERMINAL_KEY_F4},
        {15, TB_TERMINAL_KEY_F5},  {17, TB_TERMINAL_KEY_F6},     {18, TB_TERMINAL_KEY_F7},
        {19, TB_TERMINAL_KEY_F8},  {20, TB_TERMINAL_KEY_F9},     {21, TB_TERMINAL_KEY_F10},
        {23, TB_TERMINAL_KEY_F11}, {24, TB_TERMINAL_KEY_F12},
    };
    for (size_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index++)
    {
        if (keys[index].number == number)
        {
            *key = keys[index].key;
            return true;
        }
    }
    return false;
}

/* The key of a final byte that names one alone, as CSI and SS3 sequences
 * do; false for a byte that names none. */
static bool tb_decode_letter_key(unsigned char final, tb_terminal_key *key)
{
    static const char letters[] = "ABCDHFPQRS";
    static const tb_terminal_key keys[] = {
        TB_TERMINAL_KEY_UP,   TB_TERMINAL_KEY_DOWN, TB_TERMINAL_KEY_RIGHT, TB_TERMINAL_KEY_LEFT,
        TB_TERMINAL_KEY_HOME, TB_TERMINAL_KEY_END,  TB_TERMINAL_KEY_F1,    TB_TERMINAL_KEY_F2,
        TB_TERMINAL_KEY_F3,   TB_TERMINAL_KEY_F4,
    };
    for (size_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index++)
    {
        if ((unsigned char)letters[index] == final)
        {
            *key = keys[index];
            return true;
        }
    }
    return false;
}

/* CSI u: a key by its Unicode scalar, with xterm's modifiers. */
static tb_decode_outcome tb_decode_csi_u(const tb_decode_csi *csi, tb_terminal_event *event)
{
    const uint32_t scalar = csi->values[0];
    const uint32_t modifiers = tb_decode_modifiers(csi->values[1]);
    if (scalar == '\r')
    {
        tb_decode_key(event, TB_TERMINAL_KEY_ENTER, modifiers);
    }
    else if (scalar == '\t')
    {
        tb_decode_key(event, TB_TERMINAL_KEY_TAB, modifiers);
    }
    else if (scalar == TB_DECODE_DELETE || scalar == '\b')
    {
        tb_decode_key(event, TB_TERMINAL_KEY_BACKSPACE, modifiers);
    }
    else if (scalar == TB_DECODE_ESCAPE)
    {
        tb_decode_key(event, TB_TERMINAL_KEY_ESCAPE, modifiers);
    }
    else if (tb_utf8_encoded_size(scalar) != 0 && scalar >= 0x20u)
    {
        tb_decode_character(event, scalar, modifiers);
    }
    else
    {
        return TB_DECODE_NOTHING;
    }
    return TB_DECODE_EVENT;
}

static tb_decode_outcome tb_decode_csi_event(const tb_decode_csi *csi, tb_terminal_event *event)
{
    tb_terminal_key key = TB_TERMINAL_KEY_CHARACTER;

    if (csi->marker == '<' && (csi->final == 'M' || csi->final == 'm') && csi->count >= 3)
    {
        return tb_decode_mouse(csi, event);
    }
    if (csi->marker != 0)
    {
        return TB_DECODE_NOTHING;
    }
    if (csi->final == '~')
    {
        if (csi->values[0] == TB_DECODE_PASTE_START_CODE)
        {
            return TB_DECODE_PASTE_START;
        }
        if (!tb_decode_tilde_key(csi->values[0], &key))
        {
            return TB_DECODE_NOTHING;
        }
        tb_decode_key(event, key, tb_decode_modifiers(csi->values[1]));
        return TB_DECODE_EVENT;
    }
    if (csi->final == 'u')
    {
        return tb_decode_csi_u(csi, event);
    }
    if (csi->final == 'Z')
    {
        tb_decode_key(event, TB_TERMINAL_KEY_TAB, TB_TERMINAL_MODIFIER_SHIFT);
        return TB_DECODE_EVENT;
    }
    if ((csi->final == 'I' || csi->final == 'O') && csi->count == 1 && csi->values[0] == 0)
    {
        *event = TB_LITERAL(tb_terminal_event) TB_ZERO;
        event->type = TB_TERMINAL_EVENT_FOCUS;
        event->focused = csi->final == 'I';
        return TB_DECODE_EVENT;
    }
    if (tb_decode_letter_key(csi->final, &key))
    {
        /* CSI 1;5A: the modifiers are the second parameter. */
        tb_decode_key(event, key, tb_decode_modifiers(csi->values[1]));
        return TB_DECODE_EVENT;
    }
    return TB_DECODE_NOTHING;
}

/* Escape alone in the end, or Alt with the key of the byte after it. */
static tb_decode_outcome tb_decode_escape_cut(const unsigned char *bytes, size_t length,
                                              tb_terminal_event *event, size_t *used)
{
    if (length == 2)
    {
        tb_decode_ascii(bytes[1], event);
        event->modifiers |= TB_TERMINAL_MODIFIER_ALT;
        *used = 2;
        return TB_DECODE_EVENT;
    }
    tb_decode_key(event, TB_TERMINAL_KEY_ESCAPE, 0);
    *used = 1;
    return TB_DECODE_EVENT;
}

static tb_decode_outcome tb_decode_one(const unsigned char *bytes, size_t length, bool final,
                                       tb_terminal_event *event, size_t *used);

static tb_decode_outcome tb_decode_escape(const unsigned char *bytes, size_t length, bool final,
                                          tb_terminal_event *event, size_t *used)
{
    tb_decode_csi csi = {0};
    tb_terminal_key key = TB_TERMINAL_KEY_CHARACTER;

    if (length == 1)
    {
        if (!final)
        {
            return TB_DECODE_INCOMPLETE;
        }
        tb_decode_key(event, TB_TERMINAL_KEY_ESCAPE, 0);
        *used = 1;
        return TB_DECODE_EVENT;
    }
    if (bytes[1] == '[' && length >= 3 && bytes[2] == '[')
    {
        /* The Linux console's F1 to F5: ESC [ [ A to E. */
        if (length == 3)
        {
            return final ? tb_decode_escape_cut(bytes, length, event, used) : TB_DECODE_INCOMPLETE;
        }
        if (bytes[3] >= 'A' && bytes[3] <= 'E')
        {
            tb_decode_key(event, (tb_terminal_key)(TB_TERMINAL_KEY_F1 + (bytes[3] - 'A')), 0);
            *used = 4;
            return TB_DECODE_EVENT;
        }
        return tb_decode_escape_cut(bytes, 1, event, used);
    }
    if (bytes[1] == '[')
    {
        const size_t end = tb_decode_csi_parse(bytes, length, 2, &csi);
        if (end == 0)
        {
            return final ? tb_decode_escape_cut(bytes, length, event, used) : TB_DECODE_INCOMPLETE;
        }
        if (end == SIZE_MAX)
        {
            return tb_decode_escape_cut(bytes, 1, event, used);
        }
        *used = end;
        return tb_decode_csi_event(&csi, event);
    }
    if (bytes[1] == 'O')
    {
        if (length == 2)
        {
            return final ? tb_decode_escape_cut(bytes, length, event, used) : TB_DECODE_INCOMPLETE;
        }
        if (tb_decode_letter_key(bytes[2], &key))
        {
            tb_decode_key(event, key, 0);
            *used = 3;
            return TB_DECODE_EVENT;
        }
        return tb_decode_escape_cut(bytes, 2, event, used);
    }
    if (bytes[1] == TB_DECODE_ESCAPE)
    {
        return tb_decode_escape_cut(bytes, 1, event, used);
    }
    /* Escape and a key: the key with Alt. */
    const tb_decode_outcome outcome = tb_decode_one(bytes + 1, length - 1u, final, event, used);
    if (outcome == TB_DECODE_EVENT)
    {
        event->modifiers |= TB_TERMINAL_MODIFIER_ALT;
        *used += 1u;
    }
    return outcome;
}

/* Decode the first event of `bytes`. With `final`, bytes cut short are
 * decoded as keys rather than waited for, so the outcome is never
 * TB_DECODE_INCOMPLETE. */
static tb_decode_outcome tb_decode_one(const unsigned char *bytes, size_t length, bool final,
                                       tb_terminal_event *event, size_t *used)
{
    TB_ASSERT(length > 0);
    if (bytes[0] == TB_DECODE_ESCAPE)
    {
        return tb_decode_escape(bytes, length, final, event, used);
    }
    if (bytes[0] < 0x80u)
    {
        tb_decode_ascii(bytes[0], event);
        *used = 1;
        return TB_DECODE_EVENT;
    }
    return tb_decode_utf8(bytes, length, final, event, used);
}

/* Each "\r\n" and "\r" of a paste becomes "\n", in place; returns the new
 * length. */
static size_t tb_decode_paste_lines(char *text, size_t length)
{
    size_t written = 0;
    for (size_t index = 0; index < length; index++)
    {
        if (text[index] == '\r')
        {
            text[written] = '\n';
            written++;
            if (index + 1u < length && text[index + 1u] == '\n')
            {
                index++;
            }
            continue;
        }
        text[written] = text[index];
        written++;
    }
    return written;
}

static void tb_decode_emit_paste(tb_terminal_decoder *decoder, tb_terminal_decode_sink *sink,
                                 void *context)
{
    tb_terminal_event event = TB_ZERO;
    char *text = TB_ARRAY_DATA(decoder->paste, char);
    const size_t length = tb_decode_paste_lines(text, tb_array_length(decoder->paste));

    event.type = TB_TERMINAL_EVENT_PASTE;
    event.paste = length > 0 ? text : NULL;
    event.paste_length = length;
    sink(context, &event);
    tb_array_clear(decoder->paste);
    decoder->in_paste = false;
}

static void tb_decode_paste_byte(tb_terminal_decoder *decoder, char byte,
                                 tb_terminal_decode_sink *sink, void *context)
{
    TB_ARRAY_PUSH(decoder->paste, char, byte);
    const size_t length = tb_array_length(decoder->paste);
    if (length < TB_DECODE_PASTE_END_LENGTH)
    {
        return;
    }
    const char *tail = TB_ARRAY_DATA(decoder->paste, char) + length - TB_DECODE_PASTE_END_LENGTH;
    if (memcmp(tail, tb_decode_paste_end, TB_DECODE_PASTE_END_LENGTH) != 0)
    {
        return;
    }
    tb_array_resize(decoder->paste, length - TB_DECODE_PASTE_END_LENGTH);
    tb_decode_emit_paste(decoder, sink, context);
}

/* Decode what is pending, as far as it goes. */
static void tb_decode_drain(tb_terminal_decoder *decoder, bool final, tb_terminal_decode_sink *sink,
                            void *context)
{
    while (decoder->pending_length > 0)
    {
        tb_terminal_event event = TB_ZERO;
        size_t used = 0;
        const tb_decode_outcome outcome =
            tb_decode_one(decoder->pending, decoder->pending_length, final, &event, &used);
        if (outcome == TB_DECODE_INCOMPLETE)
        {
            return;
        }
        TB_ASSERT(used > 0 && used <= decoder->pending_length);
        decoder->pending_length -= used;
        memmove(decoder->pending, decoder->pending + used, decoder->pending_length);
        if (outcome == TB_DECODE_EVENT)
        {
            sink(context, &event);
        }
        else if (outcome == TB_DECODE_PASTE_START)
        {
            /* Bytes are decoded as each comes, so the start of a paste is
             * the last byte pending: what follows is the paste's. */
            TB_ASSERT(decoder->pending_length == 0);
            decoder->in_paste = true;
        }
    }
}

void tb_terminal_decoder_feed(tb_terminal_decoder *decoder, const char *bytes, size_t length,
                              tb_terminal_decode_sink *sink, void *context)
{
    TB_ASSERT(decoder != NULL && sink != NULL);
    TB_ASSERT(bytes != NULL || length == 0);
    for (size_t index = 0; index < length; index++)
    {
        if (decoder->in_paste)
        {
            tb_decode_paste_byte(decoder, bytes[index], sink, context);
            continue;
        }
        if (decoder->pending_length == TB_TERMINAL_DECODE_PENDING)
        {
            /* No terminal sends a sequence this long: drop it. */
            decoder->pending_length = 0;
        }
        decoder->pending[decoder->pending_length] = (unsigned char)bytes[index];
        decoder->pending_length++;
        tb_decode_drain(decoder, false, sink, context);
    }
}

bool tb_terminal_decoder_waiting(const tb_terminal_decoder *decoder)
{
    TB_ASSERT(decoder != NULL);
    return decoder->pending_length > 0;
}

void tb_terminal_decoder_flush(tb_terminal_decoder *decoder, tb_terminal_decode_sink *sink,
                               void *context)
{
    TB_ASSERT(decoder != NULL && sink != NULL);
    tb_decode_drain(decoder, true, sink, context);
}

void tb_terminal_decoder_finish(tb_terminal_decoder *decoder, tb_terminal_decode_sink *sink,
                                void *context)
{
    tb_terminal_decoder_flush(decoder, sink, context);
    if (decoder->in_paste)
    {
        tb_decode_emit_paste(decoder, sink, context);
    }
}
