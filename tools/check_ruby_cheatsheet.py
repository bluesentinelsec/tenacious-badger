"""Check that docs/ruby-cheatsheet.md names every method of the engine's Ruby API.

    python tools/check_ruby_cheatsheet.py              check the cheat sheet
    python tools/check_ruby_cheatsheet.py --self-test  check the checker

The engine's Ruby API is defined in C (decision 0007): each method by
mrb_define_method(), mrb_define_class_method() or
mrb_define_module_function(), in src/script. The cheat sheet has a section
for each module, headed by its name in backticks (## `Badger::Actor`), and a
line for each method, a list item that begins with the call in backticks:

    - `Badger::Actor.signal(*names)` → `nil`: ...   a method of the module itself
    - `actor.emit(signal, *arguments)` → ...         a method of its instances
    - `require(name)` → ...                          a method of Kernel, called bare

This reads both, and reports a method that one has and the other does not.
"""
import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCES = 'src/script'
CHEATSHEET = 'docs/ruby-cheatsheet.md'

# Methods defined in C that are not the API, each for its reason.
NOT_API = {
    # Ruby calls it when a class of Badger::Actor is defined; scripts do not.
    ('Badger::Actor', 'singleton', 'inherited'),
    # Ruby calls it when a class of tests is defined, which collects it.
    ('Badger::Test', 'singleton', 'inherited'),
}

DEFINITION = re.compile(
    r'mrb_define_(method|class_method|module_function)\(\s*mrb\s*,\s*(\w+)\s*,\s*"([^"]+)"')
MODULE = re.compile(r'(\w+)\s*=\s*mrb_define_module\(\s*mrb\s*,\s*"(\w+)"\s*\)')
CLASS_UNDER = re.compile(
    r'(\w+)\s*=\s*mrb_define_(?:class|module)_under\(\s*mrb\s*,\s*(\w+)\s*,\s*"(\w+)"')
MODULE_GET = re.compile(r'(\w+)\s*=\s*mrb_module_get\(\s*mrb\s*,\s*"(\w+)"\s*\)')
CLASS = re.compile(r'(\w+)\s*=\s*mrb_define_class\(\s*mrb\s*,\s*"(\w+)"')
KERNEL = re.compile(r'(\w+)\s*=\s*mrb->kernel_module\b')


def methods_of_c(texts):
    """The methods C defines: a set of (module, 'singleton' or 'instance', name)."""
    methods = set()
    for text in texts:
        names = {}
        for line in text.splitlines():
            for pattern, make in ((MODULE, lambda m: m.group(2)),
                                  (MODULE_GET, lambda m: m.group(2)),
                                  (CLASS, lambda m: m.group(2)),
                                  (KERNEL, lambda m: 'Kernel')):
                match = pattern.search(line)
                if match:
                    names[match.group(1)] = make(match)
            match = CLASS_UNDER.search(line)
            if match:
                outer = names.get(match.group(2), match.group(2))
                names[match.group(1)] = f'{outer}::{match.group(3)}'
            match = DEFINITION.search(line)
            if match:
                kind = 'instance' if match.group(1) == 'method' else 'singleton'
                module = names.get(match.group(2))
                if module is None:
                    raise ValueError(f'a definition on {match.group(2)}, whose module is unknown')
                methods.add((module, kind, match.group(3)))
    return methods - NOT_API


ENTRY = re.compile(r'^- `([^`]+)`')
HEADING = re.compile(r'^## `([\w:]+)`\s*$')
CALL = re.compile(r'^(?:([\w:]+)\.)?([a-z_]\w*[?!=]?)')
# An operator method of an instance: `io << object`.
OPERATOR = re.compile(r'^[a-z_]\w* (<<|<=>|===|==|<=|>=|<|>|\+|-|\*|/|%) ')
INDEX = re.compile(r'^[a-z_]\w*\[')


def methods_of_cheatsheet(text):
    """The methods the cheat sheet names: a set of (module, kind, name), and its faults."""
    methods = set()
    faults = []
    module = None
    for number, line in enumerate(text.splitlines(), 1):
        if line.startswith('## '):
            heading = HEADING.match(line)
            module = heading.group(1) if heading else None
            continue
        entry = ENTRY.match(line)
        if module is None or entry is None:
            continue
        operator = OPERATOR.match(entry.group(1))
        if operator is not None:
            methods.add((module, 'instance', operator.group(1)))
            continue
        if INDEX.match(entry.group(1)) is not None:
            methods.add((module, 'instance', '[]'))
            continue
        call = CALL.match(entry.group(1))
        if call is None:
            faults.append(f'{number}: not a call: {entry.group(1)}')
            continue
        receiver, name = call.group(1), call.group(2)
        if receiver is None:
            kind = 'instance'
        elif receiver == module:
            kind = 'singleton'
        elif receiver[0].islower():
            kind = 'instance'
        else:
            faults.append(f'{number}: {receiver} is not {module}, the section\'s module')
            continue
        methods.add((module, kind, name))
    return methods, faults


