"""Check that a table of TB_ENTRY() has every index, in order from 0.

    python tools/check_tables.py              check the tracked C and C++ files
    python tools/check_tables.py --self-test  check the checker

C puts an entry of a table at the index it names. C++ has no such entry, so there
TB_ENTRY() (badger/language.h) leaves the value in the place it is written. A table with a gap, or out of order, would be a
different table in C++, with no word from the compiler. So a table has every index, in
order from 0; one that needs only some of them is a `switch`.

The indices are read as the preprocessor and the compiler would have them: enumerators and
macros by the numbers they stand for, and a macro that holds entries by what it holds. An
index whose number is not found fails, as one that nobody can check.
"""
import re
import subprocess
import sys
from pathlib import Path

LANGUAGE = 'include/badger/language.h'
SKIPPED = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|/\*.*?\*/|//[^\n]*', re.DOTALL)
ENUMERATION = re.compile(r'\benum\b[^{;()]*\{([^{}]*)\}')
ENUMERATOR = re.compile(r'\s*(\w+)\s*(?:=\s*(.+?))?\s*$', re.DOTALL)
MACRO = re.compile(r'^[ \t]*#[ \t]*define[ \t]+(\w+)(?!\()[ \t]+((?:\\\n|[^\n])+)', re.MULTILINE)
DIRECTIVE = re.compile(r'^[ \t]*#(?:\\\n|[^\n])*', re.MULTILINE)
NUMBER = re.compile(r'\b(0[xX][0-9a-fA-F]+|\d+)[uUlL]*\b')
CAST = re.compile(r'\((?:int|size_t|uint32_t|unsigned)\)')
ARITHMETIC = re.compile(r'[\s\d+\-*/()<>|&~xa-fA-F]+')
PIECE = re.compile(r'[{}]|\bTB_ENTRY\(\s*([^,]+?)\s*,|\b([A-Z][A-Z0-9_]+)\b')


def blank(text):
    """The text with each comment and literal as spaces, and every line where it was."""
    return SKIPPED.sub(lambda found: re.sub(r'[^\n]', ' ', found[0]), text)


def number_of(expression, numbers):
    """What an expression of numbers and known names comes to, or None."""
    text = CAST.sub('', expression.replace('\\\n', ' '))
    text = re.sub(r'\b[A-Za-z_]\w*\b',
                  lambda name: str(numbers.get(name[0], '?')), NUMBER.sub(
                      lambda digits: str(int(digits[1], 16 if digits[1][:2] in ('0x', '0X')
                                             else 8 if digits[1][0] == '0' else 10)), text))
    if not text.strip() or not ARITHMETIC.fullmatch(text):
        return None
    try:
        return int(eval(text.replace('/', '//'), {'__builtins__': {}}))
    except (SyntaxError, TypeError, ZeroDivisionError, ValueError):
        return None


def read_numbers(texts):
    """The number of each enumerator and of each macro that is one."""
    numbers = {}
    waiting = [(name, body) for text in texts for name, body in MACRO.findall(text)]
    for _ in range(3):
        for name, body in waiting:
            value = number_of(body, numbers)
            if value is not None:
                numbers.setdefault(name, value)
        for text in texts:
            for enumeration in ENUMERATION.finditer(DIRECTIVE.sub('', text)):
                value = -1
                for part in enumeration[1].split(','):
                    entry = ENUMERATOR.match(part)
                    if entry is None:
                        continue
                    if entry[2] is not None:
                        value = number_of(entry[2], numbers)
                    elif value is not None:
                        value += 1
                    if value is not None:
                        numbers[entry[1]] = value
    return numbers


