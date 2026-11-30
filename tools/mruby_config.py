"""Keep the engine's mruby the code of the one configuration the engine builds.

    python tools/mruby_config.py --check      fail if a source tests a settled macro
    python tools/mruby_config.py --apply      remove the code of other configurations
    python tools/mruby_config.py --self-test  check this script

mruby is written for many configurations, chosen by macros: with or without
stdio, floats, presym, bignums, C++ exceptions, and more. The engine builds one,
set in src/mruby/include/mrbconf.h (docs/scripting.md). The code of every other
configuration is code that no build compiles, no test runs, and no reader
needs, so it is removed, as unifdef removes it: each preprocessor conditional
on a macro of SETTLED below is replaced by the branch that the configuration
takes. Conditionals on anything else, such as the compiler or the width of a
pointer, are kept as they are, and so is any part of a condition that is not
settled.

--check runs the same transformation without writing and fails if it would
change a file, so a conditional on a settled macro cannot return unnoticed.
tools/generate_mruby_parser.py applies it to the parser that lrama writes.
"""
import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MRUBY = ROOT / 'src/mruby'

DEFINED = object()

# Every macro whose value the engine's configuration settles: DEFINED, an
# integer value, or None for a macro that is never defined.
SETTLED = {
    # src/mruby/include/mrbconf.h.
    'MRB_NO_STDIO': DEFINED,
    'MRB_NO_PRESYM': DEFINED,
    'MRB_USE_VM_SWITCH_DISPATCH': DEFINED,
    'MRB_UTF8_STRING': DEFINED,
    'MRB_WORD_BOXING': DEFINED,
    'MRB_NO_DEFAULT_RO_DATA_P': DEFINED,
    'MRB_NAN_BOXING': None,
    'MRB_NO_BOXING': None,
    'MRB_WORDBOX_NO_FLOAT_TRUNCATE': None,
    'MRB_NO_FLOAT': None,
    'MRB_USE_FLOAT32': None,
    'MRB_USE_ETEXT_RO_DATA_P': None,
    'MRB_USE_CUSTOM_RO_DATA_P': None,
    'MRB_LINK_TIME_RO_DATA_P': None,
    # Gems the engine does not carry.
    'MRB_USE_BIGINT': None,
    'MRB_USE_RATIONAL': None,
    'MRB_USE_COMPLEX': None,
    'HAVE_MRUBY_IO_GEM': None,
    'MRB_NO_GEMS': None,
    # Features the engine does not build: C++, the debugger, presym scanning,
    # allocation tuning, and the runtime's own debugging aids.
    '__cplusplus': None,
    'MRB_USE_CXX_ABI': None,
    'MRB_USE_CXX_EXCEPTION': None,
    'MRB_USE_DEBUG_HOOK': None,
    'MRB_PRESYM_SCANNING': None,
    'MRB_USE_ALL_SYMBOLS': None,
    'MRB_USE_MALLOC_TRIM': None,
    'MRB_GC_FIXED_ARENA': None,
    'MRB_FIXED_STATE_ATEXIT_STACK': None,
    'MRB_GC_STRESS': None,
    'MRB_BUILD_AS_DLL': None,
    'PARSER_DEBUG': None,
    'PARSER_TEST': None,
    'TEST_POOL': None,
    'GC_DEBUG': None,
    'VM_DEBUG': None,
    # The parser's skeleton, as src/mruby/compiler/parse.y sets it up.
    'YYDEBUG': 0,
    'YYSTACK_USE_ALLOCA': 0,
    'YYMALLOC': DEFINED,
    'YYFREE': DEFINED,
    'yystrlen': DEFINED,
    'yystpcpy': DEFINED,
    'YYENABLE_NLS': None,
    'ENABLE_NLS': None,
}

DIRECTIVE = re.compile(r'^\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)$', re.DOTALL)
TOKEN = re.compile(r'\s*(?:(\d+)[uUlL]*|([A-Za-z_]\w*)|(&&|\|\||==|!=|<=|>=|<<|>>|[!()<>+\-*/%&|^~]))')


class Unknown(Exception):
    """A condition, or part of one, that the configuration does not settle."""


def strip_comments(text):
    text = re.sub(r'\\\r?\n', ' ', text)
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.DOTALL)
    return re.sub(r'//.*', '', text).strip()


def tokenize(text):
    tokens = []
    position = 0
    text = text.rstrip()
    while position < len(text):
        match = TOKEN.match(text, position)
        if not match or match.end() == position:
            raise Unknown(text)
        number, name, operator = match.groups()
        if number is not None:
            tokens.append(('number', int(number)))
        elif name is not None:
            tokens.append(('name', name))
        else:
            tokens.append(('operator', operator))
        position = match.end()
    return tokens


