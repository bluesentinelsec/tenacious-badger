"""Compare the benchmarks of two builds of the engine, or of one build with a baseline.

    python tools/compare_benchmarks.py --before <tb_bench> --after <tb_bench>
        [--rounds N] [--repeats N] [--margin RATIO] [--summary FILE] [module ...]
    python tools/compare_benchmarks.py --baseline <file> --after <tb_bench> [--rounds N] [module ...]
    python tools/compare_benchmarks.py --write-baseline <file> --after <tb_bench>
        [--rounds N] [--label TEXT] [module ...]
    python tools/compare_benchmarks.py --noise <tb_bench> [--rounds N] [module ...]
    python tools/compare_benchmarks.py --results <before> <after> [--margin RATIO]
    python tools/compare_benchmarks.py --self-test

Two builds are run alternately, round after round, on this machine: before,
after, before, after. That is the only comparison of two builds that means
anything: numbers from another machine, or from this one an hour ago, say
little about each other (see docs/benchmarks.md).

**What is compared.** Each round gives, for each case, the time of an
operation in its fastest run, in its middle run (the median), and at the
95th percentile. The medians are compared, and the 95th percentiles beside
them; a build too old to print them is compared by its fastest runs.

**When a case is said to have moved.** Both of these must hold:

1. *The rounds do not overlap.* Every round of one build is slower than
   every round of the other. Two builds of the same code overlap, unless
   chance orders all their rounds: once in ten comparisons with 3 rounds
   each, once in 126 with 5.
2. *The change is larger than the noise.* The noise of a case is the
   largest of two things, in either build: how far its rounds were apart,
   as a share of their middle; and how far its middle run was from its
   fastest within a round, which is how much the machine disturbed it even
   where there is one round only. The middles of the two builds must differ
   by more than twice the noise, and by more than the margin.

So the threshold is learned for each case from repeated runs of the same
build, and a case that this machine moves by a third between two runs of one
program is not reported for moving by a quarter.

**A baseline** is what `tb_bench --json` printed, once or several times
over, in one file: `--write-baseline` makes one with a round for each run.
`--baseline` compares a build with it. A baseline belongs to one machine and
is not kept in the repository.

A baseline was not run in turn with the build it is compared with, so the
machine may have been busier or quieter then. That shows as every case
moving together. The comparison finds how far the cases moved as a whole,
the middle of their ratios, says so, and then judges each case by how far
it moved beside the rest. A change that slows everything alike is therefore
reported as the whole having moved, not as cases: compare the two builds in
turn to tell it from the machine.

`--noise` runs one build against itself and lists how far each case moved:
how quiet this machine is today, and what margin means something on it.

A case is also reported when it is new, when it is gone, and when the blocks
an operation allocates changed, which is exact and has no noise. `--summary`
appends the same as Markdown to a file, which is how CI shows it on the page
of a run.

The exit status is 0 whatever is found: on a shared machine a case is slower
by chance, and a build that failed on it would teach people to ignore the
failure. `--fail-above RATIO` makes it 1 when a case is slower by more than
that ratio, for a machine that is quiet enough to mean it.
"""
import json
import subprocess
import sys
from pathlib import Path

DEFAULT_MARGIN = 1.05
DEFAULT_ROUNDS = 3

# A change must be this many times the noise of its case.
NOISE_FACTOR = 2.0

# Rounds of each build below which the order of the rounds says little: with
# one round of one and three of the other, chance alone puts them apart one
# time in two.
FEW_ROUNDS = 3

# The statistics of a case, the one that decides first. A build that prints
# only its fastest runs has only the last.
STATISTICS = ('median', 'p95', 'min')

# Blocks an operation that count as a change in what a case allocates.
ALLOCATION_STEP = 0.005

ORDER = {'slower': 0, 'slower tail': 1, 'allocates more': 2, 'gone': 3, 'faster': 4,
         'faster tail': 5, 'allocates less': 6, 'new': 7}


def middle(values):
    """The median: of an even number, half way between the two in the middle."""
    ordered = sorted(values)
    half = len(ordered) // 2
    if len(ordered) % 2 == 1:
        return ordered[half]
    return (ordered[half - 1] + ordered[half]) / 2