def tables(text, holders):
    """Each table of a blanked text: the line it begins on, and the indices it names."""
    code = DIRECTIVE.sub(lambda found: re.sub(r'[^\n]', ' ', found[0]), text)
    groups = [(0, [])]
    for piece in PIECE.finditer(code):
        if piece[0] == '{':
            groups.append((code.count('\n', 0, piece.start()) + 1, []))
        elif piece[0] == '}':
            if len(groups) > 1:
                line, indices = groups.pop()
                if indices:
                    yield line, indices
        elif piece[1] is not None:
            groups[-1][1].append(piece[1])
        elif piece[2] in holders:
            groups[-1][1].extend(holders[piece[2]])


def faults(files):
    """What is wrong in a set of files, by name: the tables with a gap or out of order."""
    texts = {name: blank(text) for name, text in files.items() if name != LANGUAGE}
    numbers = read_numbers(texts.values())
    holders = {}
    for text in texts.values():
        for name, body in MACRO.findall(text):
            held = [piece[1] for piece in PIECE.finditer(body) if piece[1] is not None]
            if held:
                holders[name] = held
    found = []
    count = 0
    for name, text in sorted(texts.items()):
        for line, indices in tables(text, holders):
            count += 1
            for place, index in enumerate(indices):
                value = number_of(index, numbers)
                if value != place:
                    said = 'has no number this check can find' if value is None else f'is {value}'
                    found.append(f'{name}:{line}: the entry at place {place} is '
                                 f'TB_ENTRY({index}, ...), which {said}: name every index in '
                                 'order from 0, or write a switch')
                    break
    return found, count


def self_test():
    names = 'enum letters\n{\n    A, /* , */\n    B,\n    C = 4,\n    D\n};\n#define TWO 2u\n'
    answers = [
        ('int t[] = {TB_ENTRY(A, 1), TB_ENTRY(B, 2), TB_ENTRY(TWO, 3)};', 0, 1),
        ('int t[] = {TB_ENTRY(B, 1)};', 1, 1),
        ('int t[] = {TB_ENTRY(B, 1), TB_ENTRY(A, 2)};', 1, 1),
        ('int t[] = {TB_ENTRY(A, 1), TB_ENTRY(TWO, 2)};', 1, 1),
        ('int t[] = {TB_ENTRY(C - 4, 1), TB_ENTRY(D - 4, 2)};', 0, 1),
        ('int t[] = {TB_ENTRY(UNKNOWN, 1)};', 1, 1),
        ('int t[2][2] = {TB_ENTRY(A, {TB_ENTRY(A, 1), TB_ENTRY(B, 2)}), TB_ENTRY(B, {0})};', 0, 2),
        ('#define FIRST TB_ENTRY(A, 1), \\\n    TB_ENTRY(B, 2)\nint t[] = {FIRST, TB_ENTRY(2, 3)};',
         0, 1),
        ('#define FIRST TB_ENTRY(A, 1)\nint t[] = {FIRST, TB_ENTRY(2, 3)};', 1, 1),
        ('/* {TB_ENTRY(B, 1)} */ int t[] = {TB_ENTRY(0x0, 1)};', 0, 1),
    ]
    wrong = 0
    for text, wanted, tables_wanted in answers:
        found, count = faults({'t.c': names + text})
        if (len(found), count) != (wanted, tables_wanted):
            print(f'self-test: {text!r} gives {found!r} of {count}')
            wrong += 1
    return wrong == 0


def main():
    if '--self-test' in sys.argv[1:]:
        if not self_test():
            sys.exit(1)
        print('The check of tables gives the known answers.')
        return
    root = Path(__file__).resolve().parent.parent
    listed = subprocess.run(['git', '-C', str(root), 'ls-files', '*.c', '*.h', '*.cpp', '*.hpp'],
                            capture_output=True, text=True, check=True).stdout.split()
    files = {name: (root / name).read_text(encoding='utf-8') for name in listed
             if (root / name).is_file()}
    found, count = faults(files)
    if found:
        print('\n'.join(found))
        sys.exit(f'{len(found)} of {count} tables would be other tables in C++.')
    print(f'{count} tables have every index, in order from 0.')


if __name__ == '__main__':
    main()
