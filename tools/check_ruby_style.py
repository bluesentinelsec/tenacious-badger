"""Check that the project's Ruby is written plainly, as AGENTS.md's "Ruby style" asks.

    python tools/check_ruby_style.py              check the project's Ruby
    python tools/check_ruby_style.py --self-test  check the checker

Ruby in this project is written for a person to read at a glance: no
syntactic sugar by default (decision 0007). This checks what can be seen in
a line of code: the forms the style rules out, and the forms it asks for that
a line shows. It reads:

  - every .rb file the project owns;
  - every ```ruby block of a Markdown file, the docs' examples;
  - every @code{.rb} block of a public header's documentation.

It cannot see whether a method's value is used, so it does not check for an
explicit return, nor whether a name is an object's own, for `self.`; review
does.

Out of its scope, each for its reason:

  - src/mruby: mruby's own Ruby (mrblib and its gems'), which the engine
    carries as upstream wrote it (AGENTS.md, "Ruby style");
  - tests/data/mruby: the tests of mruby's language support, upstream's and
    the engine's own, which exist to prove the very forms the style rules
    out: unless, modifiers, ||=, &., percent literals, multiple assignment.
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

OUT_OF_SCOPE = (
    'src/mruby/',
    'tests/data/mruby/',
)

KEYWORDS = {
    'alias', 'and', 'begin', 'break', 'case', 'class', 'def', 'defined?', 'do', 'else', 'elsif',
    'end', 'ensure', 'false', 'for', 'if', 'in', 'module', 'next', 'nil', 'not', 'or', 'redo',
    'rescue', 'retry', 'return', 'self', 'super', 'then', 'true', 'undef', 'unless', 'until',
    'when', 'while', 'yield', '__method__',
}

METAPROGRAMMING = (
    'send', 'public_send', '__send__', 'method_missing', 'respond_to_missing?', 'define_method',
    'instance_variable_get', 'instance_variable_set', 'instance_eval', 'instance_exec',
    'class_eval', 'class_exec', 'module_eval', 'module_exec', 'eval', 'binding', 'refine',
    'using',
)

PLAIN_NAME = re.compile(r'^@?[a-z_][a-z0-9_]*$')


class Line:
    """A line of Ruby: its code with strings and comments masked, and what they held."""

    def __init__(self, number, text):
        self.number = number
        self.text = text
        self.code = ''
        self.single_quoted = False
        self.interpolations = []
        self.mask()

    def mask(self):
        """Replaces each string's contents with spaces, keeps its quotes, and cuts the comment."""
        code = []
        index = 0
        text = self.text
        while index < len(text):
            char = text[index]
            if char == '#':
                break
            if char == "'":
                self.single_quoted = True
                end = index + 1
                while end < len(text) and text[end] != "'":
                    end += 2 if text[end] == '\\' else 1
                code.append("'" + ' ' * max(0, min(end, len(text)) - index - 1) + "'")
                index = end + 1
                continue
            if char in '"`':
                quote = char
                end = index + 1
                while end < len(text) and text[end] != quote:
                    if text[end] == '\\':
                        end += 2
                        continue
                    if text.startswith('#{', end):
                        close = text.find('}', end)
                        if close < 0:
                            close = len(text)
                        self.interpolations.append(text[end + 2:close].strip())
                        end = close + 1
                        continue
                    end += 1
                code.append(quote + ' ' * max(0, min(end, len(text)) - index - 1) + quote)
                index = end + 1
                continue
            code.append(char)
            index += 1
        self.code = ''.join(code).rstrip()


