"""Read the public headers: each exported function, its signature and its comment.

This is a module, not a program. `tools/check_api_docs.py` and
`tools/c_cheatsheet.py` import it, so that the check and the cheat sheet read
a header the same way.

A function is a declaration that begins a line with `TB_API`, and, for a
caller that asks for them, a definition that begins one with `static inline`.
Its comment is the `/** ... */` that ends just before it. A comment is split
into its first sentence (its purpose) and the sections its block tags open:
`@param`, `@return` and `@par <title>`. Tags may share a line, as in
`@param store Required. @param slot The slot's name.`
"""
import re
from pathlib import Path

COMMENT = re.compile(r'/\*\*.*?\*/', re.DOTALL)
# What stands between `TB_API` and the name is the return type. It may end
# the line, with the name on the next.
DECLARATION = re.compile(r'^TB_API\b(?P<type>[^;{}()=]*?)\b(?P<name>tb_[a-z0-9_]+)\s*\(',
                         re.MULTILINE)
# A function a header defines itself, such as the small mathematics of math.h.
INLINE = re.compile(r'^static\s+inline\b(?P<type>[^;{}()=]*?)\b(?P<name>tb_[a-z0-9_]+)\s*\(',
                    re.MULTILINE)
# The tags that open a section of a comment, and so end the one before.
BLOCK_TAG = re.compile(
    r'@(brief|param|returns?|retval|par|note|warning|see|sa|code|endcode|pre|post|file|name|'
    r'details|since|deprecated|attention|todo|defgroup|ingroup|addtogroup)\b')
PARAMETER_TAG = re.compile(r'(?:\[[^\]]*\])?\s+([A-Za-z_][A-Za-z0-9_]*(?:\s*,\s*[A-Za-z_]\w*)*)')
IDENTIFIER = re.compile(r'[A-Za-z_][A-Za-z0-9_]*')
# Words of a return type that say nothing of what is returned.
TYPE_NOISE = {'_Noreturn', 'extern', 'TB_NORETURN'}
# A sentence ends at a full stop that white space or the end follows. A full
# stop inside `1.5`, `e.g.` or `badger/file.h` ends none.
SENTENCE_END = re.compile(r'(?<![ (]e\.g)(?<![ (]i\.e)[.](?=\s|$)')


class Function:
    """One exported function of a header."""

    def __init__(self, name, line, return_type, parameters, signature, comment):
        self.name = name
        self.line = line
        self.return_type = return_type      # 'void', 'const char *', 'tb_fs_result'
        self.parameters = parameters        # [(name, declaration)]; '...' is left out
        self.signature = signature          # The declaration on one line, without TB_API.
        self.comment = comment              # A Comment, or None when it has none.


class Comment:
    """A documentation comment, split into its purpose and its sections."""

    def __init__(self, raw):
        self.text = plain(raw)
        self.purpose = ''
        self.parameters = {}    # name -> text
        self.returns = None     # text, or None when it has no @return
        self.paragraphs = {}    # the first word of an @par title, lower case -> text
        tags = list(BLOCK_TAG.finditer(self.text))
        lead = self.text[:tags[0].start()] if tags else self.text
        brief = None
        for index, tag in enumerate(tags):
            end = tags[index + 1].start() if index + 1 < len(tags) else len(self.text)
            body = self.text[tag.end():end]
            kind = tag.group(1)
            if kind == 'brief' and brief is None:
                brief = body
            elif kind == 'param':
                named = PARAMETER_TAG.match(body)
                if named is not None:
                    for name in re.split(r'\s*,\s*', named.group(1)):
                        self.parameters[name] = body[named.end():].strip()
            elif kind in ('return', 'returns', 'retval'):
                self.returns = ((self.returns or '') + ' ' + body).strip()
            elif kind == 'par':
                words = body.split(None, 1)
                if words:
                    self.paragraphs[words[0].lower().rstrip('.:')] = (
                        words[1].strip() if len(words) > 1 else '')
        self.purpose = first_sentence(brief if brief is not None else lead)