def parse_rounds(text):
    """The runs in what tb_bench printed, each as {(module, case, variant): {statistic: value}}.

    A run that printed records begins with its heading record, so a file of
    several runs gives several rounds. Lines in the older form, four fields
    separated by tabs, are one round of fastest times.
    """
    rounds = []
    current = None
    tabbed = {}
    for line in text.splitlines():
        if line.startswith('{'):
            try:
                record = json.loads(line)
            except ValueError:
                continue
            if 'tb_bench' in record:
                current = {}
                rounds.append(current)
                continue
            if 'module' not in record or 'min' not in record:
                continue
            if current is None:
                current = {}
                rounds.append(current)
            case = (record['module'], record['case'], record['variant'])
            current[case] = {name: record[name]
                             for name in STATISTICS + ('allocations',) if name in record}
            continue
        fields = line.split('\t')
        if len(fields) != 4:
            continue
        try:
            tabbed[tuple(fields[:3])] = {'min': float(fields[3])}
        except ValueError:
            continue
    if tabbed:
        rounds.append(tabbed)
    return rounds


def gather(rounds):
    """The rounds of a build as {case: {statistic: [a value for each round it ran in]}}."""
    series = {}
    for one in rounds:
        for case, statistics in one.items():
            into = series.setdefault(case, {})
            for name, value in statistics.items():
                into.setdefault(name, []).append(value)
    return series


def spread(values):
    """How far apart the rounds of one build were, as a share of their middle."""
    center = middle(values)
    if len(values) < 2 or center <= 0:
        return 0.0
    return (max(values) - min(values)) / center


def unrest(statistics):
    """How far a build's middle runs were from its fastest in the same round,
    as a share of the middle: what the machine did to the case meanwhile."""
    if 'median' not in statistics or 'min' not in statistics:
        return 0.0
    shares = [(median - fastest) / median
              for median, fastest in zip(statistics['median'], statistics['min']) if median > 0]
    return max(0.0, middle(shares)) if shares else 0.0


def judge(old, new, margin, floor=0.0):
    """Whether one statistic moved: ('slower' | 'faster' | None, before, after, ratio, noise).

    `floor` is noise known from elsewhere than the rounds: the least the
    noise is taken to be.
    """
    before = middle(old)
    after = middle(new)
    noise = max(spread(old), spread(new), floor)
    if before <= 0 or after <= 0:
        return None, before, after, None, noise
    ratio = after / before
    threshold = max(margin, 1 + NOISE_FACTOR * noise)
    if min(new) > max(old) and ratio > threshold:
        return 'slower', before, after, ratio, noise
    if max(new) < min(old) and before / after > threshold:
        return 'faster', before, after, ratio, noise
    return None, before, after, ratio, noise


def compare(before, after, margin):
    """The cases that differ, the worst first.

    Each is (kind, case, before, after, ratio, noise, tail), where `tail` is
    the 95th percentiles' (before, after), or None where a build has none.
    """
    rows = []
    for case in sorted(set(before) | set(after)):
        old = before.get(case)
        new = after.get(case)
        if old is None:
            rows.append(('new', case, None, middle(new[decisive(new, new)]), None, None, None))
            continue
        if new is None:
            rows.append(('gone', case, middle(old[decisive(old, old)]), None, None, None, None))
            continue
        name = decisive(old, new)
        floor = max(unrest(old), unrest(new)) if name == 'median' else 0.0
        kind, was, now, ratio, noise = judge(old[name], new[name], margin, floor)
        tail = None
        tail_kind = None
        if name == 'median' and 'p95' in old and 'p95' in new:
            tail_kind, tail_was, tail_now, _, _ = judge(old['p95'], new['p95'], margin, floor)
            tail = (tail_was, tail_now)
        if kind is None and tail_kind is not None:
            kind = tail_kind + ' tail'
        if kind is not None:
            rows.append((kind, case, was, now, ratio, noise, tail))
        if 'allocations' in old and 'allocations' in new:
            was = old['allocations'][-1]
            now = new['allocations'][-1]
            if abs(now - was) > ALLOCATION_STEP:
                rows.append(('allocates more' if now > was else 'allocates less', case, was, now,
                             None, None, None))
    rows.sort(key=lambda row: (ORDER[row[0]],
                               -(row[4] or 0) if row[0].startswith('slower') else (row[4] or 0),
                               row[1]))
    return rows