RULES = [
    ('unless', re.compile(r'(?<![:.\w])unless\b'),
     'no unless: write if with the condition the other way'),
    ('until', re.compile(r'(?<![:.\w])until\b'),
     'no until: write while with the condition the other way'),
    ('ternary', re.compile(r'\s\?\s'),
     'no ternary operator: write if, elsif and else'),
    ('word-operator', re.compile(r'(?<![:.\w])(and|or|not)\b(?!:)'),
     'use &&, || and ! in place of and, or and not'),
    ('brace-block', re.compile(r'(?:[\w?!)\]])\s*\{(?!\s*\})(?=\s*\|)|(?:[\w?!)])\s*\{\s*\S'),
     'no { } block: write do |name| ... end'),
    ('numbered-parameter', re.compile(r'(?<![:.\w@$])(_[1-9]|it)\b(?![:?!(])'),
     'name a block\'s parameter: do |name|, not _1 or it'),
    ('symbol-block', re.compile(r'&:\w|&method\('),
     'no &:symbol or &method(...): write a block'),
    ('or-assign', re.compile(r'\|\|=|&&='),
     'no ||= or &&=: write the if'),
    ('safe-navigation', re.compile(r'&\.'),
     'no &.: compare with nil'),
    ('multiple-assignment', re.compile(r'^\s*[@$]?\w+\s*,\s*[@$]?\w+[\w\s,@$*]*=(?![=~>])'),
     'one assignment a statement'),
    ('percent-literal', re.compile(r'(?<![\w)\]\s])%[wWiIqQrsx]?[\[({<|!/]|%[wWiIqQrsx][\[({<|!/]'),
     'no percent literals: write the Array or the String'),
    ('semicolon', re.compile(r';'),
     'one statement a line'),
    ('stabby-lambda', re.compile(r'->'),
     'no ->: write lambda do |name| ... end'),
    ('endless-def', re.compile(r'^\s*def\s+[\w.?!]+(\([^)]*\))?\s*=(?!=)'),
     'no endless def: write def ... end'),
    ('def-parentheses', re.compile(r'^\s*def\s+(self\.)?[\w?!=\]\[]+\s+[^=\s]'),
     'parentheses around a def\'s parameters'),
]


def statement_rules(line):
    """The faults of one line, as (rule, message)."""
    faults = []
    code = line.code
    stripped = code.strip()
    if line.single_quoted:
        faults.append(('single-quote', 'write strings in double quotes'))
    for interpolation in line.interpolations:
        if not PLAIN_NAME.match(interpolation):
            faults.append(('interpolation', f'interpolate only a plain name, not #{{{interpolation}}}'))
    for name, pattern, message in RULES:
        if pattern.search(code):
            faults.append((name, message))
    first = stripped.split(' ', 1)[0] if stripped else ''
    for modifier in ('if', 'unless', 'while', 'until', 'rescue'):
        for match in re.finditer(r'(?<![:.\w])' + modifier + r'\b(?!:)', code):
            if code[:match.start()].strip() != '':
                faults.append(('modifier', f'no {modifier} modifier: write the {modifier} on its own line'))
                break
    if first == 'rescue':
        if not re.match(r'^rescue\s+[A-Z][\w:]*(\s*,\s*[A-Z][\w:]*)*\s*=>\s*[a-z_]\w*$', stripped):
            faults.append(('rescue', 'rescue a named class into a name: rescue Error => error'))
    for word in METAPROGRAMMING:
        if re.search(r'(?<![:\w])' + re.escape(word) + r'(?![\w?!:])', code):
            faults.append(('metaprogramming', f'no {word}: write what it would do'))
    if any(rule == 'percent-literal' for rule, _ in faults):
        # A percent literal's words are not calls.
        return faults
    for match in re.finditer(r'(?<![.\w:@$])(?<!def )([a-z_][A-Za-z0-9_]*[?!]?)[ \t]+(?=["\'\[:\d@$A-Za-z_])', code):
        word = match.group(1)
        following = code[match.end():].split(' ', 1)[0]
        following_word = re.match(r'[a-z_]+', following)
        if word in KEYWORDS:
            continue
        if following.startswith(':') and not following.startswith('::') and following[1:2] in (' ', ''):
            continue
        if following_word and following_word.group(0) in KEYWORDS and \
                following_word.group(0) not in ('self', 'nil', 'true', 'false'):
            continue
        before = code[:match.start()].rstrip()
        if before.endswith('|') or before.endswith('def'):
            continue
        faults.append(('call-parentheses', f'parentheses around the arguments of {word}'))
        break
    return faults


