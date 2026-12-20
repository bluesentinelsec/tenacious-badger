"""Check that every public function's comment answers the same questions.

    python tools/check_api_docs.py                  check include/badger/*.h against the baseline
    python tools/check_api_docs.py --report         findings by header, most first, and by kind
    python tools/check_api_docs.py --list gui.h     every finding of one header, with its line
    python tools/check_api_docs.py --lower-baseline lower the baseline to what is found now
    python tools/check_api_docs.py --print-baseline print the baseline that is found now
    python tools/check_api_docs.py --self-test      check the checker

AGENTS.md asks that the comment of every public function say its purpose, its
parameters, what it returns, how it fails, and who owns what it gives.
docs/conventions.md says how a comment says each. This check reads the words;
it cannot tell whether they are true. For every function declared with
`TB_API` it finds:

    comment    the function has no comment
    purpose    the comment has no first sentence
    param      a named parameter has no `@param`
    stray      an `@param` names something that is not a parameter
    return     the function returns a value and has no `@return`
    void       the function returns nothing and has an `@return`
    ownership  a pointer or a handle is given, and nothing says whose it is
               or how long it lasts
    failure    the function can fail, and nothing says how

`ownership` is asked of a function that returns a pointer, of one that
returns a handle (a type whose own comment calls it a handle), and of each
parameter that is a pointer to a pointer the function may write through. It
is answered where the thing is given, in `@return` or in that parameter's
`@param`, or in an `@par Ownership` paragraph, in the words of OWNERSHIP
below.

`failure` is asked of a function that returns a `tb_<module>_result`, which
answers by naming a result other than success or by saying when it fails, and
of a function that returns a pointer, which answers by saying when it is NULL
or that it never is. An `@par Errors` paragraph answers for either. A result
is named by a member of the function's own enumeration, in full
(`TB_FS_NOT_FOUND`) or by its suffix (`NOT_FOUND`): another word in capitals,
such as `POSIX` or `INT64_MAX`, names none.

The threading contract is `tools/check_contracts.py`'s.

Not every header passes yet, so the check is a ratchet.
tools/api_docs_baseline.txt holds how many findings each header may still
have. The check fails when a header has more findings than its baseline, and
also when it has fewer: the change that removes a finding lowers the baseline
with `--lower-baseline`, so the file is never out of date. A header that is
not in the file must have none.
"""
import re
import sys
from pathlib import Path

import api_headers

KINDS = ['comment', 'purpose', 'param', 'stray', 'return', 'void', 'ownership', 'failure']
BASELINE = Path(__file__).resolve().parent / 'api_docs_baseline.txt'

# "As tb_other()" hands the question to another function's comment.
DEFERS = r'\bas\s+(?:for\s+|from\s+|of\s+|in\s+)?tb_\w+\(\)'
# The words that say whose a thing is, or how long it lasts.
OWNERSHIP = re.compile('|'.join([
    r'\bstatic\b',                                  # "with static storage duration"
    r'\bown(?:s|ed|er|ership)?\b',                  # "the caller owns it", "owned by the input"
    r"\bcaller's\b",                                # "the caller's to destroy"
    r'\bborrow(?:s|ed)?\b',
    r'\bcop(?:y|ies|ied)\b',                        # "a copy", "copied"
    r'\b(?:for|with|by)\s+tb_\w+',                  # "for tb_vfs_destroy()", "with tb_free()"
    r'\buntil\b|\bwhile\b|\bas long as\b|\bfor the life of\b|\bfor the call\b',
    r'\bbelongs? to\b',
    r'\b(?:not|never)\s+(?:be\s+)?(?:released|freed|kept)\b',
    r'\breferences?\b',                             # "one reference for the caller"
    r'\bstale\b',                                   # of a handle
    DEFERS,
]), re.IGNORECASE)
# A result other than success, in capitals: `#TB_FS_NOT_FOUND`, `NOT_FOUND`.
RESULT_NAME = re.compile(r'\b(?:TB_)?[A-Z][A-Z0-9]*(?:_[A-Z0-9]+)*\b')
NOT_A_FAILURE = {'OK', 'NULL', 'NUL', 'UTF', 'JSON', 'ZIP', 'TAR', 'PNG', 'BMP', 'WAV', 'GPU',
                 'CPU', 'RHI', 'GUI', 'VFS', 'ID', 'OS', 'A', 'I'}
