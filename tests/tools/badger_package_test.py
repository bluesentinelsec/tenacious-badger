"""Package projects in C with `badger package`, as a user would, and look in the archives.

    python badger_package_test.py <cmake> <build> <configuration> <work directory>

The build is installed in the work directory first. A game is packaged: its archive,
read here with Python's own readers, holds the program, its licenses and what its
system's desktop reads, and what the project's CMakeLists.txt installs. A tool is one
program in a folder. A program that does not say its version is refused, and nothing
of it is left; --no-check packages it. A debug package has what a debugger reads, and a
release package is refused with it.
"""
import hashlib
import json
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import sys
import tarfile
import time
import xml.etree.ElementTree as ET
import zipfile

cmake, build, configuration, work = sys.argv[1], *map(str, sys.argv[2:4]), Path(sys.argv[4])
prefix = work / 'prefix'
projects = work / 'projects'
unpacked = work / 'unpacked'
for directory in [projects, unpacked]:
    shutil.rmtree(directory, ignore_errors=True)
    directory.mkdir(parents=True)
subprocess.run([cmake, '--install', build, '--config', configuration, '--prefix', str(prefix)],
               check=True, stdout=subprocess.DEVNULL)
windows, macos = os.name == 'nt', sys.platform == 'darwin'
suffix = '.exe' if windows else ''
badger = prefix / 'bin' / f'badger{suffix}'
environment = dict(os.environ, NO_COLOR='1')
environment['PATH'] = os.pathsep.join([str(Path(cmake).parent), environment.get('PATH', '')])
# The engine that was installed, compiled already, in place of one that is fetched.
environment['BADGER_ENGINE'] = str(prefix)


def run(directory, *arguments):
    result = subprocess.run([str(badger), *arguments], cwd=directory, capture_output=True,
                            stdin=subprocess.DEVNULL, env=environment, timeout=600)
    return (result.returncode, result.stdout.decode('utf-8', 'replace').replace('\r\n', '\n'),
            result.stderr.decode('utf-8', 'replace').replace('\r\n', '\n'))


def expect(condition, message, *output):
    if not condition:
        raise AssertionError('\n'.join([message, '--- output:', *map(str, output)]))


def make(name, kind):
    status, out, err = run(projects, 'new', '--name', name, '--type', kind, '--vcs', 'none', '--yes')
    expect(status == 0, 'made', out, err)
    return projects / name.replace(' ', '-')


def describe(project, **fields):
    path = project / 'project.json'
    path.write_text(json.dumps({**json.loads(path.read_text(encoding='utf-8')), **fields}),
                    encoding='utf-8')


def unpack(out):
    """The folder of the archive that `badger package` named, and nothing else."""
    archive = Path(out.strip())
    expect(archive.is_absolute() and archive.is_file(), 'its path is all it writes', out)
    said = Path(f'{archive}.sha256').read_text(encoding='utf-8').split()
    expect(said == [hashlib.sha256(archive.read_bytes()).hexdigest(), archive.name], 'checksum', said)
    if macos and archive.suffix == '.zip':
        # Python's reader leaves out what may be run.
        subprocess.run(['ditto', '-x', '-k', str(archive), str(unpacked)], check=True)
    elif archive.suffix == '.zip':
        with zipfile.ZipFile(archive) as stream:
            stream.extractall(unpacked)
    else:
        with tarfile.open(archive) as stream:
            stream.extractall(unpacked)
    folder = unpacked / archive.name.removesuffix('.zip').removesuffix('.tar.gz')
    expect(folder.is_dir(), 'one folder of its name', list(unpacked.iterdir()))
    return folder


def files(folder):
    return sorted(path.relative_to(folder).as_posix() for path in folder.rglob('*') if path.is_file())


# A game, with an icon and a file of its own beside it.
game = make('Star Road', 'game')
describe(game, project_version='1.2.0', publisher='someone', icon='/Game/icon.png')
shutil.copy(prefix / 'lib/cmake/TenaciousBadger/badger_project.png', game / 'icon.png')
(game / 'LEVELS.txt').write_text('One.\n', encoding='utf-8')
with (game / 'CMakeLists.txt').open('a', encoding='utf-8') as listing:
    listing.write('install(FILES LEVELS.txt DESTINATION extras)\n')
