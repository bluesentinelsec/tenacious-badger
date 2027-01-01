"""Write docs/c-cheatsheet.md, the whole C API on one page, from the public headers.

    python tools/c_cheatsheet.py              write the page
    python tools/c_cheatsheet.py --check      fail when the page is not what would be written
    python tools/c_cheatsheet.py --self-test  check the generator

The page has one line for each function a public header declares with
`TB_API` or defines as `static inline`: its signature and the first sentence
of its comment, cut to its first clause. Functions are
grouped by header, and headers by what a developer is doing (GROUPS below).
A header that no group names is listed last, under "Other headers", so that a
new header is on the page before anyone places it.

The page opens with the tasks of the productivity targets
(docs/library-benchmarks.md), each as the calls it takes (TASKS below). A
task names functions; their signatures are read from the headers, and the
examples that call them are found under examples/, so neither is written
twice. A task that names a function no header declares fails the generator.

The suite runs `--check` as `source_checks.c_cheatsheet`: a change to a
header that changes the page regenerates it in the same change.
"""
import re
import sys
from pathlib import Path

import api_headers

ROOT = Path(__file__).resolve().parent.parent
PAGE = ROOT / 'docs' / 'c-cheatsheet.md'
# A signature longer than this is shortened to its parameters' names.
LONGEST_SIGNATURE = 96
# A purpose longer than this is cut at a word.
LONGEST_PURPOSE = 110

GROUPS = [
    ('An application', 'A program on the application runner, its settings, its project and '
     'its scenes.',
     ['app.h', 'runtime.h', 'settings.h', 'engine_settings.h', 'game_loop.h', 'project.h',
      'scene.h', 'script.h', 'module.h']),
    ('Windows and input', 'A window, its events, and what a player presses.',
     ['window.h', 'viewport.h', 'input.h', 'gamepad.h', 'first_person.h']),
    ('Drawing', 'Frames in 2D and 3D, from the canvas down to the render hardware interface.',
     ['renderer.h', 'mesh_levels.h', 'canvas.h', 'sprite.h', 'camera2d.h', 'fade.h', 'bitmap.h', 'icon.h', 'hdr.h', 'model.h',
      'render_model.h',
      'material.h',
      'light.h', 'sky.h', 'picture.h', 'fog.h', 'particles.h', 'decals.h', 'skinning.h', 'anim.h', 'font_catalog.h', 'font.h', 'font_layout.h',
      'font_raster.h', 'render_graph.h', 'rhi.h', 'rhi_shader_library.h', 'shader.h',
      'shader_library.h', 'shader_cache.h', 'dxc.h', 'd3dcompiler.h']),
    ('GUI', 'Widgets in a grid, retained or immediate.',
     ['gui.h', 'game_menus.h', 'options_menu.h', 'history.h', 'ui.h']),
    ('Sound', 'A file played in a call, and the mixer, sounds and devices beneath.',
     ['audio.h', 'mixer.h', 'sound.h', 'wav.h', 'audio_device.h']),
    ('Music', 'Scores in MusicXML.', ['musicxml.h']),
    ('Files and data', 'Files, paths, streams, archives, JSON, XML and the data model.',
     ['vfs.h', 'fs.h', 'file.h', 'path.h', 'stream.h', 'watcher.h', 'watch.h', 'json.h',
      'xml.h', 'data.h', 'package.h', 'zip.h', 'tar.h', 'deflate.h', 'base64.h', 'block_compression.h', 'checksum.h',
      'sha256.h', 'chacha20.h']),
    ('Saved games', 'Slots that survive a crash, and saves as documents.', ['save.h']),
    ('Background work', 'Jobs, threads, and being told to stop.',
     ['jobs.h', 'cancel.h', 'shutdown.h', 'thread.h', 'frame_memory.h']),
    ('A game\'s rules', 'Mathematics, shapes, collisions and random numbers.',
     ['math.h', 'geometry.h', 'collision2d.h', 'rng.h']),
    ('Console programs', 'Arguments, streams, a terminal, logging and an exit code.',
     ['cli.h', 'command.h', 'process.h', 'message_box.h', 'environment.h', 'log.h', 'terminal.h', 'screen.h',
      'cells.h', 'line_editor.h', 'color.h', 'progress.h']),
    ('Editing and the REPL', 'Text a user types, its history, keys and completion, and the Ruby '
     'REPL on a terminal or in a GUI.',
     ['edit_buffer.h', 'line_history.h', 'keymap.h', 'completion.h', 'edit_actions.h',
      'window_keys.h', 'ruby_repl.h', 'ruby_repl_view.h']),
    ('The toolchain', 'What the `badger` command line is made of.',
     ['host.h', 'host_kit.h', 'tool.h', 'build.h', 'project_build.h', 'project_new.h',
      'naming.h', 'license.h', 'semver.h', 'engine_version.h', 'vcs.h', 'forge.h', 'dependencies.h', 'doc.h', 'ruby_format.h']),
    ('The foundation', 'Memory, containers, text and the platform, under everything else.',
     ['language.h', 'memory.h', 'allocator.h', 'arena.h', 'pool.h', 'memory_debug.h', 'virtual_memory.h',
      'array.h', 'list.h', 'ring.h', 'table.h', 'set.h', 'bit.h', 'atom.h', 'sort.h', 'hash.h',
      'str.h', 'text.h', 'utf8.h', 'fmt.h', 'decimal.h', 'fraction.h', 'size.h', 'core.h', 'ap.h', 'xp.h',
      'random.h', 'platform.h', 'system.h', 'library.h', 'stack.h', 'assert.h', 'fatal.h',
      'crash.h', 'exclusive.h']),
]