FAILS = re.compile('|'.join([
    r'\bfail(?:s|ed|ure|ures)?\b', r'\berrors?\b', r'\bcannot\b', r'\bcould not\b',
    r'\botherwise\b', r'\bunless\b', r'\balways\b', r'\bnever\b', r'\bunknown\b',
    r'\brefus(?:es|ed|al)\b', DEFERS,
]), re.IGNORECASE)
NULLNESS = re.compile(r'\bNULL\b|' + DEFERS, re.IGNORECASE)
HANDLE = re.compile(r'\bhandle\b', re.IGNORECASE)
TYPEDEF = re.compile(r'\s*typedef\b[^;{]*(?:\{[^{}]*(?:\{[^{}]*\}[^{}]*)*\})?\s*'
                     r'(tb_[a-z0-9_]+)\s*;')
# An enumeration of results, and its members.
RESULT_ENUM = re.compile(r'typedef\s+enum\s+\w*\s*\{([^{}]*)\}\s*(tb_[a-z0-9_]*_result)\s*;')
MEMBER = re.compile(r'^\s*(TB_[A-Z0-9_]+)\b', re.MULTILINE)
COMMENTS = re.compile(r'/\*.*?\*/|//[^\n]*', re.DOTALL)


def result_members(text):
    """The members of a header's enumerations of results: {type: {name, ...}}, each member by its
    full name and by its suffix, the part after the prefix every member shares."""
    found = {}
    for enumeration in RESULT_ENUM.finditer(text):
        members = MEMBER.findall(COMMENTS.sub('', enumeration.group(1)))
        if not members:
            continue
        prefix = members[0][:members[0].rfind('_') + 1]
        while prefix and not all(member.startswith(prefix) for member in members):
            prefix = prefix[:prefix[:-1].rfind('_') + 1]
        names = set()
        for member in members:
            names.add(member)
            names.add(member[len(prefix):])
        found[enumeration.group(2)] = names
    return found


def handle_types(text):
    """The types of a header whose own comment calls them a handle."""
    found = set()
    for comment in api_headers.COMMENT.finditer(text):
        purpose = api_headers.Comment(comment.group(0)).purpose
        if HANDLE.search(purpose) is None:
            continue
        declared = TYPEDEF.match(text, comment.end())
        if declared is not None:
            found.add(declared.group(1))
    return found


def writable_pointer_to_pointer(declaration):
    """Whether a parameter is a pointer to a pointer that the function may write through."""
    if '(' in declaration or declaration.count('*') < 2:
        return False
    return re.search(r'\*\s*const\s*\*', declaration) is None


def names_a_failure(text, members=None):
    """Whether an `@return` names a result other than success, or says when it fails.

    `members` are the names of the function's own results (result_members()): a word in capitals
    that is none of them names no result. Without them, any word in capitals is taken for one."""
    for name in RESULT_NAME.findall(text):
        bare = name[3:] if name.startswith('TB_') else name
        if len(bare) <= 1 or bare in NOT_A_FAILURE or bare.endswith('_OK'):
            continue
        if members is None or name in members:
            return True
    return FAILS.search(text) is not None


def findings(function, handles, results=None):
    """The findings of one function, as (kind, what is wrong). `results` are the members of the
    enumerations of results, by type (result_members())."""
    comment = function.comment
    if comment is None:
        return [('comment', 'has no comment')]
    found = []
    if not comment.purpose:
        found.append(('purpose', 'has no first sentence that says its purpose'))
    names = [name for name, _ in function.parameters]
    for name in names:
        if name not in comment.parameters:
            found.append(('param', f'has no @param for `{name}`'))
    for name in comment.parameters:
        if name not in names:
            found.append(('stray', f'has an @param for `{name}`, which is no parameter of it'))
    returns_value = function.return_type != 'void'
    # A phrase may be broken across two lines of the comment.
    returned = ' '.join((comment.returns or '').split())
    if returns_value and comment.returns is None:
        found.append(('return', 'has no @return'))
    if not returns_value and comment.returns is not None:
        found.append(('void', 'returns nothing and has an @return'))
    ownership = comment.paragraphs.get('ownership')
    errors = comment.paragraphs.get('errors')
    is_pointer = function.return_type.endswith('*')
    if is_pointer or function.return_type in handles:
        if ownership is None and OWNERSHIP.search(returned) is None:
            what = 'pointer' if is_pointer else 'handle'
            found.append(('ownership', f'returns a {what} and does not say whose it is or how '
                                       'long it lasts'))
    for name, declaration in function.parameters:
        if not writable_pointer_to_pointer(declaration):
            continue
        said = ' '.join(comment.parameters.get(name, '').split())
        if ownership is None and OWNERSHIP.search(said) is None:
            found.append(('ownership', f'does not say whose `*{name}` is or how long it lasts'))
    if errors is None:
        members = (results or {}).get(function.return_type)
        if function.return_type.endswith('_result') and not names_a_failure(returned, members):
            found.append(('failure', 'returns a result and does not say how it fails'))
        if is_pointer and NULLNESS.search(returned) is None:
            found.append(('failure', 'returns a pointer and does not say when it is NULL, or '
                                     'that it never is'))
    return found


