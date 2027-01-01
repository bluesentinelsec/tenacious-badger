/* MusicXML 4.0's schema as tables: what each element may hold, in what order,
 * with which attributes, and what each text may be. The numbers in them are
 * indexes into one another. tools/generate_musicxml_tables.py writes them. */
#ifndef TB_MUSICXML_TABLES_H
#define TB_MUSICXML_TABLES_H

#include "musicxml_names.h"

#include "badger/text.h"

#include <stdbool.h>
#include <stdint.h>

/* Where a number would be and there is none. */
#define TB_MX_NONE 0xFFFFu

/* What a text is, before its words, its pattern and its limits. */
typedef enum tb_mx_base
{
    TB_MX_STRING,       /* Anything, its white space as written. */
    TB_MX_TOKEN,        /* Anything, white space around it dropped and within it made one space. */
    TB_MX_NMTOKEN,      /* Characters of names alone. */
    TB_MX_DECIMAL,      /* A decimal number, with no exponent. */
    TB_MX_INTEGER,      /* A whole number. */
    TB_MX_NON_NEGATIVE, /* A whole number from 0. */
    TB_MX_POSITIVE,     /* A whole number from 1. */
    TB_MX_DATE,         /* A date, year first. */
    TB_MX_ID,           /* A name no other element has. */
    TB_MX_IDREF,        /* The name of another element. */
    TB_MX_URI,          /* An address. */
    TB_MX_LANGUAGE,     /* A language, as `en-US`. */
    TB_MX_UNION         /* Either of two others. */
} tb_mx_base;

/* The form a text must have beside that of its base. */
typedef enum tb_mx_pattern
{
    TB_MX_PATTERN_NONE,
    TB_MX_PATTERN_COLOR,            /* `#` and six or eight hexadecimal digits. */
    TB_MX_PATTERN_COMMA_SEPARATED,  /* Parts with a comma, and a space or none, between them. */
    TB_MX_PATTERN_ACCIDENTAL_GLYPH, /* SMuFL's names, each by how they begin. */
    TB_MX_PATTERN_CODA_GLYPH,
    TB_MX_PATTERN_LYRICS_GLYPH,
    TB_MX_PATTERN_PICTOGRAM_GLYPH,
    TB_MX_PATTERN_SEGNO_GLYPH,
    TB_MX_PATTERN_WAVY_LINE_GLYPH,
    TB_MX_PATTERN_TIME_ONLY,     /* Whole numbers from 1, with commas between them. */
    TB_MX_PATTERN_ENDING_NUMBER, /* The same, or nothing but spaces. */
    TB_MX_PATTERN_NO_TIME_ZONE   /* No `:` and no `Z`. */
} tb_mx_pattern;

/* Which limits a kind of value has. */
typedef enum tb_mx_limits
{
    TB_MX_AT_LEAST = 1,  /* `least` is the smallest number. */
    TB_MX_MORE_THAN = 2, /* A number must be above `least`. */
    TB_MX_AT_MOST = 4,   /* `most` is the greatest number. */
    TB_MX_LENGTH = 8     /* `least` is the fewest characters. */
} tb_mx_limits;

/* One kind of value. */
typedef struct tb_mx_value
{
    tb_text name; /* The schema's name for it, for messages. */
    tb_mx_base base;
    tb_mx_pattern pattern;
    unsigned limits; /* A combination of tb_mx_limits. */
    int32_t least;
    int32_t most;
    uint16_t first_word; /* The only words it may be, when `word_count` is not 0. */
    uint16_t word_count;
    uint16_t members[2]; /* Of a union: the two kinds it may be. */
} tb_mx_value;

/* From a state, by an element, to another. A state's moves are in the order of their elements. */
typedef struct tb_mx_move
{
    uint16_t element;
    uint16_t type; /* What the element is there. */
    uint16_t next; /* A state, counted from the type's first. */
} tb_mx_move;

/* A place among the children of an element. */
typedef struct tb_mx_state
{
    uint16_t first_move;
    uint16_t move_count;
    bool accepting; /* The element may end here. */
} tb_mx_state;

/* An attribute a type may have. A type's are in the order of their names. */
typedef struct tb_mx_allowed
{
    uint16_t attribute;
    uint16_t value;
    bool required;
} tb_mx_allowed;

/* What an element holds: a text or other elements. */
typedef struct tb_mx_type
{
    uint16_t first_state; /* Where its children begin, when it holds no text. */
    uint16_t first_attribute;
    uint16_t attribute_count;
    uint16_t text; /* The kind of its text, or #TB_MX_NONE. */
} tb_mx_type;

extern const tb_text tb_mx_elements[];
extern const tb_text tb_mx_attributes[];
extern const tb_text tb_mx_words[];
extern const tb_mx_value tb_mx_values[];
extern const tb_mx_move tb_mx_moves[];
extern const tb_mx_state tb_mx_states[];
extern const tb_mx_allowed tb_mx_allowed_attributes[];
extern const tb_mx_type tb_mx_types[];

#endif