# The tasks of the productivity targets: a title, what to know, and the calls.
TASKS = [
    ('Open a window',
     'The runner opens one from a description; without the runner, a window system and a '
     'window are two calls.',
     ['tb_app_run', 'tb_window_system_open', 'tb_window_create']),
    ('Load and display an image',
     'Load, draw in each frame, destroy.',
     ['tb_image_load', 'tb_canvas_draw_image', 'tb_image_destroy']),
    ('Play an audio file',
     'Open the audio once, play by path, close.',
     ['tb_audio_open', 'tb_audio_play', 'tb_audio_close']),
    ('Read an action mapped from a key and a pad',
     'Map once, then ask in each tick.',
     ['tb_input_map_action', 'tb_input_pressed']),
    ('Run a ticking application',
     'One description: its profile and its functions.',
     ['tb_app_run']),
    ('Make a GUI button',
     'One declaration, in its parent\'s grid.',
     ['tb_button', 'tb_grid']),
    ('Save and load application state',
     'Preferences go through settings; a structure of the program\'s own is described once '
     'and then read and written in a call each.',
     ['tb_data_struct_defaults', 'tb_data_struct_load_file', 'tb_data_struct_save_file',
      'tb_settings_save_file', 'tb_settings_load_file']),
    ('Switch the rendering backend',
     'One setting, `graphics.renderer`, read when the renderer is made; a running renderer '
     'moves with one call.',
     ['tb_settings_set', 'tb_renderer_switch_device']),
    ('Start background work',
     'One call; wait for it, or ask whether it finished.',
     ['tb_jobs_run', 'tb_jobs_wait', 'tb_jobs_is_finished']),
    ('Run a headless service',
     'The runner with the `console` profile; a request to stop is a primitive beside it.',
     ['tb_app_run', 'tb_shutdown_acquire', 'tb_shutdown_requested']),
]

CLAUSE_END = re.compile(r'[:;](?=\s)|,\s+(?:and|or|so|as|with|which|for|to)\b')


def purpose(sentence):
    """A first sentence cut to its first clause, without its full stop."""
    text = sentence.strip()
    depth = 0
    cut = len(text)
    for found in CLAUSE_END.finditer(text):
        before = text[:found.start()]
        depth = before.count('(') - before.count(')')
        if depth == 0 and before.count('`') % 2 == 0 and before.count('"') % 2 == 0 \
                and found.start() >= 10:
            cut = found.start()
            break
    text = text[:cut].rstrip(' .')
    if len(text) > LONGEST_PURPOSE:
        text = text[:LONGEST_PURPOSE].rsplit(' ', 1)[0].rstrip(' ,;:') + '...'
    return text