def file_rules(path, lines):
    """The faults of a file as a whole: one class, named after the file."""
    classes = []
    modules = []
    for line in lines:
        match = re.match(r'^\s*class\s+([A-Z][\w:]*)', line.code)
        if match:
            classes.append(match.group(1).split('::')[-1])
        match = re.match(r'^\s*module\s+([A-Z][\w:]*)', line.code)
        if match:
            modules.append(match.group(1).split('::')[-1])
    faults = []
    stem = path.stem
    if len(classes) > 1:
        faults.append((1, 'one-class', f'one class a file: {", ".join(classes)}'))
    elif len(classes) == 1:
        if snake_case(classes[0]) != stem:
            faults.append((1, 'file-name', f'{classes[0]} belongs in {snake_case(classes[0])}.rb'))
    elif len(modules) == 1 and snake_case(modules[0]) != stem:
        faults.append((1, 'file-name', f'{modules[0]} belongs in {snake_case(modules[0])}.rb'))
    return faults


def snake_case(name):
    return re.sub(r'(?<!^)(?=[A-Z])', '_', name).lower()


def check_lines(texts, first_number=1):
    """The faults of lines of Ruby, as (line number, rule, message)."""
    faults = []
    lines = [Line(first_number + index, text) for index, text in enumerate(texts)]
    for line in lines:
        for rule, message in statement_rules(line):
            faults.append((line.number, rule, message))
    return lines, faults


def ruby_blocks_of_markdown(text):
    """Each ```ruby block of Markdown: (first line number, lines)."""
    blocks = []
    lines = text.splitlines()
    index = 0
    while index < len(lines):
        if lines[index].strip() == '```ruby':
            start = index + 1
            end = start
            while end < len(lines) and lines[end].strip() != '```':
                end += 1
            blocks.append((start + 1, lines[start:end]))
            index = end
        index += 1
    return blocks


def ruby_blocks_of_header(text):
    """Each @code{.rb} block of a header's comments: (first line number, lines)."""
    blocks = []
    lines = text.splitlines()
    index = 0
    while index < len(lines):
        if '@code{.rb}' in lines[index]:
            start = index + 1
            end = start
            while end < len(lines) and '@endcode' not in lines[end]:
                end += 1
            body = [re.sub(r'^\s*\*( |$)', '', line) for line in lines[start:end]]
            blocks.append((start + 1, body))
            index = end
        index += 1
    return blocks


def project_files(root):
    listing = subprocess.run(['git', 'ls-files', '-z', '-c', '-o', '--exclude-standard'],
                             cwd=root, capture_output=True, check=True)
    names = sorted(set(name for name in listing.stdout.decode('utf-8').split('\0') if name))
    return [name for name in names
            if not name.startswith(OUT_OF_SCOPE) and (root / name).is_file()]


def check(root):
    faults = []
    for name in project_files(root):
        path = root / name
        if name.endswith('.rb'):
            texts = path.read_text(encoding='utf-8').splitlines()
            lines, found = check_lines(texts)
            for number, rule, message in found + file_rules(path, lines):
                faults.append(f'{name}:{number}: {rule}: {message}')
        elif name.endswith('.md') or (name.startswith('include/') and name.endswith('.h')):
            text = path.read_text(encoding='utf-8')
            blocks = ruby_blocks_of_markdown(text) if name.endswith('.md') else \
                ruby_blocks_of_header(text)
            for first, texts in blocks:
                _, found = check_lines(texts, first)
                for number, rule, message in found:
                    faults.append(f'{name}:{number}: {rule}: {message}')
    return faults


