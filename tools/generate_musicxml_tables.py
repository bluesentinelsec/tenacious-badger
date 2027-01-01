"""Write the tables the MusicXML validator checks a score by, from the W3C's schema.

The schema is not in this repository. Get musicxml.xsd, xlink.xsd and xml.xsd of the tag
v4.0 from https://github.com/w3c/musicxml, then run:

    python3 tools/generate_musicxml_tables.py --schema DIRECTORY

and format what it writes with clang-format. The content of each type becomes a
deterministic automaton: a state for each place among an element's children, with a move for
each child that may come next.
"""
import argparse
import collections
import functools
import re
import xml.etree.ElementTree as ElementTree
from pathlib import Path

XS = '{http://www.w3.org/2001/XMLSchema}'
NONE = 0xFFFF
BASES = {'xs:string': 'STRING', 'xs:token': 'TOKEN', 'xs:NMTOKEN': 'NMTOKEN', 'xs:decimal': 'DECIMAL',
         'xs:integer': 'INTEGER', 'xs:nonNegativeInteger': 'NON_NEGATIVE', 'xs:positiveInteger': 'POSITIVE',
         'xs:date': 'DATE', 'xs:ID': 'ID', 'xs:IDREF': 'IDREF', 'xs:anyURI': 'URI', 'xs:language': 'LANGUAGE'}
# Only words are ever restricted from it here, for which the two are alike.
BASES['xs:NCName'] = 'NMTOKEN'
# Each pattern of the schema and the name of the C function that checks it.
PATTERNS = {r'#[\dA-F]{6}([\dA-F][\dA-F])?': 'COLOR',
            r'[^,]+(, ?[^,]+)*': 'COMMA_SEPARATED',
            r'(acc|medRenFla|medRenNatura|medRenShar|kievanAccidental)(\c+)': 'ACCIDENTAL_GLYPH',
            r'coda\c*': 'CODA_GLYPH', r'lyrics\c+': 'LYRICS_GLYPH', r'pict\c+': 'PICTOGRAM_GLYPH',
            r'segno\c*': 'SEGNO_GLYPH', r'(wiggle\c+)|(guitar\c*VibratoStroke)': 'WAVY_LINE_GLYPH',
            r'[1-9][0-9]*(, ?[1-9][0-9]*)*': 'TIME_ONLY', r'[^:Z]*': 'NO_TIME_ZONE',
            r'([ ]*)|([1-9][0-9]*(, ?[1-9][0-9]*)*)': 'ENDING_NUMBER'}


def tag(element):
    return element.tag.split('}')[1]


def children(element):
    return [child for child in element if tag(child) != 'annotation']


class Automaton:
    """A content model as positions, one for each element particle, and what may follow each."""

    def __init__(self, groups):
        self.groups = groups
        self.symbols = [None]
        self.follow = collections.defaultdict(set)

    def sequence(self, first, second):
        for position in first[2]:
            self.follow[position] |= second[1]
        return (first[0] and second[0], first[1] | (second[1] if first[0] else set()),
                second[2] | (first[2] if second[0] else set()))

    def particle(self, element):
        least = int(element.get('minOccurs', '1'))
        most = element.get('maxOccurs', '1')
        result = (True, set(), set())
        for _ in range(least):
            result = self.sequence(result, self.once(element))
        if most == 'unbounded':
            again = self.once(element)
            for position in again[2]:
                self.follow[position] |= again[1]
            return self.sequence(result, (True, again[1], again[2]))
        optional = (True, set(), set())
        for _ in range(int(most) - least):
            optional = self.sequence(self.once(element), optional)
            optional = (True, optional[1], optional[2])
        return self.sequence(result, optional)

    def once(self, element):
        kind = tag(element)
        if kind == 'element':
            self.symbols.append(element)
            return False, {len(self.symbols) - 1}, {len(self.symbols) - 1}
        if kind == 'group' and element.get('ref'):
            return self.members(self.groups[element.get('ref')], False)
        return self.members(element, kind == 'choice')

    def members(self, element, choice):
        result = None
        for child in children(element):
            if tag(child) not in ('element', 'group', 'sequence', 'choice'):
                raise RuntimeError(f'content that is not expected: {tag(child)}')
            part = self.particle(child)
            if result is None:
                result = part
            elif choice:
                result = (result[0] or part[0], result[1] | part[1], result[2] | part[2])
            else:
                result = self.sequence(result, part)
        return result or (True, set(), set())

    def states(self, particles, type_of):
        """The smallest deterministic automaton: (accepting, [(name, type, next state)]) for each state."""
        whole = (True, set(), set())
        for particle in particles:
            whole = self.sequence(whole, self.particle(particle))
        self.follow[0] = whole[1]
        accepting = whole[2] | ({0} if whole[0] else set())
        numbers = {frozenset([0]): 0}
        waiting = [frozenset([0])]
        states = []
        while waiting:
            state = waiting.pop(0)
            moves = collections.defaultdict(set)
            for position in state:
                for after in self.follow[position]:
                    moves[self.symbols[after].get('name')].add(after)
            found = []
            for name in sorted(moves):
                types = {type_of(self.symbols[position]) for position in moves[name]}
                if len(types) != 1:
                    raise RuntimeError(f'{name} is of several types in one place')
                target = frozenset(moves[name])
                if target not in numbers:
                    numbers[target] = len(numbers)
                    waiting.append(target)
                found.append((name, types.pop(), numbers[target]))
            states.append((bool(state & accepting), found))
        return smallest(states)


