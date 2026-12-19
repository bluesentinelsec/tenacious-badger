"""The library's exported functions: what its public headers declare, the
list of them that is kept in the repository, and whether a shared library
has every one.

    python tests/ffi/api_symbols.py --prefix stage/sdk            check
    python tests/ffi/api_symbols.py --include include --update    write the list again
    python tests/ffi/api_symbols.py --self-test                   check the checker

A public operation is a plain C function, so that a foreign-function
interface reaches it (AGENTS.md, principle 11). Three things are checked:

1. **Every function a header declares is in the list**, `docs/api-symbols.txt`,
   and the list holds nothing else. The list is in the repository so that a
   function added, removed or renamed is a line of a pull request's diff.
   `--update` writes it again from the headers.
2. **Every function of the list resolves in the shared library**, through
   `ctypes`, by its name. That catches a function declared and never
   defined, defined and not exported, or exported under another name.
3. **The functions the headers define inline are counted**: they are in no
   library, so no foreign-function interface reaches them, and their number
   is printed so that it is seen when it grows.

`tests/ffi/ctypes_smoke.py` runs this against the installed SDK, whose
headers are the ones the library was built with.
"""
import argparse
import ctypes
import platform
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LIST = ROOT / 'docs/api-symbols.txt'

COMMENT = re.compile(r'/\*.*?\*/|//[^\n]*', re.DOTALL)
# A declaration that begins a line with TB_API, to its semicolon.
DECLARATION = re.compile(r'^[ \t]*TB_API\b([^;{]*);', re.MULTILINE)
# The name of the function a declaration declares: the identifier before its
# first parenthesis.
NAME = re.compile(r'\b([A-Za-z_][A-Za-z0-9_]*)\s*\(')
# A function a header defines itself.
INLINE = re.compile(r'^[ \t]*static\s+inline\b[^;{(]*?\b([A-Za-z_][A-Za-z0-9_]*)\s*\(',
                    re.MULTILINE)

LIST_HEADER = '''# The functions the library exports: every function its public headers
# declare with TB_API, sorted. tests/ffi/api_symbols.py keeps it: the check
# fails when a header and this list disagree, and when the shared library
# does not have one of them.
#
#   python tests/ffi/api_symbols.py --include include --update
#
# writes it again. A line added, removed or changed here is a change to the
# library's interface: say so in the pull request (AGENTS.md, principle 16).
'''


def declared_functions(text):
    """The names of the functions a header's text declares with TB_API."""
    names = []
    for declaration in DECLARATION.finditer(COMMENT.sub(' ', text)):
        name = NAME.search(declaration.group(1))
        if name is None:
            raise SystemExit(f'cannot read the declaration: TB_API{declaration.group(1)[:80]}')
        names.append(name.group(1))
    return names


def inline_functions(text):
    """The names of the functions a header's text defines inline."""
    return INLINE.findall(COMMENT.sub(' ', text))


def read_headers(includes):
    """Every function the headers of some directories declare, and every one
    they define inline, each with its header's name."""
    if isinstance(includes, (str, Path)):
        includes = [includes]
    headers = sorted(header for include in includes
                     for header in Path(include).glob('badger/*.h'))
    if not headers:
        raise SystemExit(f'{", ".join(str(include) for include in includes)}: no badger/*.h')
    declared = {}
    inline = {}
    for header in headers:
        text = header.read_text(encoding='utf-8')
        for name in declared_functions(text):
            if name in declared:
                raise SystemExit(f'{name} is declared by {declared[name]} and by {header.name}')
            declared[name] = header.name
        for name in inline_functions(text):
            inline[name] = header.name
    return declared, inline


def read_list(path):
    """The names in the list kept in the repository."""
    return [line.strip() for line in Path(path).read_text(encoding='utf-8').splitlines()
            if line.strip() and not line.startswith('#')]


def write_list(path, names):
    Path(path).write_bytes((LIST_HEADER + '\n'.join(sorted(names)) + '\n').encode('utf-8'))


def compare(declared, listed):
    """What is wrong between the headers and the list, as lines; none when
    they agree."""
    problems = []
    added = sorted(set(declared) - set(listed))
    removed = sorted(set(listed) - set(declared))
    for name in added:
        problems.append(f'{name} ({declared[name]}) is declared, and is not in the list')
    for name in removed:
        problems.append(f'{name} is in the list, and no header declares it')
    if not problems and listed != sorted(listed):
        problems.append('the list is not sorted')
    return problems


def unresolved(library, names):
    """The names a shared library does not have."""
    missing = []
    for name in names:
        try:
            getattr(library, name)
        except AttributeError:
            missing.append(name)
    return missing