def check_text(text, handles, results=None):
    """The findings of a header's text, as (line, function, kind, what is wrong)."""
    found = []
    for function in api_headers.functions(text):
        for kind, what in findings(function, handles, results):
            found.append((function.line, function.name, kind, what))
    return found


def check(root):
    """The findings of every header, by header name, and how many functions were read."""
    texts = {header.name: header.read_text(encoding='utf-8')
             for header in api_headers.headers(root)}
    handles = set()
    results = {}
    for text in texts.values():
        handles |= handle_types(text)
        results.update(result_members(text))
    count = sum(len(api_headers.functions(text)) for text in texts.values())
    return {name: check_text(text, handles, results) for name, text in texts.items()}, count


def read_baseline(text):
    """A baseline's text as {header: findings allowed}."""
    allowed = {}
    for line in text.splitlines():
        words = line.split('#', 1)[0].split()
        if len(words) == 2:
            allowed[words[0]] = int(words[1])
    return allowed


def write_baseline(counts):
    """A baseline's text for {header: findings}, leaving out the headers with none."""
    lines = ['# How many findings of tools/check_api_docs.py each public header may still have.',
             '# A header that is not here must have none. A count only ever goes down:',
             '# `python tools/check_api_docs.py --lower-baseline` writes this file.']
    lines += [f'{name} {counts[name]}' for name in sorted(counts) if counts[name] > 0]
    return '\n'.join(lines) + '\n'


def compare(counts, allowed):
    """What is wrong between the findings counted and a baseline, as messages."""
    faults = []
    for name in sorted(set(counts) | set(allowed)):
        have = counts.get(name)
        may = allowed.get(name, 0)
        if have is None:
            faults.append(f'{name} is in the baseline and is no public header: remove its line')
        elif have > may:
            faults.append(f'{name} has {have} findings and its baseline is {may}: '
                          f'`--list {name}` shows them')
        elif have < may:
            faults.append(f'{name} has {have} findings and its baseline is {may}: lower it '
                          'with `--lower-baseline`, in the same change')
    return faults


def report(found, count):
    by_kind = {kind: 0 for kind in KINDS}
    for header_findings in found.values():
        for _, _, kind, _ in header_findings:
            by_kind[kind] += 1
    total = sum(by_kind.values())
    clean = sum(1 for header_findings in found.values() if not header_findings)
    print(f'{count} public functions in {len(found)} headers: {total} findings, '
          f'{clean} headers with none.')
    print('  '.join(f'{kind} {by_kind[kind]}' for kind in KINDS))
    for name in sorted(found, key=lambda header: (-len(found[header]), header)):
        if not found[name]:
            continue
        kinds = {}
        for _, _, kind, _ in found[name]:
            kinds[kind] = kinds.get(kind, 0) + 1
        detail = ', '.join(f'{kind} {kinds[kind]}' for kind in KINDS if kind in kinds)
        print(f'{len(found[name]):5}  {name}  ({detail})')


