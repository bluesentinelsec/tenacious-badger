"""Check that docs/musicxml-elements.md says how every element of MusicXML is given.

    python tools/check_musicxml_elements.py              check the page
    python tools/check_musicxml_elements.py --self-test  check the checker

The page has two tables: of the elements that functions give, and of those that are left in
the document. Each element of the schema is in one of them, once. A function that is named is
in the header, an element that is given is read by a test, and one that the code reads is
given. The elements are those of the tables made from the schema.
"""
import re
import sys
from collections import Counter
from pathlib import Path

PAGE = 'docs/musicxml-elements.md'
TABLES = 'src/music/musicxml_tables.c'
HEADER = 'include/badger/musicxml.h'
# What holds a score to the schema names elements for errors, and reads none of them.
NOT_READERS = ('musicxml_tables.c', 'musicxml_schema.c', 'musicxml_value.c')
# Names that the code has as the text of something else: an attribute, or a value of one.
SHARED_NAMES = {'symbol', 'slash', 'mute'}


def elements_of(tables):
    """The names of the schema's elements, from the generated tables."""
    start = tables.index('tb_mx_elements[]')
    return re.findall(r'TB_TEXT_INIT\("([^"]+)"\)', tables[start:tables.index('};', start)])


def rows_of(page, heading):
    """The cells of each row of the table under a heading."""
    section = page.split(f'\n## {heading}\n', 1)[1].split('\n## ', 1)[0]
    rows = [line.strip('|').split('|') for line in section.splitlines() if line.startswith('|')]
    return [[cell.strip() for cell in row] for row in rows[2:]]


def names_in(cell):
    """What a cell has between backticks."""
    return re.findall(r'`([^`]+)`', cell)


def reads(source, element):
    """Whether code names an element, by its number or as a text."""
    constant = 'TB_MX_E_' + element.upper().replace('-', '_')
    return (re.search(rf'\b{constant}\b', source) is not None
            or f'TB_TEXT("{element}")' in source)


def findings_of(elements, page, header, source, tests):
    """What is wrong with the page, a line for each."""
    given_rows = rows_of(page, 'Given by a function')
    given = [name for row in given_rows for name in names_in(row[1])]
    kept = [name for row in rows_of(page, 'In the document') for name in names_in(row[1])]
    count = Counter(given + kept)
    findings = [f'{name}: in neither table' for name in elements if count[name] == 0]
    findings += [f'{name}: there {times} times' for name, times in count.items() if times > 1]
    findings += [f'{name}: no element of the schema' for name in count if name not in elements]
    for row in given_rows:
        findings += [f'{name}: not in {HEADER}' for name in names_in(row[0])
                     if not re.search(rf'\b{re.escape(name.rstrip("()"))}\(', header)]
    findings += [f'{name}: said to be given, and no test reads it' for name in given
                 if not re.search(rf'<{re.escape(name)}[\s/>"]', tests)]
    findings += [f'{name}: read by the code, and said to be left in the document' for name in kept
                 if name not in SHARED_NAMES and reads(source, name)]
    return findings


def self_test():
    """Check that each fault is found, and that a page without one passes."""
    elements = ['note', 'stem']
    page = ('# Page\n\n## Given by a function\n\n| F | E |\n| --- | --- |\n| `tb_notes()` | {} |\n'
            '\n## In the document\n\n| W | E | Y |\n| --- | --- | --- |\n| Looks | {} | So. |\n')
    good = page.format('`note`', '`stem`')
    header = 'int tb_notes(void);'
    cases = [
        ((elements, good, header, 'TB_MX_E_NOTE', '"<note>"'), []),
        ((elements, page.format('`note`', ''), header, '', '<note>'), ['in neither']),
        ((elements, page.format('`note`', '`stem` `note`'), header, '', '<note>'), ['2 times']),
        ((elements, page.format('`note`', '`stem` `tail`'), header, '', '<note>'), ['no element']),
        ((elements, good, 'int tb_notes_of(void);', '', '<note>'), ['not in']),
        ((elements, good, header, '', '<notehead>'), ['no test']),
        ((elements, good, header, 'case TB_MX_E_STEM:', '<note/>'), ['read by the code']),
        ((elements, good, header, 'TB_TEXT("stem")', '<note/>'), ['read by the code']),
        ((elements, good, header, 'TB_MX_E_STEMS', '<note/>'), []),
    ]
    for index, (given, expected) in enumerate(cases):
        found = findings_of(*given)
        if len(found) != len(expected) or any(want not in got
                                              for want, got in zip(expected, found)):
            print(f'case {index}: expected {expected}, found {found}')
            return 1
    print('The checker finds each fault.')
    return 0


def main():
    """Check the page, or the checker."""
    if '--self-test' in sys.argv[1:]:
        return self_test()
    root = Path(__file__).resolve().parent.parent

    def read(path):
        return (root / path).read_text(encoding='utf-8')

    elements = elements_of(read(TABLES))
    source = '\n'.join(path.read_text(encoding='utf-8')
                       for path in sorted((root / 'src/music').glob('*.c'))
                       if path.name not in NOT_READERS)
    tests = '\n'.join(path.read_text(encoding='utf-8')
                      for path in sorted((root / 'tests/music').glob('*.c')))
    findings = findings_of(elements, read(PAGE), read(HEADER), source, tests)
    for finding in findings:
        print(f'{PAGE}: {finding}')
    if findings:
        return 1
    print(f'{PAGE} says how each of {len(elements)} elements is given.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