def check(include, library, list_path=LIST):
    """Check the headers against the list, and the list against the library.
    Returns how many functions resolved; stops with what is wrong."""
    declared, inline = read_headers(include)
    problems = compare(declared, read_list(list_path))
    if problems:
        raise SystemExit('The public headers and docs/api-symbols.txt disagree:\n  ' +
                         '\n  '.join(problems[:40]) +
                         (f'\n  and {len(problems) - 40} more' if len(problems) > 40 else '') +
                         '\nIf the change is meant, write the list again:\n'
                         '  python tests/ffi/api_symbols.py --include include --update')
    missing = unresolved(library, sorted(declared))
    if missing:
        raise SystemExit(f'{len(missing)} functions the headers declare are not in the shared '
                         f'library:\n  ' +
                         '\n  '.join(f'{name} ({declared[name]})' for name in missing[:40]) +
                         (f'\n  and {len(missing) - 40} more' if len(missing) > 40 else ''))
    by_header = {}
    for name, header in inline.items():
        by_header[header] = by_header.get(header, 0) + 1
    where = ', '.join(f'{count} of {header}' for header, count in sorted(by_header.items()))
    print(f'Every one of the {len(declared)} functions the public headers declare resolves in '
          f'the shared library through ctypes.')
    print(f'{len(inline)} functions are defined inline, and are in no library: {where}.')
    return len(declared)


def library_path(prefix):
    """Where an installed SDK keeps the shared library."""
    relative = {'Windows': 'bin/badger.dll', 'Darwin': 'lib/libbadger.dylib',
                'Linux': 'lib/libbadger.so'}[platform.system()]
    return (Path(prefix) / relative).resolve(strict=True)


SELF_TEST_HEADER = '''
/** @brief Not a declaration: TB_API void tb_in_a_comment(void); */
#define TB_SELF_TEST_MACRO(name) TB_EXPORT const void *name(void)
TB_API bool tb_one(int32_t left, int32_t right);
TB_API const char *tb_two(void);
TB_API tb_three_result tb_three(const tb_three_desc *desc,
                                tb_three **three, tb_three_error *error);
TB_API tb_callback *tb_four(char conversion, tb_callback *function);
// TB_API void tb_in_a_line_comment(void);
static inline float tb_five(float value)
{
    return value * 2.0f;
}
static inline tb_vec2
tb_six(tb_vec2 left, tb_vec2 right)
{
    return left;
}
'''


def self_test():
    def expect(condition, what):
        if not condition:
            raise SystemExit(f'self-test failed: {what}')

    expect(declared_functions(SELF_TEST_HEADER) == ['tb_one', 'tb_two', 'tb_three', 'tb_four'],
           'declarations are read, on one line and on several, and comments are not')
    expect(inline_functions(SELF_TEST_HEADER) == ['tb_five', 'tb_six'],
           'inline definitions are read')
    declared = {'tb_one': 'a.h', 'tb_two': 'a.h'}
    expect(compare(declared, ['tb_one', 'tb_two']) == [], 'a list that agrees')
    expect(compare(declared, ['tb_one']) ==
           ['tb_two (a.h) is declared, and is not in the list'], 'a function added')
    expect(compare(declared, ['tb_one', 'tb_three', 'tb_two']) ==
           ['tb_three is in the list, and no header declares it'], 'a function removed')
    expect(compare(declared, ['tb_two', 'tb_one']) == ['the list is not sorted'],
           'a list out of order')

    class Library:
        tb_one = 1

    expect(unresolved(Library(), ['tb_one', 'tb_two']) == ['tb_two'],
           'a function the library does not have')
    print('api_symbols: self-test passed')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--prefix', type=Path, help='an installed SDK: its headers and its '
                        'shared library')
    parser.add_argument('--include', type=Path, action='append', default=[],
                        help='a directory that holds badger/*.h; the SDK\'s include/ by '
                             'default; may be given more than once')
    parser.add_argument('--library', type=Path, help='the shared library; the SDK\'s by default')
    parser.add_argument('--update', action='store_true',
                        help='write docs/api-symbols.txt again from the headers, and check '
                             'nothing')
    parser.add_argument('--self-test', action='store_true', help='check the checker')
    arguments = parser.parse_args()
    if arguments.self_test:
        self_test()
        return 0
    include = arguments.include or ([arguments.prefix / 'include'] if arguments.prefix else None)
    if not include:
        parser.error('--prefix or --include is required')
    if arguments.update:
        declared, _ = read_headers(include)
        write_list(LIST, declared)
        print(f'Wrote {len(declared)} functions to {LIST.relative_to(ROOT).as_posix()}.')
        return 0
    path = arguments.library or (library_path(arguments.prefix) if arguments.prefix else None)
    if path is None:
        parser.error('--prefix or --library is required')
    check(include, ctypes.CDLL(str(Path(path).resolve(strict=True))))
    return 0


if __name__ == '__main__':
    sys.exit(main())