def plain(raw):
    """A comment without its opening, its closing and the star that begins each line."""
    body = raw.strip()
    body = body[3:] if body.startswith('/**') else body
    body = body[:-2] if body.endswith('*/') else body
    lines = [re.sub(r'^\s*\*+ ?', '', line) for line in body.split('\n')]
    return '\n'.join(lines).strip()


def first_sentence(text):
    """The first sentence of a text on one line, or '' when it has none."""
    paragraph = re.split(r'\n\s*\n', text.strip(), maxsplit=1)[0]
    line = ' '.join(paragraph.split())
    end = SENTENCE_END.search(line)
    return line[:end.end()] if end is not None else line


def matching_parenthesis(text, opening):
    """The index of the parenthesis that closes the one at `opening`."""
    depth = 0
    for index in range(opening, len(text)):
        if text[index] == '(':
            depth += 1
        elif text[index] == ')':
            depth -= 1
            if depth == 0:
                return index
    return -1


def split_parameters(text):
    """The parameters of a declaration, split at the commas outside parentheses."""
    parts = []
    depth = 0
    start = 0
    for index, character in enumerate(text):
        if character in '([':
            depth += 1
        elif character in ')]':
            depth -= 1
        elif character == ',' and depth == 0:
            parts.append(text[start:index])
            start = index + 1
    parts.append(text[start:])
    return [' '.join(part.split()) for part in parts if part.strip()]


def parameter_name(declaration):
    """The name a parameter's declaration gives it, or None for `void` and `...`."""
    if declaration in ('void', '...'):
        return None
    pointer = re.search(r'\(\s*\*+\s*(?:const\s+)?([A-Za-z_][A-Za-z0-9_]*)\s*\)', declaration)
    if pointer is not None:
        return pointer.group(1)
    without_array = re.sub(r'\[[^\]]*\]', '', declaration)
    names = IDENTIFIER.findall(without_array)
    return names[-1] if names else None


def return_type(text):
    """A return type on one line, without the words that say nothing of the value."""
    words = [word for word in text.split() if word not in TYPE_NOISE]
    return re.sub(r'\*\s+(?=\*)', '*', ' '.join(words))


def functions(text, inline=False):
    """Every exported function of a header's text, in the order it declares them.

    With `inline`, the functions the header defines as `static inline` too.
    """
    comments = list(COMMENT.finditer(text))
    ends = {found.end(): found for found in comments}
    found_functions = []
    declarations = list(DECLARATION.finditer(text))
    if inline:
        declarations = sorted(declarations + list(INLINE.finditer(text)),
                              key=lambda found: found.start())
    for declaration in declarations:
        opening = declaration.end() - 1
        closing = matching_parenthesis(text, opening)
        if closing < 0:
            continue
        declarations = split_parameters(text[opening + 1:closing])
        parameters = []
        for part in declarations:
            name = parameter_name(part)
            if name is not None:
                parameters.append((name, part))
        returned = return_type(declaration.group('type'))
        joined = ', '.join(declarations) if declarations else 'void'
        spaced = returned if returned.endswith('*') else returned + ' '
        signature = f'{spaced}{declaration.group("name")}({joined})'
        # The comment of a declaration is the one that ends just before it.
        before = len(text[:declaration.start()].rstrip())
        own = ends.get(before)
        if own is not None and '@file' in own.group(0):
            own = None
        found_functions.append(Function(
            declaration.group('name'), text.count('\n', 0, declaration.start()) + 1, returned,
            parameters, signature, Comment(own.group(0)) if own is not None else None))
    return found_functions


def file_comment(text):
    """The comment that opens a header, the one with `@file`, or None."""
    for found in COMMENT.finditer(text):
        if '@file' in found.group(0):
            return Comment(found.group(0))
    return None


def headers(root):
    """The public headers of a checkout, sorted by name."""
    return sorted((Path(root) / 'include' / 'badger').glob('*.h'))
