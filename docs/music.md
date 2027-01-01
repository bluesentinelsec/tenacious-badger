# Music

MusicXML is how notation programs exchange scores. `badger/musicxml.h` reads version 4.0 of it, in
the steps issue [#999](https://github.com/bluesentinelsec/tenacious-badger/issues/999) lists
([decision 0067](decisions/0067-musicxml.md)). What exists today is the check every later step
relies on: whether a score is what the format allows.

## Checking a score

`tb_musicxml_validate` holds a document that [`badger/xml.h`](serialization.md#xml) parsed to the
W3C's schema: every element, its place and how often it comes, every attribute, and every value.

```c
const tb_xml_document *document = NULL;
tb_xml_error markup = {0};
tb_musicxml_error error = {0};

if (tb_xml_parse(bytes, length, NULL, arena, &document, &markup) != TB_XML_OK)
{
    /* Not XML: markup says where and why. */
}
else if (tb_musicxml_validate(document, NULL, &error) != TB_MUSICXML_OK)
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
- IDs: that none is used twice, and that a reference has an element to refer to. That a `part` refers
  to a `score-part` and not to another element is not checked yet.
- Presentation (positions, fonts, colors) as strictly as notes. What is right is never refused
  because nothing uses it.

An address (`xs:anyURI`) may be any text, as the schema's own rules have it.

**Memory and threads.** The check never recurses and keeps nothing. It allocates only to hold the
score's IDs, from the allocator it is given, and running out is `TB_MUSICXML_NO_MEMORY`. It is
thread-safe.

## The schema's tables

The schema is not in the repository. `tools/generate_musicxml_tables.py` reads it and writes
`src/music/musicxml_tables.c` and `src/music/musicxml_names.h`. The content of each type becomes a
deterministic automaton: a state for each place among an element's children, with a move for each
child that may come next. The moves of the state a score is at are what an error says was expected.

To write them again, get `musicxml.xsd`, `xlink.xsd` and `xml.xsd` of the tag `v4.0` from
[the W3C's repository](https://github.com/w3c/musicxml), run the tool with `--schema` and the
directory they are in, and format what it writes.