status, out, err = run(game, 'package')
expect(status == 0 and 'it runs from its archive' in err, 'packaged', out, err)
expect('[links]' not in err, 'needs only the system', err)
folder = unpack(out)
identifier = json.loads((game / 'project.json').read_text(encoding='utf-8'))['id']
documents = ['LICENSE', 'NOTICES', 'README.txt']
if windows:
    expect(files(folder) == sorted([*documents, 'Star-Road.exe', 'extras/LEVELS.txt']), 'its files',
           files(folder))
    command = ('$s = Get-AuthenticodeSignature -LiteralPath $env:TB_PROGRAM; '
               '"$($s.SignerCertificate.Subject)|$($s.Status)"')
    shown = subprocess.run(['powershell', '-NoProfile', '-NonInteractive', '-Command', command],
                           env={**{key: value for key, value in environment.items()
                                   if key.upper() != 'PSMODULEPATH'},
                                'TB_PROGRAM': str(folder / 'Star-Road.exe')},
                           capture_output=True, text=True, timeout=120).stdout.strip()
    expect(shown.startswith('CN=someone|') and not shown.endswith(('NotSigned', 'HashMismatch')),
           'signed', shown)
elif macos:
    bundle = folder / 'Star Road.app'
    expect(files(folder) == sorted([*documents, *(f'Star Road.app/Contents/{name}' for name in [
        'Info.plist', 'MacOS/Star-Road', 'Resources/LICENSE', 'Resources/NOTICES',
        'Resources/Star-Road.icns', 'Resources/extras/LEVELS.txt',
        '_CodeSignature/CodeResources'])]), 'its files', files(folder))
    info = plistlib.loads((bundle / 'Contents/Info.plist').read_bytes())
    expect(info['CFBundleIdentifier'] == identifier and info['CFBundleName'] == 'Star Road'
           and info['CFBundleShortVersionString'] == '1.2.0'
           and info['LSMinimumSystemVersion'] == '13.0', 'Info.plist', info)
    subprocess.run(['codesign', '--verify', '--deep', '--strict', str(bundle)], check=True)
else:
    share = {'applications': f'{identifier}.desktop', 'metainfo': f'{identifier}.metainfo.xml',
             'icons/hicolor/256x256/apps': f'{identifier}.png'}
    expect(files(folder) == sorted([*documents, 'Star-Road', 'extras/LEVELS.txt', *(
        f'share/{place}/{name}' for place, name in share.items())]), 'its files', files(folder))
    entry = (folder / 'share/applications' / share['applications']).read_text(encoding='utf-8')
    expect('Name=Star Road\n' in entry and 'Exec=Star-Road\n' in entry, 'desktop entry', entry)
    tree = ET.parse(folder / 'share/metainfo' / share['metainfo'])
    expect(tree.findtext('id') == identifier and tree.findtext('developer/name') == 'someone',
           'AppStream')
notices = (folder / 'NOTICES').read_text(encoding='utf-8')
expect('Apache License' in notices and 'licenses/mruby/LICENSE' in notices
       and 'licenses/fonts/Inter-OFL.txt' in notices, 'the licenses of what it carries', notices[:400])
readme = (folder / 'README.txt').read_text(encoding='utf-8')
expect('Star Road 1.2.0' in readme, 'README.txt', readme)
if not windows and not macos:
    glibc = re.search(r'glibc 2\.(\d+) or newer', readme)
    # The engine compiled as C++, or to count coverage, takes newer functions
    # (tests/CMakeLists.txt).
    cache = (Path(build) / 'CMakeCache.txt').read_text(encoding='utf-8')
    oldest = 38 if re.search(r'^TB_(?:BUILD_AS_CPP|ENABLE_COVERAGE):\w+=(ON|1|TRUE)$', cache, re.MULTILINE) else 34
    expect(glibc and int(glibc[1]) <= oldest, 'the glibc it needs is one that older systems have', readme)
else:
    expect('glibc' not in readme, 'says nothing of Linux', readme)