def signature(function):
    """A function's signature on one line, with only its parameters' names when it is long."""
    if len(function.signature) <= LONGEST_SIGNATURE:
        return function.signature
    names = ', '.join(name for name, _ in function.parameters)
    if '...' in function.signature:
        names += ', ...'
    returned = function.return_type
    spaced = returned if returned.endswith('*') else returned + ' '
    return f'{spaced}{function.name}({names})'


def line_of(function):
    said = purpose(function.comment.purpose) if function.comment is not None else ''
    return f'- `{signature(function)}`' + (f': {said}' if said else '')


def examples_calling(names, example_sources):
    """The examples whose sources call the first of a task's functions, sorted."""
    call = re.compile(r'\b' + re.escape(names[0]) + r'\s*\(')
    return sorted(example for example, source in example_sources.items()
                  if call.search(source) is not None)


def page(header_texts, example_sources):
    """The page's text for {header name: text} and {example name: its sources' text}."""
    by_header = {name: api_headers.functions(text, inline=True)
                 for name, text in header_texts.items()}
    by_name = {}
    for name, found in by_header.items():
        for function in found:
            by_name[function.name] = (name, function)
    count = sum(len(found) for found in by_header.values())
    lines = [
        '# C cheat sheet', '',
        'The whole C API of the library on one page, after Raylib\'s cheat sheet: one line for',
        'each function, its signature and what it is for, grouped by header, and the headers',
        'by what a developer is doing. A signature too long for a line is shortened to its',
        'parameters\' names. The header has the rest: each parameter, what comes back, how a',
        'call fails, who owns what it gives and which thread may call it',
        '([conventions](conventions.md#comments)).', '',
        f'`tools/c_cheatsheet.py` writes this page from the {count} functions the public',
        'headers declare, and the suite fails when a header and the page disagree. Do not edit',
        'it by hand. [The Ruby cheat sheet](ruby-cheatsheet.md) is its counterpart for Ruby.',
        '', '## Contents', '', '- [Common tasks](#common-tasks)']
    for title, note, _ in GROUPS:
        anchor = re.sub(r'[^a-z0-9 -]', '', title.lower()).replace(' ', '-')
        lines.append(f'- [{title}](#{anchor}): {note[0].lower()}{note[1:].rstrip(".")}')
    lines += [
        '', '## Common tasks', '',
        'The tasks of the [productivity targets](library-benchmarks.md#the-productivity-targets),',
        'each as the calls it takes. [Examples](examples.md) says how the examples are built.',
        '']
    for number, (title, note, names) in enumerate(TASKS, 1):
        lines += [f'### {number}. {title}', '', note, '']
        for name in names:
            if name not in by_name:
                raise SystemExit(f'The task "{title}" names {name}, which no public header '
                                 'declares: correct TASKS in tools/c_cheatsheet.py.')
            header, function = by_name[name]
            lines.append(f'{line_of(function)} (`badger/{header}`)')
        users = examples_calling(names, example_sources)
        if users:
            linked = ', '.join(f'[`{example}`](../examples/{example})' for example in users)
            lines += ['', f'Examples that call `{names[0]}()`: {linked}.']
        else:
            lines += ['', f'No example calls `{names[0]}()` yet.']
        lines.append('')
    placed = set()
    groups = [(title, note, [name for name in names if name in by_header])
              for title, note, names in GROUPS]
    for _, _, names in groups:
        placed |= set(names)
    others = sorted(name for name in by_header if name not in placed)
    if others:
        groups.append(('Other headers', 'Headers that tools/c_cheatsheet.py does not place '
                       'in a group yet.', others))
    for title, note, names in groups:
        if not names:
            continue
        lines += [f'## {title}', '', note, '']
        for name in names:
            comment = api_headers.file_comment(header_texts[name])
            lines += [f'### `badger/{name}`', '']
            if comment is not None and comment.purpose:
                lines += [comment.purpose, '']
            if by_header[name]:
                lines += [line_of(function) for function in by_header[name]]
                lines.append('')
    return '\n'.join(lines).rstrip('\n') + '\n'


