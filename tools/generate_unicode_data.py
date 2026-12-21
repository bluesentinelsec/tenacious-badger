"""Write src/core/unicode_data.c: the Unicode properties regular expressions
need, as tables of ranges, and simple case folding.

The data is the Unicode Character Database's, read through Perl's
Unicode::UCD, which every Perl since 5.8 carries, so the generator fetches
nothing. The tables are committed, so that the build needs neither Perl nor
Python; tests/core/unicode_data_test.c checks known values and the tables'
order, so a hand edit is caught.

What is written:

- General categories: the major classes L, M, N, P, S and Z, and the
  subclasses a pattern most often wants (Lu, Ll, Lt, Lm, Lo, Mn, Nd, Nl, No,
  Pc, Pd, Ps, Pe, Po, Sm, Sc, Zs).
- Scripts: a set of the most used, chosen in decision 0039.
- White_Space, for \\s over Unicode.
- Simple case folding (CaseFolding.txt, statuses C and S), as orbits: for
  each code point that has others of the same fold, those others.

Run from the repository root: python tools/generate_unicode_data.py
"""

import json
import subprocess
from pathlib import Path

OUTPUT = Path('src/core/unicode_data.c')

# (canonical name, long name, the Perl property that gives it)
CATEGORIES = [
    ('L', 'Letter'), ('Lu', 'Uppercase_Letter'), ('Ll', 'Lowercase_Letter'),
    ('Lt', 'Titlecase_Letter'), ('Lm', 'Modifier_Letter'), ('Lo', 'Other_Letter'),
    ('M', 'Mark'), ('Mn', 'Nonspacing_Mark'),
    ('N', 'Number'), ('Nd', 'Decimal_Number'), ('Nl', 'Letter_Number'), ('No', 'Other_Number'),
    ('P', 'Punctuation'), ('Pc', 'Connector_Punctuation'), ('Pd', 'Dash_Punctuation'),
    ('Ps', 'Open_Punctuation'), ('Pe', 'Close_Punctuation'), ('Po', 'Other_Punctuation'),
    ('S', 'Symbol'), ('Sm', 'Math_Symbol'), ('Sc', 'Currency_Symbol'),
    ('Z', 'Separator'), ('Zs', 'Space_Separator'),
]

SCRIPTS = [
    'Latin', 'Greek', 'Cyrillic', 'Armenian', 'Hebrew', 'Arabic', 'Devanagari',
    'Bengali', 'Thai', 'Georgian', 'Hangul', 'Hiragana', 'Katakana', 'Han',
    'Common', 'Inherited',
]

PERL = r'''
use strict;
use warnings;
use Unicode::UCD qw(prop_invlist all_casefolds);
my @requests = @ARGV;
print "version ", Unicode::UCD::UnicodeVersion(), "\n";
for my $request (@requests) {
    my @list = prop_invlist($request);
    die "no property $request" unless @list;
    print "property $request ", join(' ', @list), "\n";
}
my $folds = all_casefolds();
for my $code (sort { $a <=> $b } keys %$folds) {
    my $entry = $folds->{$code};
    next unless $entry->{status} eq 'C' || $entry->{status} eq 'S';
    print "fold $code ", hex($entry->{simple} ne '' ? $entry->{simple} : $entry->{mapping}), "\n";
}
'''

UNICODE_LIMIT = 0x110000
PER_LINE = 4


def read_database():
    requests = ['General_Category=' + name for name, _ in CATEGORIES]
    requests += ['Script=' + name for name in SCRIPTS]
    requests.append('White_Space')
    output = subprocess.run(['perl', '-e', PERL, *requests], check=True,
                            capture_output=True, text=True).stdout
    version = ''
    properties = {}
    folds = {}
    for line in output.splitlines():
        kind, _, rest = line.partition(' ')
        if kind == 'version':
            version = rest
        elif kind == 'property':
            name, _, numbers = rest.partition(' ')
            properties[name] = [int(value) for value in numbers.split()]
        elif kind == 'fold':
            code, mapping = rest.split()
            folds[int(code)] = int(mapping)
    return version, properties, folds


def ranges_of(inversion_list):
    """An inversion list (starts of runs in and out) as inclusive ranges."""
    ranges = []
    for index in range(0, len(inversion_list), 2):
        first = inversion_list[index]
        if index + 1 < len(inversion_list):
            last = inversion_list[index + 1] - 1
        else:
            last = UNICODE_LIMIT - 1
        ranges.append((first, last))
    return ranges


def orbits_of(folds):
    """For each code point whose fold others share, those others, sorted."""
    classes = {}
    for code, target in folds.items():
        classes.setdefault(target, {target}).add(code)
    orbits = {}
    for members in classes.values():
        for code in members:
            orbits[code] = sorted(members - {code})
    return orbits


