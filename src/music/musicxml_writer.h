/* What the parts of writing a draft share. Nothing here fails: the XML writer keeps the first
 * failure, and the draft is checked before and after. */
#ifndef TB_MUSICXML_WRITER_H
#define TB_MUSICXML_WRITER_H

#include "musicxml_internal.h"

#include "badger/musicxml_write.h"

/* Room for a number as text. */
#define TB_MX_NUMBER_SIZE 48

/* What a score is written with. */
typedef struct tb_mx_writer
{
    tb_xml_writer *xml;
    const tb_musicxml_draft *draft;
    const tb_xml_document *source; /* The draft's, or NULL. */
    tb_arena *arena;               /* What is needed while one part is written. */
    /* Of the part being written. */
    const tb_musicxml_draft_part *part;
    tb_fraction divisions; /* Of a quarter note: a whole number. */
    uint32_t staves;
    size_t measure;
    tb_fraction now;     /* From the start of the measure. */
    tb_fraction reached; /* The furthest that anything in the measure goes. */
} tb_mx_writer;

/* An attribute that a field says. One with no value is not written, and the source's of that name
 * is not either. */
typedef struct tb_mx_said
{
    const char *name;
    tb_text value;
} tb_mx_said;

/* A fraction, where 0/0, which zeroed memory has, is 0. */
tb_fraction tb_mx_sane(tb_fraction fraction);

/* A number as the format has it: a decimal, without an exponent. */
tb_text tb_mx_decimal(tb_fraction number, char text[TB_MX_NUMBER_SIZE]);
tb_text tb_mx_integer(int64_t number, char text[TB_MX_NUMBER_SIZE]);

/* Write an element that holds a number, or a text when it is not empty. */
void tb_mx_put_integer(tb_mx_writer *writer, const char *name, int64_t number);
void tb_mx_put_decimal(tb_mx_writer *writer, const char *name, tb_fraction number);
void tb_mx_put_text(tb_mx_writer *writer, const char *name, tb_text text);

/* Write a length of time, as divisions. */
void tb_mx_put_duration(tb_mx_writer *writer, tb_fraction duration);

/* A node of the source, or none where there is no source or the node is not one of a name. */
tb_xml_node tb_mx_source_node(const tb_mx_writer *writer, tb_xml_node node, tb_text name);

/* The first element of a name in a node of the source, or none. */
tb_xml_node tb_mx_source_child(const tb_mx_writer *writer, tb_xml_node node, const char *name);

/* What a node of the source says in an attribute; empty where it, or the node, is not there. */
tb_text tb_mx_source_attribute(const tb_mx_writer *writer, tb_xml_node node, const char *name);

/* Copy every element of a name in a node of the source. */
void tb_mx_copy_children(tb_mx_writer *writer, tb_xml_node node, const char *name);

/* Begin an element: what the fields say of it, and then what else its node does. */
void tb_mx_begin_like(tb_mx_writer *writer, tb_text name, tb_xml_node node, const tb_mx_said *said,
                      size_t count);

/* Write a whole element so. What is in it is the text or, where that is empty, the node's own
 * elements. */
void tb_mx_put_like(tb_mx_writer *writer, tb_text name, tb_xml_node node, const tb_mx_said *said,
                    size_t count, tb_text text);

/* The `type` of an end of a line: as the source says it where that means the same end. */
tb_text tb_mx_end_type(const tb_mx_writer *writer, tb_xml_node node, tb_musicxml_end end);

/* What is at each note of a part, gathered once so that each note finds its own. */
typedef struct tb_mx_attached tb_mx_attached;
tb_mx_attached *tb_mx_attach(tb_mx_writer *writer, size_t *count);

/* The first thing attached to a note or to one after it, from `at` on. */
size_t tb_mx_find_attached(const tb_mx_attached *attached, size_t count, size_t at, size_t note);

/* Write a note of the part, with what is attached to it, which begins at `first`. */
void tb_mx_write_note(tb_mx_writer *writer, size_t index, const tb_mx_attached *attached,
                      size_t count, size_t first);

/* Where among the things of one time a mark is written. */
typedef enum tb_mx_mark_place
{
    TB_MX_MARK_LEFT,       /* In the barline that the measure begins with. */
    TB_MX_MARK_ATTRIBUTES, /* Among the attributes. */
    TB_MX_MARK_BETWEEN,    /* Between notes. */
    TB_MX_MARK_MIDDLE,     /* In a barline within the measure. */
    TB_MX_MARK_RIGHT       /* In the barline that the measure ends with. */
} tb_mx_mark_place;
tb_mx_mark_place tb_mx_place_of_mark(const tb_musicxml_mark *mark, tb_fraction offset,
                                     tb_fraction length);

/* Write marks of one time: in a barline, which those of one side share; as a `measure-style`; or
 * as directions and sounds. `marks` are positions in the part. */
void tb_mx_write_barline(tb_mx_writer *writer, const size_t *marks, size_t count,
                         tb_mx_mark_place place);
void tb_mx_write_style(tb_mx_writer *writer, const tb_musicxml_mark *mark);
void tb_mx_write_directions(tb_mx_writer *writer, const size_t *marks, size_t count);

/* Write the chord symbol at a position, with those of its stack. */
void tb_mx_write_harmony(tb_mx_writer *writer, size_t index);

/* Write what comes before the music: the titles, the creators and the list of parts. */
void tb_mx_write_header(tb_mx_writer *writer);

/* A part's ID, and that of an instrument of it: as it has it, or one made for it in the arena. */
tb_text tb_mx_part_id(tb_mx_writer *writer, size_t part);
tb_text tb_mx_instrument_id(tb_mx_writer *writer, size_t part, size_t instrument);

#endif