def drift(before, after):
    """How far the cases of two builds moved as a whole: the middle of the
    ratios of their middles, after over before; 1.0 when none can be compared."""
    ratios = []
    for case in set(before) & set(after):
        name = decisive(before[case], after[case])
        old = middle(before[case][name])
        new = middle(after[case][name])
        if old > 0 and new > 0:
            ratios.append(new / old)
    return middle(ratios) if ratios else 1.0


def rescale(series, factor):
    """A build's times divided by a factor: what it would have measured on a
    machine that much faster. What an operation allocates is left alone."""
    return {case: {name: values if name == 'allocations' else [value / factor for value in values]
                   for name, values in statistics.items()}
            for case, statistics in series.items()}


def rounds_of(series):
    """The rounds a build was run for: the most that any of its cases has."""
    return max((len(values) for statistics in series.values() for values in statistics.values()),
               default=0)


def decisive(old, new):
    """The statistic two builds of a case are compared by: the first that both have."""
    for name in STATISTICS:
        if name in old and name in new:
            return name
    return 'min'


def number(value):
    return '' if value is None else f'{value:.2f}'


def percent(value):
    return '' if value is None else f'{value * 100:.0f}%'


def describe(rows, compared, margin, rounds, title='Benchmarks against the base'):
    """The comparison as lines of text and as lines of Markdown."""
    counts = {kind: sum(1 for row in rows if row[0] == kind) for kind in ORDER}
    headline = (f'{compared} cases compared over {rounds} rounds: {counts["slower"]} slower and '
                f'{counts["faster"]} faster by more than {(margin - 1) * 100:.0f}% and twice '
                f'their noise, {counts["new"]} new, {counts["gone"]} gone.')
    text = [headline]
    markdown = [f'### {title}', '', headline, '']
    if rows:
        markdown += ['| | Module | Case | Who | Before | After | After / before | Noise | '
                     'p95 before | p95 after |',
                     '| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |']
    for kind, (module, case, variant), old, new, ratio, noise, tail in rows:
        change = '' if ratio is None else f'{ratio:.2f}'
        tail_old, tail_new = tail if tail is not None else (None, None)
        line = f'{kind:14} {module}: {case} [{variant}]  {number(old)} -> {number(new)}'
        if ratio is not None:
            line += f'  x{change} (noise {percent(noise)})'
        if tail is not None:
            line += f'  p95 {number(tail_old)} -> {number(tail_new)}'
        text.append(line)
        markdown.append(f'| {kind} | {module} | {case} | {variant} | {number(old)} | '
                        f'{number(new)} | {change} | {percent(noise)} | {number(tail_old)} | '
                        f'{number(tail_new)} |')
    return text, markdown