# The Unicode License's notice, which must appear with every copy of data
# derived from the database. It is in NOTICE too.
UNICODE_NOTICE = '''\
COPYRIGHT AND PERMISSION NOTICE

Copyright (c) 1991-2022 Unicode, Inc. All rights reserved.
Distributed under the Terms of Use in https://www.unicode.org/copyright.html.

Permission is hereby granted, free of charge, to any person obtaining
a copy of the Unicode data files and any associated documentation
(the "Data Files") or Unicode software and any associated documentation
(the "Software") to deal in the Data Files or Software
without restriction, including without limitation the rights to use,
copy, modify, merge, publish, distribute, and/or sell copies of
the Data Files or Software, and to permit persons to whom the Data Files
or Software are furnished to do so, provided that either
(a) this copyright and permission notice appear with all copies
of the Data Files or Software, or
(b) this copyright and permission notice appear in associated
Documentation.

THE DATA FILES AND SOFTWARE ARE PROVIDED "AS IS", WITHOUT WARRANTY OF
ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT OF THIRD PARTY RIGHTS.
IN NO EVENT SHALL THE COPYRIGHT HOLDER OR HOLDERS INCLUDED IN THIS
NOTICE BE LIABLE FOR ANY CLAIM, OR ANY SPECIAL INDIRECT OR CONSEQUENTIAL
DAMAGES, OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE,
DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER
TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
PERFORMANCE OF THE DATA FILES OR SOFTWARE.

Except as contained in this notice, the name of a copyright holder
shall not be used in advertising or otherwise to promote the sale,
use or other dealings in these Data Files or Software without prior
written authorization of the copyright holder.'''


def write(version, properties, folds):
    orbits = orbits_of(folds)
    widest = max(len(others) for others in orbits.values())
    lines = [
        '/* Generated by tools/generate_unicode_data.py from the Unicode Character',
        ' * Database, version ' + version + ', as Perl\'s Unicode::UCD carries it. Do not',
        ' * edit: run the generator.',
        ' *',
    ] + [(' * ' + line).rstrip() for line in UNICODE_NOTICE.split('\n')] + [
        ' */',
        '#include "unicode_data.h"',
        '',
        'const char tb_unicode_data_version[] = ' + json.dumps(version) + ';',
        '',
        'const tb_unicode_range tb_unicode_ranges[] = {',
    ]
    entries = []
    offset = 0

    def add_property(name, long_name, kind, key):
        nonlocal offset
        ranges = ranges_of(properties[key])
        for start in range(0, len(ranges), PER_LINE):
            chunk = ranges[start:start + PER_LINE]
            lines.append('    ' + ' '.join('{0x%X, 0x%X},' % pair for pair in chunk))
        entries.append('    {%s, %s, %s, %d, %d},' % (json.dumps(name), json.dumps(long_name),
                                                    kind, offset, len(ranges)))
        offset += len(ranges)

    for name, long_name in CATEGORIES:
        add_property(name, long_name, 'TB_UNICODE_CATEGORY', 'General_Category=' + name)
    for name in SCRIPTS:
        add_property(name, name, 'TB_UNICODE_SCRIPT', 'Script=' + name)
    add_property('White_Space', 'White_Space', 'TB_UNICODE_BINARY', 'White_Space')
    lines.append('};')
    lines.append('')
    lines.append('const size_t tb_unicode_range_count = sizeof(tb_unicode_ranges) / sizeof(tb_unicode_ranges[0]);')
    lines.append('')
    lines.append('const tb_unicode_property tb_unicode_properties[] = {')
    lines.extend(entries)
    lines.append('};')
    lines.append('')
    lines.append('const size_t tb_unicode_property_count =')
    lines.append('    sizeof(tb_unicode_properties) / sizeof(tb_unicode_properties[0]);')
    lines.append('')
    assert widest <= 3, 'a fold orbit wider than tb_unicode_fold holds'
    lines.append('const tb_unicode_fold tb_unicode_folds[] = {')
    for code in sorted(orbits):
        others = orbits[code]
        padded = ', '.join('0x%X' % value for value in others)
        lines.append('    {0x%X, %d, {%s}},' % (code, len(others), padded))
    lines.append('};')
    lines.append('')
    lines.append('const size_t tb_unicode_fold_count = sizeof(tb_unicode_folds) / sizeof(tb_unicode_folds[0]);')
    OUTPUT.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    print('wrote %s: %d ranges, %d properties, %d folds, Unicode %s'
          % (OUTPUT, offset, len(entries), len(orbits), version))


def main():
    version, properties, folds = read_database()
    write(version, properties, folds)


if __name__ == '__main__':
    main()
