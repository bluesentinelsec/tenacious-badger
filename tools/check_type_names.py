"""Check that a type's name means one type in all of the engine's sources.

    python tools/check_type_names.py              check the tracked sources under src/
    python tools/check_type_names.py --self-test  check the checker

In C a type defined in a source is that source's own. In C++ its name belongs to the whole
program, so two sources that give one name to two types make a program C++ does not define,
and only a linker that optimizes says so. Two definitions that are the same are one type.

Sources of two platforms are never in one program, and are not compared. Nor is mruby, whose
names are its own.
"""
import re
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

SKIPPED = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|/\*.*?\*/|//[^\n]*', re.DOTALL)
DEFINITION = re.compile(r'^(typedef )?(struct|union|enum)(?: (\w+))?\s*\{', re.MULTILINE)
PLATFORMS = ('win32', 'macos', 'linux', 'posix', 'default')
APART = {frozenset(('linux', 'posix')), frozenset(('macos', 'posix'))}


def blank(match):
    return re.sub(r'[^\n]', ' ', match[0])


def types_of(source):
    """Each type a source defines at file scope: its name, its line and its definition."""
    text = SKIPPED.sub(blank, source)
    for match in DEFINITION.finditer(text):
        end, depth = match.end(), 1
        while depth > 0 and end < len(text):
            depth += {'{': 1, '}': -1}.get(text[end], 0)
            end += 1
        body = match[2] + ' ' + ' '.join(text[match.end():end].split())
        alias = re.match(r'\s*(\w+)\s*;', text[end:]) if match[1] else None
        for name in {match[3], alias and alias[1]} - {None}:
            yield name, text.count('\n', 0, match.start()) + 1, body


def platform_of(path):
    return next((part for part in Path(path).parts if part in PLATFORMS), None)


def in_one_program(first, second):
    one, other = platform_of(first), platform_of(second)
    return one is None or other is None or one == other or frozenset((one, other)) in APART


def check(sources):
    """The faults of a dictionary of paths and their text."""
    found = defaultdict(list)
    for path, source in sources.items():
        for name, line, body in types_of(source):
            found[name].append((path, line, body))
    faults = []
    for name, places in sorted(found.items()):
        for index, (path, line, body) in enumerate(places):
            other = next((place for place in places[:index]
                          if place[2] != body and in_one_program(place[0], path)), None)
            if other is not None:
                faults.append(f'{path}:{line}: `{name}` is another type in {other[0]}:{other[1]}: '
                              'give one of them a name of its own')
    return faults


def self_test():
    one, two = 'typedef struct a\n{\n    int x;\n} a;\n', 'typedef struct a\n{\n    int y;\n} a;\n'
    cases = [
        ({'src/a.c': one, 'src/b.c': two}, 1),
        ({'src/a.c': one, 'src/b.c': one.replace('int x', 'int  /* its */ x')}, 0),
        ({'src/a.c': one, 'src/b.c': two.replace(' a', ' b')}, 0),
        ({'src/a.c': 'enum a\n{\n    A\n};\n', 'src/b.c': 'struct a\n{\n    int A;\n};\n'}, 1),
        ({'src/a.c': 'typedef struct\n{\n    int x;\n} a;\n', 'src/b.c': two}, 1),
        ({'src/a.c': one, 'src/b.c': '/*\n' + two + '*/\n'}, 0),
        ({'src/win32/a.c': one, 'src/macos/a.c': two}, 0),
        ({'src/posix/a.c': one, 'src/linux/a.c': two}, 1),
        ({'src/a.c': one, 'src/linux/a.c': two}, 1),
    ]
    for sources, expected in cases:
        faults = check(sources)
        if len(faults) != expected:
            sys.exit(f'expected {expected} faults of {sources}, found {faults}')
    print(f'{len(cases)} cases pass.')


def main():
    if '--self-test' in sys.argv[1:]:
        self_test()
        return
    root = Path(__file__).resolve().parent.parent
    listed = subprocess.run(['git', '-C', str(root), 'ls-files', 'src/*.c'], capture_output=True,
                            text=True, check=True).stdout.split()
    paths = [path for path in listed if not path.startswith('src/mruby/')]
    faults = check({path: (root / path).read_text(encoding='utf-8') for path in paths})
    for fault in faults:
        print(fault)
    if faults:
        sys.exit(1)
    print(f'{len(paths)} sources give each type a name of its own.')


if __name__ == '__main__':
    main()