# Lines with the rules they break; a line that breaks none has no rules.
SELF_TEST = [
    ('property(:speed, :float, default: 12.0)', []),
    ('scene.spawn("enemy", under: self)', []),
    ('def update(dt)', []),
    ('def ready', []),
    ('if count == 0', []),
    ('elsif target == nil', []),
    ('targets.each do |target|', []),
    ('@cooldown = @cooldown - dt', []),
    ('self.emit(:fired, target)', []),
    ('return', []),
    ('return nil', []),
    ('"#{name} has #{count}"', []),
    ('rescue LoadError => error', []),
    ('x = { speed: 1 }', []),
    ('Check.that(list.empty? && done, "done")', []),
    ('class Turret < Badger::Actor', []),
    ('raise(RuntimeError, "jammed")', []),
    ('while true', []),
    ('lambda do |*arguments|', []),
    ('respond_to?(:eval, true)', []),
    ('# a comment may say unless, and; anything', []),
    ('"a string may say unless; and ? or : anything"', []),
    ('x = 1 if y', ['modifier']),
    ('return unless ready', ['unless', 'modifier']),
    ('unless ready', ['unless']),
    ('until done', ['until']),
    ('a = b ? c : d', ['ternary']),
    ('if a and b', ['word-operator']),
    ('if not ready', ['word-operator']),
    ('list.each { |x| p(x) }', ['brace-block']),
    ('loop { tick }', ['brace-block']),
    ('list.map { _1 * 2 }', ['brace-block', 'numbered-parameter']),
    ('list.each do puts(it) end', ['numbered-parameter']),
    ('list.map(&:name)', ['symbol-block']),
    ('@cache ||= {}', ['or-assign']),
    ('target&.damage(1)', ['safe-navigation']),
    ('a, b = 1, 2', ['multiple-assignment']),
    ('names = %w[a b]', ['percent-literal']),
    ('x = 1; y = 2', ['semicolon']),
    ('handler = ->(x) do', ['stabby-lambda']),
    ('def speed = 5', ['endless-def']),
    ('def update dt', ['def-parentheses']),
    ("name = 'Swift'", ['single-quote']),
    ('"#{ship.name}"', ['interpolation']),
    ('rescue', ['rescue']),
    ('rescue => error', ['rescue']),
    ('rescue LoadError', ['rescue']),
    ('value = risky rescue nil', ['modifier']),
    ('target.send(:fire)', ['metaprogramming']),
    ('define_method(:fire) do', ['metaprogramming']),
    ('property :speed, :float', ['call-parentheses']),
    ('require "ship"', ['call-parentheses']),
    ('raise ArgumentError, "no"', ['call-parentheses']),
    ('puts "hello"', ['call-parentheses']),
]

SELF_TEST_FILES = [
    ('ship.rb', ['class Ship < Badger::Actor', 'end'], []),
    ('ships.rb', ['class Ship', 'end', 'class Boss', 'end'], ['one-class']),
    ('ship.rb', ['class Turret', 'end'], ['file-name']),
    ('turret.rb', ['module Enemy', '  class Turret', '  end', 'end'], []),
    ('engine.rb', ['module Engine', 'end'], []),
    ('loader.rb', ['require("ship")'], []),
]


def self_test():
    failures = 0
    for text, expected in SELF_TEST:
        _, found = check_lines([text])
        rules = sorted(set(rule for _, rule, _ in found))
        if rules != sorted(expected):
            print(f'self-test: {text!r}: expected {sorted(expected)}, found {rules}')
            failures += 1
    for name, texts, expected in SELF_TEST_FILES:
        lines, _ = check_lines(texts)
        rules = sorted(rule for _, rule, _ in file_rules(Path(name), lines))
        if rules != sorted(expected):
            print(f'self-test: {name}: expected {sorted(expected)}, found {rules}')
            failures += 1
    markdown = 'text\n```ruby\nx = 1 if y\n```\n'
    blocks = ruby_blocks_of_markdown(markdown)
    if blocks != [(3, ['x = 1 if y'])]:
        print(f'self-test: a Markdown block: found {blocks}')
        failures += 1
    header = '/**\n * @code{.rb}\n * def ready\n * @endcode\n */\n'
    blocks = ruby_blocks_of_header(header)
    if blocks != [(3, ['def ready'])]:
        print(f'self-test: a header block: found {blocks}')
        failures += 1
    total = len(SELF_TEST) + len(SELF_TEST_FILES) + 2
    if failures:
        print(f'self-test: {failures} of {total} failed')
        return 1
    print(f'self-test: all {total} passed')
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
        print(f'{len(faults)} lines of Ruby are not written as AGENTS.md\'s "Ruby style" asks.')
        return 1
    print('The project\'s Ruby is written as AGENTS.md\'s "Ruby style" asks.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