def describe_noise(series, rounds):
    """How far each case of one build moved between its rounds, the worst first."""
    moved = sorted(((spread(statistics[decisive(statistics, statistics)]), case)
                    for case, statistics in series.items()), reverse=True)
    spreads = sorted(amount for amount, _ in moved)
    lines = [f'{len(moved)} cases over {rounds} rounds of one build.']
    if not spreads:
        return lines
    for share in (50, 90, 95, 100):
        at = min(len(spreads) - 1, max(0, (len(spreads) * share + 99) // 100 - 1))
        lines.append(f'  {share:3}% of the cases moved by no more than {spreads[at] * 100:.1f}%')
    lines.append('The cases that moved most:')
    for amount, (module, case, variant) in moved[:15]:
        lines.append(f'  {amount * 100:6.1f}%  {module}: {case} [{variant}]')
    return lines


# The programs that refused --json: builds from before tb_bench printed records.
WITHOUT_RECORDS = set()


def run(program, repeats, modules):
    """One run of a build, as the text it printed: records where it prints them."""
    arguments = [*modules]
    if repeats is not None:
        arguments = ['--repeats', str(repeats), *arguments]
    if program not in WITHOUT_RECORDS:
        done = subprocess.run([program, '--json', *arguments], capture_output=True, text=True,
                              errors='replace')
        if done.returncode == 0:
            return done.stdout
        if '--json' not in done.stderr:
            sys.exit(f'{program} ended with status {done.returncode}:\n{done.stdout}{done.stderr}')
        WITHOUT_RECORDS.add(program)
    done = subprocess.run([program, *arguments], capture_output=True, text=True, errors='replace')
    if done.returncode != 0:
        sys.exit(f'{program} ended with status {done.returncode}:\n{done.stdout}{done.stderr}')
    return done.stdout


def measure(programs, rounds, repeats, modules):
    """The text each program printed, round after round in turn: [[text, ...] for each]."""
    printed = [[] for _ in programs]
    for _ in range(rounds):
        for index, program in enumerate(programs):
            printed[index].append(run(program, repeats, modules))
    return printed


def series_of(texts):
    return gather([one for text in texts for one in parse_rounds(text)])


def self_test():
    first = 'table\tfind a key\tbadger\t5.50\nfmt\ta log line\tbadger\t100.00\n'
    second = ('table\tfind a key\tbadger\t5.00\nfmt\ta log line\tbadger\t130.00\n'
              'tb_bench: 2 cases, checksum 1f\nfmt\tnot a number\tbadger\tfast\n')
    records = ('{"tb_bench":1,"platform":"win32"}\n'
               '{"module":"table","case":"find a key","variant":"badger","min":5.0,"median":5.5,'
               '"p95":6.0,"allocations":0.0}\n'
               'gui\ta HUD\tframes\tp50 1.0 us\n'
               '{"tb_bench":1,"platform":"win32"}\n'
               '{"module":"table","case":"find a key","variant":"badger","min":5.2,"median":5.7,'
               '"p95":7.0,"allocations":0.0}\n'
               '{"not": "a case"}\nnot json\n')
    table = ('table', 'find a key', 'badger')
    line = ('fmt', 'a log line', 'badger')
    ring = ('ring', 'push', 'badger')

    def build(**cases):
        names = {'table': table, 'line': line, 'ring': ring}
        return {names[name]: statistics for name, statistics in cases.items()}

    quiet_old = build(table={'median': [10.0, 10.1, 10.2]})
    rows = compare(build(table={'median': [10.0, 10.1, 10.2], 'p95': [12.0, 12.0, 12.0],
                                'allocations': [0.0, 0.0, 0.0]},
                         line={'min': [100.0]}, ring={'median': [3.0, 3.0, 3.0]}),
                   build(table={'median': [14.0, 14.2, 14.1], 'p95': [12.0, 12.1, 12.0],
                                'allocations': [1.0, 1.0, 1.0]},
                         line={'min': [60.0]}), 1.05)
    answers = [
        # The older form: one round of fastest times, and what is not a result ignored.
        (parse_rounds(second), [{table: {'min': 5.0}, line: {'min': 130.0}}]),
        (gather(parse_rounds(first) + parse_rounds(second)),
         {table: {'min': [5.5, 5.0]}, line: {'min': [100.0, 130.0]}}),
        # Records: a round for each heading, and each case's statistics.
        (gather(parse_rounds(records)),
         {table: {'median': [5.5, 5.7], 'p95': [6.0, 7.0], 'min': [5.0, 5.2],
                  'allocations': [0.0, 0.0]}}),
        (middle([3.0, 1.0, 2.0]), 2.0),
        (middle([4.0, 1.0, 2.0, 3.0]), 2.5),
        (spread([10.0, 11.0, 12.0]), 2.0 / 11.0),
        (spread([10.0]), 0.0),
        # Slower in every round, by more than the margin and twice the noise.
        (judge([10.0, 10.1, 10.2], [14.0, 14.2, 14.1], 1.05)[0], 'slower'),
        (judge([14.0, 14.2, 14.1], [10.0, 10.1, 10.2], 1.05)[0], 'faster'),
        # The rounds overlap: one round of the new build is as fast as the old.
        (judge([10.0, 10.1, 10.2], [14.0, 10.1, 14.1], 1.05)[0], None),
        # Apart, but by less than twice what the rounds of one build are apart.
        (judge([10.0, 11.0, 12.0], [12.5, 13.0, 13.5], 1.05)[0], None),
        # Apart and quiet, but by less than the margin.
        (judge([10.0, 10.0, 10.0], [10.3, 10.3, 10.3], 1.05)[0], None),
        (judge([10.0, 10.0, 10.0], [10.3, 10.3, 10.3], 1.02)[0], 'slower'),
        # One round each: no noise is known, and the margin alone decides.
        (judge([10.0], [12.0], 1.25)[0], None),
        (judge([10.0], [13.0], 1.25)[0], 'slower'),
        (judge([0.0], [0.0], 1.25)[0], None),
        # The middle run a fifth above the fastest: a disturbed machine.
        (unrest({'median': [10.0, 12.0, 10.0], 'min': [8.0, 9.0, 8.0]}), 0.2),
        (unrest({'min': [8.0]}), 0.0),
        # One round each, apart by a third, on a machine that disturbed the
        # case by a fifth: within twice the noise, and not reported.
        (compare({table: {'median': [10.0], 'min': [8.0]}},
                 {table: {'median': [13.0], 'min': [10.4]}}, 1.05), []),
        ([row[0] for row in compare({table: {'median': [10.0], 'min': [9.9]}},
                                    {table: {'median': [13.0], 'min': [12.9]}}, 1.05)],
         ['slower']),
        # A build with medians beside one without is compared by fastest runs.
        (decisive({'min': [1.0]}, {'min': [1.0], 'median': [1.0]}), 'min'),
        (decisive({'min': [1.0], 'median': [1.0]}, {'min': [1.0], 'median': [1.0]}), 'median'),
        ([(row[0], row[1][0]) for row in rows],
         [('slower', 'table'), ('allocates more', 'table'), ('gone', 'ring'), ('faster', 'fmt')]),
        # Only the slow runs moved: the middle is where it was.
        ([row[0] for row in compare(build(table={'median': [10.0, 10.0, 10.0],
                                                 'p95': [11.0, 11.0, 11.0]}),
                                    build(table={'median': [10.0, 10.0, 10.0],
                                                 'p95': [20.0, 21.0, 20.0]}), 1.05)],
         ['slower tail']),
        (compare(quiet_old, quiet_old, 1.05), []),
        (describe(rows, 2, 1.05, 3)[0][0],
         '2 cases compared over 3 rounds: 1 slower and 1 faster by more than 5% and twice '
         'their noise, 0 new, 1 gone.'),
        (describe(rows, 2, 1.05, 3)[1][-1],
         '| faster | fmt | a log line | badger | 100.00 | 60.00 | 0.60 | 0% |  |  |'),
        (describe(rows, 2, 1.05, 3)[0][1],
         'slower         table: find a key [badger]  10.10 -> 14.10  x1.40 (noise 2%)  '
         'p95 12.00 -> 12.00'),
        (describe_noise({table: {'median': [10.0, 11.0, 12.0]}}, 3)[1],
         '   50% of the cases moved by no more than 18.2%'),
        # A busier machine: three cases took twice as long and one four times.
        (drift(build(table={'median': [10.0]}, line={'median': [100.0]}, ring={'median': [3.0]}),
               build(table={'median': [20.0]}, line={'median': [200.0]}, ring={'median': [12.0]})),
         2.0),
        (drift({}, {}), 1.0),
        (rounds_of({table: {'median': [1.0, 2.0], 'min': [1.0, 2.0]}, line: {'min': [1.0]}}), 2),
        (rounds_of({}), 0),
        (rescale(build(table={'median': [20.0, 22.0], 'allocations': [1.0, 1.0]}), 2.0),
         build(table={'median': [10.0, 11.0], 'allocations': [1.0, 1.0]})),
        # With the machine taken out, only the case that moved beside the rest is left.
        ([(row[0], row[1][0]) for row in compare(
            build(table={'median': [10.0, 10.0, 10.0]}, line={'median': [100.0, 100.0, 100.0]},
                  ring={'median': [3.0, 3.0, 3.0]}),
            rescale(build(table={'median': [20.0, 20.0, 20.0]},
                          line={'median': [200.0, 200.0, 200.0]},
                          ring={'median': [12.0, 12.0, 12.0]}), 2.0), 1.05)],
         [('slower', 'ring')]),
    ]
    wrong = [(actual, wanted) for actual, wanted in answers if actual != wanted]
    for actual, wanted in wrong:
        print(f'self-test: got {actual!r}, expected {wanted!r}')
    return wrong


def program_path(text):
    """A program as the system starts it: a path that exists is made whole,
    since Windows does not find `build/bin/tb_bench` from a directory."""
    path = Path(text)
    return str(path.resolve()) if path.exists() else text


def take(arguments, name, default, convert):
    """Removes `name VALUE` from the arguments and returns the value."""
    if name not in arguments:
        return default
    at = arguments.index(name)
    value = convert(arguments[at + 1])
    del arguments[at:at + 2]
    return value


def report(before, after, margin, rounds, summary, fail_above, title, apart=False):
    """Compare and print. `apart` says the two were not run in turn, so the
    machine's own change between them is found and taken out first."""
    note = []
    if apart:
        moved = drift(before, after)
        after = rescale(after, moved)
        note = [f'The cases as a whole took x{moved:.2f} as long as when the baseline was made: '
                f'the machine, or a change beneath everything. Each case below is judged by '
                f'how far it moved beside the rest.', '']
    if min(rounds_of(before), rounds_of(after)) < FEW_ROUNDS:
        note += [f'One of the two was run for fewer than {FEW_ROUNDS} rounds, so chance alone '
                 f'can put its rounds apart from the other\'s: what is listed is a reason to '
                 f'run more rounds, not a finding.', '']
    rows = compare(before, after, margin)
    text, markdown = describe(rows, len(set(before) & set(after)), margin, rounds, title)
    text = note[0::2] + text
    markdown = markdown[:2] + note + markdown[2:]
    print('\n'.join(text))
    if summary is not None:
        with open(summary, 'a', encoding='utf-8') as file:
            file.write('\n'.join(markdown) + '\n')
    if fail_above is not None and any(row[0] == 'slower' and row[4] > fail_above for row in rows):
        sys.exit(f'A case is slower than before by more than {(fail_above - 1) * 100:.0f}%.')


def main():
    arguments = sys.argv[1:]
    if arguments == ['--self-test']:
        if self_test():
            sys.exit(1)
        print('The benchmark comparison gives the known answers.')
        return
    margin = take(arguments, '--margin', DEFAULT_MARGIN, float)
    fail_above = take(arguments, '--fail-above', None, float)
    summary = take(arguments, '--summary', None, Path)
    rounds = take(arguments, '--rounds', DEFAULT_ROUNDS, int)
    repeats = take(arguments, '--repeats', None, int)
    before_program = take(arguments, '--before', None, program_path)
    after_program = take(arguments, '--after', None, program_path)
    baseline = take(arguments, '--baseline', None, Path)
    write_baseline = take(arguments, '--write-baseline', None, Path)
    label = take(arguments, '--label', None, str)
    noise_program = take(arguments, '--noise', None, program_path)
    if noise_program:
        printed = measure([noise_program], rounds, repeats, arguments)
        print('\n'.join(describe_noise(series_of(printed[0]), rounds)))
    elif write_baseline and after_program:
        printed = measure([after_program], rounds, repeats, arguments)
        with open(write_baseline, 'w', encoding='utf-8', newline='\n') as file:
            if label is not None:
                file.write(json.dumps({'label': label}) + '\n')
            file.write(''.join(printed[0]))
        print(f'{len(series_of(printed[0]))} cases over {rounds} rounds written to '
              f'{write_baseline}.')
    elif baseline and after_program:
        printed = measure([after_program], rounds, repeats, arguments)
        after = series_of(printed[0])
        kept = series_of([baseline.read_text(encoding='utf-8')])
        # A baseline holds every case it was made with; a run of some modules
        # is compared with those alone, and the rest are not called gone.
        if arguments:
            kept = {case: statistics for case, statistics in kept.items() if case[0] in arguments}
        report(kept, after, margin, rounds, summary, fail_above, 'Benchmarks against the baseline',
               apart=True)
    elif before_program and after_program:
        printed = measure([before_program, after_program], rounds, repeats, arguments)
        report(series_of(printed[0]), series_of(printed[1]), margin, rounds, summary, fail_above,
               'Benchmarks against the base')
    elif len(arguments) == 3 and arguments[0] == '--results':
        before_rounds = parse_rounds(Path(arguments[1]).read_text(encoding='utf-8'))
        after_rounds = parse_rounds(Path(arguments[2]).read_text(encoding='utf-8'))
        report(gather(before_rounds), gather(after_rounds), margin,
               max(len(before_rounds), len(after_rounds)), summary, fail_above,
               'Benchmarks against the base')
    else:
        sys.exit(__doc__)


main()