def self_test():
    handles_header = '''/** @brief A handle to a thing. Copy it freely. */
typedef struct tb_thing
{
    uint32_t id; /**< Private. */
} tb_thing;
/** @brief A size. Its comment's later sentences may speak of a handle. */
typedef struct tb_size
{
    int width;
} tb_size;
/** @brief A timer: a handle, stale once it ended. */
typedef uint32_t tb_timer;
'''
    good = '''/** @file good.h */
/**
 * @brief Open a thing.
 * @param path Required. @param[out] thing Required; the thing on OK, for
 * tb_thing_close(); NULL otherwise.
 * @return OK; NOT_FOUND for no such file.
 */
TB_API tb_fs_result tb_thing_open(const char *path, tb_item **thing);
/** @brief Close it. @param thing The thing, or NULL to do nothing. */
TB_API void tb_thing_close(tb_item *thing);
/** @brief Its name.
 * @param thing Required.
 * @return The name, the thing's, and never NULL: it is valid for as long
 * as the thing is open. */
TB_API const char *tb_thing_name(const tb_item *thing);
/** @brief A new handle.
 * @param owner,count The owner, and how many.
 * @return The thing, its owner's; stale once the owner is destroyed. */
TB_API tb_thing
tb_thing_make(tb_item *owner, size_t count);
/** @brief Format. @param format Required. @return Bytes written. */
TB_API size_t tb_thing_format(const char *format, ...);
/** @brief Call back. @param function Required; called once. @param context Passed to it. */
TB_API void tb_thing_each(void (*function)(void *context, int value), void *context);
/** @brief Read it.
 * @param out Room for 16 values.
 * @return As tb_thing_open(). */
TB_API tb_fs_result tb_thing_read(float out[16]);
/** @brief Run. @param count How many. @param arguments The arguments.
 * @return The exit code.
 * @par Ownership Nothing is kept. */
TB_API int tb_thing_main(int count, char **arguments);
/** @brief Copy. @param allocator Required. @return The copy.
 * @par Errors Running out of memory ends the process.
 * @par Ownership The caller's, for tb_free(). */
TB_API char *tb_thing_copy(const tb_allocator *allocator);
/** @brief Find. @param names Required. @return Whether it was found. */
TB_API bool tb_thing_find(const char *const *names);
'''
    bad = '''/** @file bad.h */
TB_API void tb_bad_none(void);
/** @param value A value. */
TB_API void tb_bad_purpose(int value);
/** @brief Two parameters. @param first The first. */
TB_API void tb_bad_param(int first, int second);
/** @brief A stray. @param first The first. @param third Not there. */
TB_API void tb_bad_stray(int first);
/** @brief Returns. */
TB_API int tb_bad_return(void);
/** @brief Returns nothing. @return Nothing. */
TB_API void tb_bad_void(void);
/** @brief A name. @return The name; never NULL. */
TB_API const char *tb_bad_owner(void);
/** @brief A handle. @return The thing. */
TB_API tb_thing tb_bad_handle(void);
/** @brief Open. @param[out] thing Required; the thing. @return OK, or NOT_FOUND. */
TB_API tb_fs_result tb_bad_out(tb_item **thing);
/** @brief Fails. @return The result. */
TB_API tb_fs_result tb_bad_failure(void);
/** @brief A name. @return The name, with static storage duration. */
TB_API const char *tb_bad_null(void);
/** @brief Everything. */
TB_API tb_item *tb_bad_all(int value);
'''
    results_header = '''/** @brief How a call ended. */
typedef enum tb_fs_result
{
    TB_FS_OK,        /**< Success. */
    TB_FS_NOT_FOUND, /**< Nothing there; see TB_FS_OK. */
    TB_FS_INVALID
} tb_fs_result;
'''
    capitals = '''/** @file capitals.h */
/** @brief Open. @return Status. Windows shares; POSIX uses no locks. */
TB_API tb_fs_result tb_capitals_open(void);
/** @brief Seek. @return Status; values above INT64_MAX are rejected. */
TB_API tb_fs_result tb_capitals_seek(void);
/** @brief Read. @return OK, or NOT_FOUND. */
TB_API tb_fs_result tb_capitals_read(void);
/** @brief Write. @return #TB_FS_OK, or #TB_FS_INVALID for a name that is none. */
TB_API tb_fs_result tb_capitals_write(void);
'''
    handles = handle_types(handles_header)
    results = result_members(results_header)

    def kinds(text):
        return [(name, kind) for _, name, kind, _ in check_text(text, handles, results)]

    signatures = [(function.name, function.return_type,
                   [name for name, _ in function.parameters])
                  for function in api_headers.functions(good)]
    allowed = read_baseline('# A comment.\ngui.h 3\n\nlog.h 1 # Another.\n')
    answers = [
        (handles, {'tb_thing', 'tb_timer'}),
        (kinds(good), []),
        (kinds(bad), [
            ('tb_bad_none', 'comment'), ('tb_bad_purpose', 'purpose'),
            ('tb_bad_param', 'param'), ('tb_bad_stray', 'stray'),
            ('tb_bad_return', 'return'), ('tb_bad_void', 'void'),
            ('tb_bad_owner', 'ownership'), ('tb_bad_handle', 'ownership'),
            ('tb_bad_out', 'ownership'), ('tb_bad_failure', 'failure'),
            ('tb_bad_null', 'failure'), ('tb_bad_all', 'param'), ('tb_bad_all', 'return'),
            ('tb_bad_all', 'ownership'), ('tb_bad_all', 'failure')]),
        (signatures[3], ('tb_thing_make', 'tb_thing', ['owner', 'count'])),
        (signatures[4], ('tb_thing_format', 'size_t', ['format'])),
        (signatures[5], ('tb_thing_each', 'void', ['function', 'context'])),
        (signatures[6], ('tb_thing_read', 'tb_fs_result', ['out'])),
        (check_text(bad, handles)[0][0], 2),
        (allowed, {'gui.h': 3, 'log.h': 1}),
        (read_baseline(write_baseline({'gui.h': 3, 'log.h': 0})), {'gui.h': 3}),
        (compare({'gui.h': 3, 'log.h': 0}, {'gui.h': 3}), []),
        (len(compare({'gui.h': 4, 'log.h': 0}, {'gui.h': 3})), 1),
        (len(compare({'gui.h': 2, 'log.h': 0}, {'gui.h': 3})), 1),
        (len(compare({'gui.h': 0, 'log.h': 1}, {})), 1),
        (len(compare({'gui.h': 0}, {'gone.h': 2})), 1),
        (names_a_failure('#TB_FS_OK; #TB_FS_NOT_FOUND for no such file.'), True),
        (names_a_failure('#TB_FS_OK.'), False),
        (names_a_failure('OK, or the stream\'s failure.'), True),
        (names_a_failure('The result of the JSON read.'), False),
        (results, {'tb_fs_result': {'TB_FS_OK', 'OK', 'TB_FS_NOT_FOUND', 'NOT_FOUND',
                                    'TB_FS_INVALID', 'INVALID'}}),
        (kinds(capitals), [('tb_capitals_open', 'failure'), ('tb_capitals_seek', 'failure')]),
        (names_a_failure('Status; POSIX uses no locks.'), True),
        (names_a_failure('Status; POSIX uses no locks.', results['tb_fs_result']), False),
        (OWNERSHIP.search('The VFS, for tb_vfs_destroy().') is not None, True),
        (OWNERSHIP.search('A string with static storage duration.') is not None, True),
        (OWNERSHIP.search('The root; never NULL.') is not None, False),
        (writable_pointer_to_pointer('tb_item **thing'), True),
        (writable_pointer_to_pointer('const char *const *names'), False),
        (writable_pointer_to_pointer('void (*function)(void **context)'), False),
        (api_headers.first_sentence('Make a thing, e.g. a widget. Then more.'),
         'Make a thing, e.g. a widget.'),
        (api_headers.first_sentence('Read badger/file.h in 1.5 steps\n\nMore.'),
         'Read badger/file.h in 1.5 steps'),
    ]
    wrong = [(actual, wanted) for actual, wanted in answers if actual != wanted]
    for actual, wanted in wrong:
        print(f'self-test: got {actual!r}, expected {wanted!r}')
    return wrong


