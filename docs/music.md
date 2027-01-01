# Music

MusicXML is how notation programs exchange scores. `badger/musicxml.h` reads version 4.0 of it, in
the steps issue [#999](https://github.com/bluesentinelsec/tenacious-badger/issues/999) lists
([decision 0067](decisions/0067-musicxml.md)). What exists today reads a score's structure: whether
it is what the format allows, its parts, its measures and what it says of itself. What its notes
mean comes next.

## Reading a score

`tb_musicxml_read` takes the bytes of a `.musicxml`, `.xml` or `.mxl` file, and tells which it is
from the bytes.

```c
const tb_musicxml_score *score = NULL;
tb_musicxml_error error = {0};

if (tb_musicxml_read(bytes, length, NULL, arena, &score, &error) == TB_MUSICXML_OK)
{
    const tb_musicxml_info *info = tb_musicxml_info_of(score);
    tb_fmt_print("%.*s: %zu parts, %zu measures\n", (int)info->title.length, info->title.bytes,
                 tb_musicxml_part_count(score), tb_musicxml_measure_count(score));
}
```

- **Parts** are in the order of the score's part list, whatever the order of their music.
  `tb_musicxml_find_part` finds one by its ID.
- **Measures** are numbered from 0 by position. `tb_musicxml_measure_at` finds one at once, and gives
  the number that is printed, which need be no number, and whether it counts: a pickup's does not.
- **Partwise and timewise** scores read alike. Each part and measure names the element its music is
  in.
- **Nothing is lost.** `tb_musicxml_document` is the XML beneath, with all the file holds.
- **A score is immutable**, lives in the arena it was read into, and is read by any number of threads.

An `.mxl` file is an archive whose container names the score. What the archive holds is measured
against the limit before it is taken out.

Beyond the schema, each part must be in the part list, and come once. Parts with different counts of
measures are unsupported.

## Checking a score

`tb_musicxml_validate` is the primitive beneath. It holds a document that
[`badger/xml.h`](serialization.md#xml) parsed to the W3C's schema: every element, its place and how
often it comes, every attribute, and every value.

```c
if (tb_musicxml_validate(document, NULL, &error) != TB_MUSICXML_OK)
{
    tb_fmt_print_error("%zu:%zu: %s: %s; expected %s\n", error.line, error.column,
                       error.element, error.reason, error.expected);
}
```

Of a note whose step is `H`, that prints:

```
18:20: step: the element may not have this value; expected `A`, `B`, `C`, `D`, `E`, `F`, `G`
```

The first thing wrong is reported, with:

- a **fault**, a code whose meaning never changes (`tb_musicxml_fault`, and its name by
  `tb_musicxml_fault_name`), for a program to act on;
- a **reason** in words, for a person;
- the offset, line and column of the element;
- the element, the attribute and the value it is about;
- the ID of the part and the number of the measure it is in;
- what may be there instead.

**Invalid is not unsupported.** `TB_MUSICXML_INVALID` means the schema refuses the score.
`TB_MUSICXML_UNSUPPORTED` means the score is or may be right and asks for what is not read here:
a version later than 4.0, an opus, an XLink prefix other than `xlink`, or a type given in the
document (`xsi:type`).

**What is checked**

- Scores by part and by measure, of versions 1.0 to 4.0. The schema of 4.0 was made to accept the
  earlier ones.
- IDs: that none is used twice, and that a reference has an element to refer to.
- Presentation (positions, fonts, colors) as strictly as notes. What is right is never refused
  because nothing uses it.

An address (`xs:anyURI`) may be any text, as the schema's own rules have it.

**Memory and threads.** The check never recurses and keeps nothing. It allocates only to hold the
score's IDs, from the allocator it is given. It is thread-safe. Running out of memory is
`TB_MUSICXML_NO_MEMORY`, and a read that fails leaves its arena as it was. The one exception is
opening an `.mxl` archive, which ends the process when memory runs out
([#1003](https://github.com/bluesentinelsec/tenacious-badger/issues/1003)).

## The schema's tables

The schema is not in the repository. `tools/generate_musicxml_tables.py` reads it and writes
`src/music/musicxml_tables.c` and `src/music/musicxml_names.h`. The content of each type becomes a
deterministic automaton: a state for each place among an element's children, with a move for each
child that may come next. The moves of the state a score is at are what an error says was expected.

To write them again, get `musicxml.xsd`, `xlink.xsd` and `xml.xsd` of the tag `v4.0` from
[the W3C's repository](https://github.com/w3c/musicxml), run the tool with `--schema` and the
directory they are in, and format what it writes.