def smallest(states):
    classes = [int(accepting) for accepting, _ in states]
    while True:
        known = {}
        refined = [known.setdefault((classes[index], tuple((name, kind, classes[to]) for name, kind, to in moves)),
                                    len(known)) for index, (_, moves) in enumerate(states)]
        done = len(set(refined)) == len(set(classes))
        classes = refined
        if done:
            break
    first = {}
    for index, number in enumerate(classes):
        first.setdefault(number, index)
    return [(states[first[number]][0], [(name, kind, classes[to]) for name, kind, to in states[first[number]][1]])
            for number in range(len(first))]


class Schema:
    def __init__(self, directory):
        self.root = ElementTree.parse(directory / 'musicxml.xsd').getroot()
        self.named = {kind: {element.get('name'): element for element in self.root if tag(element) == kind}
                      for kind in ('complexType', 'simpleType', 'group', 'attributeGroup')}
        self.foreign = {'xml:' + element.get('name'): element
                        for element in ElementTree.parse(directory / 'xml.xsd').getroot() if tag(element) == 'attribute'}
        self.foreign.update(('xlink:' + element.get('name'), element) for element in
                            ElementTree.parse(directory / 'xlink.xsd').getroot() if tag(element) == 'attribute')
        self.values, self.value_numbers = [], {}
        self.types, self.type_numbers = [], {}
        self.waiting = collections.deque()

    # --- what a text may be ---

    def value(self, name):
        """The number of a named simple type."""
        if name not in self.value_numbers:
            if name in BASES:
                row = {'base': BASES[name]}
            else:
                row = self.restricted(self.named['simpleType'][name])
            row['name'] = name
            self.value_numbers[name] = len(self.values)
            self.values.append(row)
        return self.value_numbers[name]

    def anonymous_value(self, element, name):
        if name not in self.value_numbers:
            row = self.restricted(element, name)
            row['name'] = name
            self.value_numbers[name] = len(self.values)
            self.values.append(row)
        return self.value_numbers[name]

    def restricted(self, element, name=None):
        rule = children(element)[0]
        if tag(rule) == 'union':
            members = [self.value(name) for name in (rule.get('memberTypes') or '').split()]
            members += [self.anonymous_value(child, (element.get('name') or name) + '/own') for child in children(rule)]
            if len(members) != 2:
                raise RuntimeError('a union of other than two')
            return {'base': 'UNION', 'members': members}
        base = rule.get('base')
        row = {'base': BASES[base]} if base in BASES else dict(self.restricted(self.named['simpleType'][base]))
        words = [child.get('value') for child in children(rule) if tag(child) == 'enumeration']
        if words:
            row['words'] = words
        for child in children(rule):
            kind, text = tag(child), child.get('value')
            if kind == 'pattern':
                if 'pattern' in row:
                    raise RuntimeError('two patterns')
                row['pattern'] = PATTERNS[text]
            elif kind in ('minInclusive', 'maxInclusive', 'minExclusive', 'minLength'):
                row[kind] = int(text)
                if kind == 'minLength' and row[kind] != 1:
                    raise RuntimeError('a length other than that of a text that is not empty')
            elif kind != 'enumeration':
                raise RuntimeError(f'a rule that is not expected: {kind}')
        return row

    # --- what an element may hold ---

    def attributes(self, element, found):
        for child in children(element):
            if tag(child) == 'attributeGroup':
                self.attributes(self.named['attributeGroup'][child.get('ref')], found)
            elif tag(child) == 'attribute':
                name = child.get('ref') or child.get('name')
                rule = self.foreign[name] if child.get('ref') else child
                own = rule.find(XS + 'simpleType')
                if own is not None:
                    value = self.anonymous_value(own, name)
                else:
                    value = self.value(rule.get('type'))
                found[name] = (value, child.get('use') == 'required')

    def type(self, name, element):
        if name not in self.type_numbers:
            self.type_numbers[name] = len(self.types)
            self.types.append(None)
            self.waiting.append((name, element))
        return self.type_numbers[name]

    def type_of(self, element):
        """The number of the type of an element's declaration."""
        own = element.find(XS + 'complexType')
        if own is not None:
            # `part` and `measure` are of two types each, one in each kind of score.
            key = f"{element.get('name')}/{'own' if element.get('name') == 'directive' else id(own)}"
            return self.type(key, own)
        name = element.get('type') or 'xs:anyType'
        return self.type(name, self.named['complexType'].get(name))

    def finish(self):
        while self.waiting:
            name, element = self.waiting.popleft()
            found, particles = {}, []
            text = self.gather(name, element, found, particles)
            states = Automaton(self.named['group']).states(particles, self.type_of) if text is None else []
            self.types[self.type_numbers[name]] = {'name': name.split('/')[0], 'text': text, 'attributes': found,
                                                   'states': states}

    def gather(self, name, element, attributes, particles):
        """Collect a type's attributes and particles, its base's first; its text's type, or None."""
        if element is None:
            return self.value(name)
        text = None
        for kind in ('simpleContent', 'complexContent'):
            content = element.find(XS + kind)
            if content is not None:
                extension = children(content)[0]
                if tag(extension) != 'extension':
                    raise RuntimeError('a restriction of a type')
                base = extension.get('base')
                text = self.gather(base, self.named['complexType'].get(base), attributes, particles)
                element = extension
        for child in children(element):
            if tag(child) in ('group', 'sequence', 'choice'):
                particles.append(child)
        self.attributes(element, attributes)
        return text