def describe(method):
    module, kind, name = method
    return f'{module}.{name}' if kind == 'singleton' else f'{module}#{name}'


def compare(c_methods, sheet_methods):
    faults = []
    for method in sorted(c_methods - sheet_methods):
        faults.append(f'{describe(method)} is defined in C, but the cheat sheet has no line for it')
    for method in sorted(sheet_methods - c_methods):
        faults.append(f'{describe(method)} is on the cheat sheet, but C defines no such method')
    return faults


def check(root):
    texts = [path.read_text(encoding='utf-8') for path in sorted((root / SOURCES).glob('*.c'))]
    sheet = (root / CHEATSHEET).read_text(encoding='utf-8')
    sheet_methods, faults = methods_of_cheatsheet(sheet)
    faults = [f'{CHEATSHEET}:{fault}' for fault in faults]
    return faults + compare(methods_of_c(texts), sheet_methods)


SELF_TEST_C = '''
    struct RClass *kernel = mrb->kernel_module;
    mrb_define_method(mrb, kernel, "require", f, MRB_ARGS_REQ(1));
    struct RClass *badger = mrb_define_module(mrb, "Badger");
    mrb_define_module_function(mrb, badger, "log", f, MRB_ARGS_ANY());
    struct RClass *actor = mrb_define_class_under(mrb, badger, "Actor", mrb->object_class);
    mrb_define_class_method(mrb, actor, "signal", f, MRB_ARGS_ANY());
    mrb_define_class_method(mrb, actor, "inherited", f, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, actor, "emit", f, MRB_ARGS_ANY());
    struct RClass *io = mrb_define_class(mrb, "IO", mrb->object_class);
    mrb_define_method(mrb, io, "gets", f, MRB_ARGS_NONE());
    mrb_define_method(mrb, io, "<<", f, MRB_ARGS_REQ(1));
'''

SELF_TEST_SHEET = '''
## `Kernel`
- `require(name)` -> true
## `Badger`
- `Badger.log(*objects)` -> nil
## `Badger::Actor`
- `Badger::Actor.signal(*names)` -> nil
- `actor.connect(signal, handler)` -> handler
## `IO`
- `io.gets` -> String
- `io << object` -> io
## Hooks an actor defines
- `update(dt)`: not checked
'''


def self_test():
    failures = []
    c_methods = methods_of_c([SELF_TEST_C])
    expected_c = {('Kernel', 'instance', 'require'), ('Badger', 'singleton', 'log'),
                  ('Badger::Actor', 'singleton', 'signal'), ('Badger::Actor', 'instance', 'emit'),
                  ('IO', 'instance', 'gets'), ('IO', 'instance', '<<')}
    if c_methods != expected_c:
        failures.append(f'methods of C: {sorted(c_methods)}')
    sheet_methods, faults = methods_of_cheatsheet(SELF_TEST_SHEET)
    expected_sheet = {('Kernel', 'instance', 'require'), ('Badger', 'singleton', 'log'),
                      ('Badger::Actor', 'singleton', 'signal'),
                      ('Badger::Actor', 'instance', 'connect'), ('IO', 'instance', 'gets'),
                      ('IO', 'instance', '<<')}
    if sheet_methods != expected_sheet or faults:
        failures.append(f'methods of the sheet: {sorted(sheet_methods)}, {faults}')
    found = compare(c_methods, sheet_methods)
    expected = ['Badger::Actor#emit is defined in C, but the cheat sheet has no line for it',
                'Badger::Actor#connect is on the cheat sheet, but C defines no such method']
    if found != expected:
        failures.append(f'comparison: {found}')
    _, faults = methods_of_cheatsheet('## `Badger`\n- `Actor.log()` -> nil\n')
    if len(faults) != 1:
        failures.append(f'a receiver of another module: {faults}')
    try:
        methods_of_c(['mrb_define_method(mrb, unknown, "x", f, 0);'])
        failures.append('a definition on an unknown variable was accepted')
    except ValueError:
        pass
    for failure in failures:
        print(f'self-test: {failure}')
    if failures:
        print(f'self-test: {len(failures)} of 5 failed')
        return 1
    print('self-test: all 5 passed')
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--self-test', action='store_true', help='check the checker')
    arguments = parser.parse_args()
    if arguments.self_test:
        return self_test()
    faults = check(ROOT)
    for fault in faults:
        print(fault)
    if faults:
        print(f'{len(faults)} differences between the cheat sheet and the methods C defines.')
        return 1
    print('The cheat sheet names every method of the Ruby API that C defines, and no other.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