class Evaluator:
    """Evaluates a condition to an integer, or None where it is not settled."""

    BINARY = [
        ['||'], ['&&'], ['|'], ['^'], ['&'], ['==', '!='], ['<', '>', '<=', '>='],
        ['<<', '>>'], ['+', '-'], ['*', '/', '%'],
    ]

    def __init__(self, tokens):
        self.tokens = tokens
        self.position = 0

    def peek(self):
        return self.tokens[self.position] if self.position < len(self.tokens) else (None, None)

    def take(self):
        token = self.peek()
        self.position += 1
        return token

    def expect(self, value):
        if self.take() != ('operator', value):
            raise Unknown(value)

    def evaluate(self):
        value = self.binary(0)
        if self.position != len(self.tokens):
            raise Unknown('trailing tokens')
        return value

    def binary(self, level):
        if level == len(self.BINARY):
            return self.unary()
        left = self.binary(level + 1)
        while self.peek()[0] == 'operator' and self.peek()[1] in self.BINARY[level]:
            operator = self.take()[1]
            right = self.binary(level + 1)
            left = combine(operator, left, right)
        return left

    def unary(self):
        kind, value = self.take()
        if kind == 'operator' and value == '!':
            operand = self.unary()
            return None if operand is None else int(not operand)
        if kind == 'operator' and value in '-~+':
            operand = self.unary()
            if operand is None:
                return None
            return {'-': -operand, '~': ~operand, '+': operand}[value]
        if kind == 'operator' and value == '(':
            inner = self.binary(0)
            self.expect(')')
            return inner
        if kind == 'number':
            return value
        if kind == 'name' and value == 'defined':
            parenthesized = self.peek() == ('operator', '(')
            if parenthesized:
                self.take()
            name_kind, name = self.take()
            if name_kind != 'name':
                raise Unknown('defined')
            if parenthesized:
                self.expect(')')
            if name not in SETTLED:
                return None
            return int(SETTLED[name] is not None)
        if kind == 'name':
            if self.peek() == ('operator', '('):
                raise Unknown('function-like macro')
            if name_is_settled(value):
                settled = SETTLED[value]
                if settled is None:
                    return 0
                if settled is DEFINED:
                    raise Unknown('a defined macro with no value')
                return settled
            return None
        raise Unknown('unexpected token')


def name_is_settled(name):
    return name in SETTLED


def combine(operator, left, right):
    if operator == '||':
        if bool(left) or bool(right):
            return 1
        if left is None or right is None:
            return None
        return 0
    if operator == '&&':
        if left == 0 or right == 0:
            return 0
        if left is None or right is None:
            return None
        return 1
    if left is None or right is None:
        return None
    if operator in ('/', '%') and right == 0:
        raise Unknown('division by zero')
    return {
        '|': left | right, '^': left ^ right, '&': left & right, '==': int(left == right),
        '!=': int(left != right), '<': int(left < right), '>': int(left > right),
        '<=': int(left <= right), '>=': int(left >= right), '<<': left << right,
        '>>': left >> right, '+': left + right, '-': left - right, '*': left * right,
        '/': int(left / right), '%': left % right,
    }[operator]


def condition_value(keyword, argument):
    """True or False where the configuration settles the condition, else None."""
    text = strip_comments(argument)
    try:
        if keyword in ('ifdef', 'ifndef'):
            name = text.split()[0] if text.split() else ''
            if name not in SETTLED:
                return None
            defined = SETTLED[name] is not None
            return defined if keyword == 'ifdef' else not defined
        value = Evaluator(tokenize(text)).evaluate()
    except Unknown:
        return None
    return None if value is None else bool(value)


def logical_lines(text):
    """The lines of a source, with each directive and its continuations as one."""
    lines = text.splitlines(keepends=True)
    index = 0
    while index < len(lines):
        line = lines[index]
        if DIRECTIVE.match(line):
            while line.rstrip('\r\n').endswith('\\') and index + 1 < len(lines):
                index += 1
                line += lines[index]
        yield line
        index += 1


class Frame:
    def __init__(self, emitting_parent, kept, taken, active):
        self.emitting_parent = emitting_parent
        self.kept = kept
        self.taken = taken
        self.active = active