def identifier(name):
    return re.sub(r'[^A-Z0-9]', '_', name.upper())


def table(kind, name, rows):
    return [f'const {kind} {name}[] = {{'] + [f'    {row},' for row in rows] + ['};', '']


@functools.cache
def depth_within(children_of, number):
    return 1 + max((depth_within(children_of, child) for child in children_of[number]), default=0)


def depth_of(types, number):
    """How deep a type's elements nest. A type that held itself would never end, and is refused."""
    return depth_within(tuple(tuple(sorted({child for _, moves in kind['states'] for _, child, _ in moves}))
                              for kind in types), number)


def write(schema, output):
    roots = [element for element in schema.root if tag(element) == 'element']
    tops = [(element.get('name'), schema.type_of(element)) for element in roots]
    schema.finish()
    elements = sorted({name for kind in schema.types for _, moves in kind['states'] for name, _, _ in moves}
                      | {name for name, _ in tops})
    attributes = sorted({name for kind in schema.types for name in kind['attributes']})
    element_numbers = {name: number for number, name in enumerate(elements)}
    attribute_numbers = {name: number for number, name in enumerate(attributes)}
    words, moves, states, allowed, types, values = [], [], [], [], [], []
    for row in schema.values:
        start = len(words)
        words += row.get('words', [])
        least = row.get('minInclusive', row.get('minExclusive', row.get('minLength')))
        most = row.get('maxInclusive')
        limits = [flag for flag, key in (('TB_MX_AT_LEAST', 'minInclusive'), ('TB_MX_MORE_THAN', 'minExclusive'),
                                         ('TB_MX_LENGTH', 'minLength'), ('TB_MX_AT_MOST', 'maxInclusive')) if key in row]
        members = row.get('members', [NONE, NONE])
        values.append(f"{{TB_TEXT_INIT(\"{row['name'].split('/')[0]}\"), TB_MX_{row['base']}, "
                      f"TB_MX_PATTERN_{row.get('pattern', 'NONE')}, {' | '.join(limits) or '0'}, {least or 0}, {most or 0}, "
                      f"{start}, {len(words) - start}, {{{members[0]}, {members[1]}}}}}")
    for kind in schema.types:
        first_state, first_attribute = len(states), len(allowed)
        for accepting, found in kind['states']:
            states.append(f"{{{len(moves)}, {len(found)}, {'true' if accepting else 'false'}}}")
            moves += [f'{{{element_numbers[name]}, {number}, {to}}}' for name, number, to in found]
        for name, (value, required) in sorted(kind['attributes'].items()):
            allowed.append(f"{{{attribute_numbers[name]}, {value}, {'true' if required else 'false'}}}")
        text = NONE if kind['text'] is None else kind['text']
        types.append(f"{{{first_state}, {first_attribute}, {len(allowed) - first_attribute}, {text}}}")
    note = ['/* Generated by tools/generate_musicxml_tables.py from the schema of MusicXML 4.0; do not',
            ' * edit by hand. The schema is (c) the Contributors to the MusicXML Specification,',
            ' * published by the W3C Music Notation Community Group under the W3C Community Final',
            ' * Specification Agreement. */']
    lines = note + ['#include "musicxml_tables.h"', '']
    lines += table('tb_text', 'tb_mx_elements', [f'TB_TEXT_INIT("{name}")' for name in elements])
    lines += table('tb_text', 'tb_mx_attributes', [f'TB_TEXT_INIT("{name}")' for name in attributes])
    lines += table('tb_text', 'tb_mx_words', [f'TB_TEXT_INIT("{word}")' for word in words])
    lines += table('tb_mx_value', 'tb_mx_values', values)
    lines += table('tb_mx_move', 'tb_mx_moves', moves)
    lines += table('tb_mx_state', 'tb_mx_states', states)
    lines += table('tb_mx_allowed', 'tb_mx_allowed_attributes', allowed)
    lines += table('tb_mx_type', 'tb_mx_types', types)
    (output / 'musicxml_tables.c').write_text('\n'.join(lines), encoding='utf-8', newline='\n')
    names = note + ['#ifndef TB_MUSICXML_NAMES_H', '#define TB_MUSICXML_NAMES_H', '']
    names += ['/* Every element, by its number in tb_mx_elements. */', 'typedef enum tb_mx_element', '{']
    names += [f'    TB_MX_E_{identifier(name)},' for name in elements] + ['    TB_MX_ELEMENT_COUNT', '} tb_mx_element;', '']
    names += ['/* Every attribute, by its number in tb_mx_attributes. */', 'typedef enum tb_mx_attribute', '{']
    names += [f'    TB_MX_A_{identifier(name)},' for name in attributes] + ['    TB_MX_ATTRIBUTE_COUNT', '} tb_mx_attribute;', '']
    most = max(len(kind['attributes']) for kind in schema.types)
    if most > 32:
        raise RuntimeError('more attributes than a set of 32 bits holds')
    depth = max(depth_of(schema.types, number) for _, number in tops)
    names += ['/* How deep the elements of a score nest, and the most attributes of one. */',
              f'#define TB_MX_MAX_DEPTH {depth}', f'#define TB_MX_MAX_ATTRIBUTES {most}', '']
    names += ['/* The types of the two elements a score may be. */', 'enum', '{']
    names += [f'    TB_MX_T_{identifier(name)} = {number},' for name, number in tops] + ['};', '', '#endif', '']
    (output / 'musicxml_names.h').write_text('\n'.join(names), encoding='utf-8', newline='\n')
    print(f'{depth} deep, {len(elements)} elements, {len(attributes)} attributes, {len(types)} types, {len(states)} states, '
          f'{len(moves)} moves, {len(values)} kinds of value, {len(words)} words')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--schema', type=Path, required=True, help='the directory of musicxml.xsd')
    parser.add_argument('--output', type=Path, default=Path(__file__).resolve().parents[1] / 'src/music')
    arguments = parser.parse_args()
    write(Schema(arguments.schema), arguments.output)


if __name__ == '__main__':
    main()