def read_tree(root):
    header_texts = {header.name: header.read_text(encoding='utf-8')
                    for header in api_headers.headers(root)}
    example_sources = {}
    examples = Path(root) / 'examples'
    if examples.is_dir():
        for directory in sorted(examples.iterdir()):
            if not (directory / 'CMakeLists.txt').is_file():
                continue
            sources = sorted(directory.rglob('*.c')) + sorted(directory.rglob('*.h'))
            example_sources[directory.name] = '\n'.join(
                source.read_text(encoding='utf-8') for source in sources)
    return header_texts, example_sources


def self_test():
    header = '''/** @file thing.h
 * @brief Things: made, named and destroyed. More is said here.
 */
/** @brief Make a thing: the caller's, for tb_thing_destroy(). @return The thing. */
TB_API tb_thing *tb_thing_create(void);
/**
 * @brief Name a thing, which copies the name (see `a: b`), and says so.
 * @param thing Required. @param name Its name.
 */
TB_API void tb_thing_set_name(tb_thing *thing, const char *name);
/** @brief Format. @param format Required. @return Bytes. */
TB_API size_t tb_thing_format_a_very_long_name_indeed(const tb_thing *thing, char *buffer,
                                                      size_t capacity, const char *format, ...);
'''
    functions = api_headers.functions(header)
    answers = [
        (purpose('Make a thing: the caller\'s.'), 'Make a thing'),
        (purpose('Name a thing, which copies the name (see `a: b`), and says so.'),
         'Name a thing'),
        (purpose('A name.'), 'A name'),
        (purpose('Whether it is (see: this) done; or not.'), 'Whether it is (see: this) done'),
        (purpose('Short: no cut is made before the tenth character.'),
         'Short: no cut is made before the tenth character'),
        (signature(functions[0]), 'tb_thing *tb_thing_create(void)'),
        (signature(functions[2]),
         'size_t tb_thing_format_a_very_long_name_indeed(thing, buffer, capacity, format, ...)'),
        (line_of(functions[1]),
         '- `void tb_thing_set_name(tb_thing *thing, const char *name)`: Name a thing'),
        (examples_calling(['tb_thing_create'],
                          {'first': 'int main(void) { tb_thing_create (); }',
                           'second': 'int tb_thing_created(void);'}), ['first']),
    ]
    saved = (GROUPS[:], TASKS[:])
    GROUPS[:] = [('Things', 'All of them.', ['thing.h', 'absent.h'])]
    TASKS[:] = [('Make one', 'One call.', ['tb_thing_create'])]
    try:
        text = page({'thing.h': header, 'stray.h': '/** @file stray.h\n * @brief Stray. */\n'},
                    {'first': 'tb_thing_create();'})
    finally:
        GROUPS[:], TASKS[:] = saved
    for wanted in ['### 1. Make one', '- `tb_thing *tb_thing_create(void)`: Make a thing '
                   '(`badger/thing.h`)', 'Examples that call `tb_thing_create()`: '
                   '[`first`](../examples/first).', '## Things', '### `badger/thing.h`',
                   'Things: made, named and destroyed.', '## Other headers',
                   '### `badger/stray.h`', 'from the 3 functions']:
        answers.append((wanted in text, True))
    answers.append(('absent.h' in text, False))
    wrong = [(actual, wanted) for actual, wanted in answers if actual != wanted]
    for actual, wanted in wrong:
        print(f'self-test: got {actual!r}, expected {wanted!r}')
    return wrong


def main():
    arguments = sys.argv[1:]
    if arguments == ['--self-test']:
        if self_test():
            sys.exit(1)
        print('The cheat sheet\'s generator gives the known answers.')
        return
    if arguments not in ([], ['--check']):
        sys.exit(__doc__)
    text = page(*read_tree(ROOT))
    if arguments == ['--check']:
        have = PAGE.read_text(encoding='utf-8') if PAGE.exists() else ''
        if have != text:
            sys.exit('docs/c-cheatsheet.md is not what the public headers and the examples '
                     'give: run `python tools/c_cheatsheet.py` and commit the page.')
        print('docs/c-cheatsheet.md is what the public headers give.')
        return
    PAGE.write_text(text, encoding='utf-8', newline='\n')
    print(f'Wrote docs/c-cheatsheet.md: {text.count(chr(10))} lines.')


if __name__ == '__main__':
    main()