manifest = json.loads(next((game / 'out/dist').glob('*.json')).read_text(encoding='utf-8'))
expect(manifest['type'] == 'app' and (folder / manifest['entry']).is_file(), 'dist manifest', manifest)

# A tool: one program, with its icon and version in it where the system has them so.
tool = make('Word Count', 'tool')
status, out, err = run(tool, 'package')
expect(status == 0, 'packaged a tool', out, err)
folder = unpack(out)
expect(files(folder) == sorted([*documents, f'Word-Count{suffix}']), "a tool's files", files(folder))
said = subprocess.run([str(folder / f'Word-Count{suffix}'), 'Ann'], capture_output=True, text=True,
                      timeout=60)
expect(said.stdout == 'Hello, Ann!\n', 'it runs', said)

# Its debug build, whose symbols go with it, beside the release one, which has none.
status, out, err = run(tool, 'package', '--debug')
expect(status == 0 and 'with its symbols; it runs from its archive' in err, 'packaged to debug', out, err)
folder = unpack(out)
expect(folder.name.endswith('-debug'), 'its name says so', folder)
program = folder / f'Word-Count{suffix}'
if windows:
    expect(files(folder) == sorted([*documents, program.name, 'Word-Count.pdb']), 'symbols',
           files(folder))
    expect(b'greeting_write' in (folder / 'Word-Count.pdb').read_bytes(), "the program's own")
elif macos:
    symbols = folder / 'Word-Count.dSYM/Contents/Resources/DWARF/Word-Count'
    expect(symbols.is_file() and b'greeting_write' in symbols.read_bytes(), 'symbols', files(folder))
else:
    expect(files(folder) == sorted([*documents, program.name]), 'one file', files(folder))
    expect(b'greeting_write' in program.read_bytes(), 'symbols in the program')
made = {json.loads(path.read_text(encoding='utf-8'))['configuration']
        for path in (tool / 'out/dist').glob('*.json')}
expect(made == {'debug', 'release'}, 'both are kept', made)
expect(run(tool, 'package', '--debug', '--release')[0] == 2, 'one of them at a time')

# A release build that was given symbols is not packaged.
listing = tool / 'CMakeLists.txt'
known = listing.read_text(encoding='utf-8')
# The options badger_project() strips a release build with are taken away.
options = ('target_link_options(program PRIVATE /DEBUG)' if windows else
           'set_target_properties(program PROPERTIES LINK_OPTIONS "")\n'
           'foreach(target IN ITEMS program program_code)\n'
           '    target_compile_options(${target} PRIVATE -g)\n'
           'endforeach()')
listing.write_text(f'{known}{options}\n', encoding='utf-8')
status, out, err = run(tool, 'package')
expect(status == 1 and out == '' and 'has debug symbols' in err, 'refused with symbols', out, err)
listing.write_text(known, encoding='utf-8')
shutil.rmtree(tool / 'out/dist')

# One that does not say its version is not packaged, unless that is asked for.
source = tool / 'src' / 'main.c'
# macOS's make compares whole seconds: later than the second it was compiled in.
time.sleep(1.1)
source.write_text('int main(void)\n{\n    return 0;\n}\n', encoding='utf-8')
status, out, err = run(tool, 'package')
expect(status == 1 and out == '' and 'did not answer --version with 0.1.0' in err, 'refused', out, err)
expect(not list((tool / 'out/dist').iterdir()), 'nothing is left', list((tool / 'out/dist').iterdir()))
status, out, err = run(tool, 'package', '--no-check')
expect(status == 0 and 'not checked' in err and Path(out.strip()).is_file(), 'not checked', out, err)

# An icon that is no picture is said by its name.
describe(tool, icon='/Game/project.json')
status, out, err = run(tool, 'package', '--no-check')
expect((status == 1) == windows, 'a tool has an icon on Windows alone', out, err)
# An app's is read on every system: in the build on Windows, and after it elsewhere.
describe(game, icon='/Game/project.json')
status, out, err = run(game, 'package')
expect(status == 1 and out == '' and 'project.json' in err, "an app's icon", out, err)
print('badger packaged a game and a tool in C, and refused one that did not answer.')