def main():
    arguments = sys.argv[1:]
    if arguments == ['--self-test']:
        if self_test():
            sys.exit(1)
        print('The check of the reference gives the known answers.')
        return
    found, count = check(Path(__file__).resolve().parent.parent)
    counts = {name: len(header_findings) for name, header_findings in found.items()}
    if arguments == ['--report']:
        report(found, count)
        return
    if len(arguments) == 2 and arguments[0] == '--list':
        if arguments[1] not in found:
            sys.exit(f'{arguments[1]} is no header of include/badger.')
        for line, name, kind, what in found[arguments[1]]:
            print(f'include/badger/{arguments[1]}:{line}: {name} {what} [{kind}]')
        print(f'{counts[arguments[1]]} findings.')
        return
    if arguments == ['--print-baseline']:
        sys.stdout.write(write_baseline(counts))
        return
    allowed = read_baseline(BASELINE.read_text(encoding='utf-8')) if BASELINE.exists() else {}
    if arguments == ['--lower-baseline']:
        raised = [name for name in counts if counts[name] > allowed.get(name, 0)]
        if raised:
            sys.exit('A baseline is never raised, and these have more findings than theirs: '
                     + ', '.join(sorted(raised)))
        BASELINE.write_text(write_baseline(counts), encoding='utf-8', newline='\n')
        print(f'Lowered the baseline to {sum(counts.values())} findings.')
        return
    if arguments:
        sys.exit(__doc__)
    faults = compare(counts, allowed)
    for fault in faults:
        print(fault)
    if faults:
        sys.exit(f'{len(faults)} headers do not match tools/api_docs_baseline.txt.')
    clean = sum(1 for name in counts if counts[name] == 0)
    print(f'Checked {count} public functions: {clean} of {len(counts)} headers answer every '
          f'question, and {sum(counts.values())} findings are left in the others, as the '
          'baseline allows.')


if __name__ == '__main__':
    main()