def unifdef(text, where='<text>'):
    """The text with every conditional on a settled macro resolved."""
    output = []
    frames = []

    def emitting():
        return all(frame.emitting_parent and frame.active for frame in frames[-1:]) and \
            (not frames or (frames[-1].emitting_parent and frames[-1].active))

    for line in logical_lines(text):
        match = DIRECTIVE.match(line)
        if not match:
            if emitting():
                output.append(line)
            continue
        keyword, argument = match.group(1), match.group(2)
        if keyword in ('if', 'ifdef', 'ifndef'):
            parent = emitting()
            if not parent:
                frames.append(Frame(False, False, True, False))
                continue
            value = condition_value(keyword, argument)
            if value is True:
                frames.append(Frame(True, False, True, True))
            elif value is False:
                frames.append(Frame(True, False, False, False))
            else:
                output.append(line)
                frames.append(Frame(True, True, False, True))
            continue
        if not frames:
            sys.exit(f'{where}: #{keyword} without #if')
        frame = frames[-1]
        if keyword == 'endif':
            frames.pop()
            if frame.emitting_parent and frame.kept:
                output.append(line)
            continue
        if not frame.emitting_parent:
            continue
        if frame.taken:
            frame.active = False
            continue
        if keyword == 'else':
            if frame.kept:
                output.append(line)
            frame.active = True
            continue
        value = condition_value('if', argument)
        if value is True:
            if frame.kept:
                output.append(re.sub(r'#\s*elif\b.*', '#else', line.splitlines()[0]) + '\n')
            frame.taken = True
            frame.active = True
        elif value is False:
            frame.active = False
        elif frame.kept:
            output.append(line)
            frame.active = True
        else:
            output.append(re.sub(r'#(\s*)elif\b', r'#\1if', line, count=1))
            frame.kept = True
            frame.active = True
    if frames:
        sys.exit(f'{where}: #if without #endif')
    return ''.join(output)


def sources():
    patterns = ('*.c', '*.h', '*.y')
    return sorted(path for pattern in patterns for path in MRUBY.rglob(pattern))


def self_test():
    cases = [
        ('#ifdef MRB_NO_STDIO\na\n#else\nb\n#endif\n', 'a\n'),
        ('#ifndef MRB_NO_STDIO\na\n#endif\nc\n', 'c\n'),
        ('#if defined(MRB_NO_FLOAT) || X\na\n#endif\n', '#if defined(MRB_NO_FLOAT) || X\na\n#endif\n'),
        ('#if defined(MRB_NO_FLOAT) && X\na\n#endif\n', ''),
        ('#ifdef X\na\n#elif defined(MRB_NO_STDIO)\nb\n#else\nc\n#endif\n',
         '#ifdef X\na\n#else\nb\n#endif\n'),
        ('#ifdef MRB_USE_BIGINT\na\n#elif X\nb\n#else\nc\n#endif\n', '#if X\nb\n#else\nc\n#endif\n'),
        ('#ifdef X\n#ifdef MRB_NO_STDIO\na\n#endif\n#endif\n', '#ifdef X\na\n#endif\n'),
        ('#ifdef MRB_USE_BIGINT\n#ifdef X\na\n#endif\n#else\nb\n#endif\n', 'b\n'),
        ('#if YYDEBUG\na\n#endif\n#if !YYSTACK_USE_ALLOCA\nb\n#endif\n', 'b\n'),
        ('#if \\\n  defined(__cplusplus)\na\n#endif\n', ''),
        ('#ifndef MRB_NO_FLOAT /* floats */\na\n#endif /* floats */\n', 'a\n'),
    ]
    failures = 0
    for given, expected in cases:
        actual = unifdef(given)
        if actual != expected:
            failures += 1
            print(f'unifdef({given!r}) is {actual!r}, expected {expected!r}')
    if failures:
        sys.exit(f'{failures} self-test case(s) failed')
    print('mruby_config self-test passed')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--check', action='store_true')
    mode.add_argument('--apply', action='store_true')
    mode.add_argument('--self-test', action='store_true')
    arguments = parser.parse_args()
    if arguments.self_test:
        self_test()
        return
    changed = []
    for path in sources():
        text = path.read_text(encoding='utf-8')
        result = unifdef(text, str(path))
        if result != text:
            changed.append(path.relative_to(ROOT).as_posix())
            if arguments.apply:
                path.write_text(result, encoding='utf-8', newline='\n')
    if arguments.check and changed:
        for name in changed:
            print(f'{name}: tests a macro that the engine\'s configuration settles')
        sys.exit('Run python tools/mruby_config.py --apply, and see docs/scripting.md.')
    if arguments.apply:
        print(f'{len(changed)} file(s) changed')
    else:
        print('Every mruby source is the code of the engine\'s configuration')


if __name__ == '__main__':
    main()
