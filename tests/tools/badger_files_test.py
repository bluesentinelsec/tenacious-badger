"""Ship the files of a project in C each way that badger ships them, and read them back.

    python badger_files_test.py <cmake> <build> <configuration> <work directory>

The build is installed in the work directory first. A tool that prints two of its files,
from two directories, is one program throughout. Its debug build reads the directories
where they are, and its release build has the files inside it. Packaged with a password,
they are in one file beside the program: neither that file nor the program has their
text, the password or the key in it. `badger pack` makes the same file. A file that is missing,
or of another password, is said by name.
"""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import time
import zipfile

cmake, build, configuration, work = sys.argv[1], *map(str, sys.argv[2:4]), Path(sys.argv[4])
prefix = work / 'prefix'
projects = work / 'projects'
shutil.rmtree(projects, ignore_errors=True)
projects.mkdir(parents=True)
subprocess.run([cmake, '--install', build, '--config', configuration, '--prefix', str(prefix)],
               check=True, stdout=subprocess.DEVNULL)
suffix = '.exe' if os.name == 'nt' else ''
badger = prefix / 'bin' / f'badger{suffix}'
environment = dict(os.environ, NO_COLOR='1', BADGER_ENGINE=str(prefix))
environment['PATH'] = os.pathsep.join([str(Path(cmake).parent), environment.get('PATH', '')])
environment.pop('BADGER_PACKAGE_PASSWORD', None)

PASSWORD = 'correct; horse [battery'
GREETING, LEVEL = 'Good morning, badger', 'A level of snow and pines'
MAIN = '''#include "badger/fmt.h"
#include "badger/stream.h"
#include "badger/vfs.h"
#include "badger_project.h"

#include <stdlib.h>
#include <string.h>

static bool show(tb_vfs *vfs, const char *name)
{
    tb_stream file = {0};
    char text[256] = {0};
    size_t length = 0;
    const tb_vfs_result opened = tb_vfs_open(vfs, name, strlen(name), NULL, &file);
    if (opened != TB_VFS_OK)
    {
        (void)tb_fmt_print("%s: %s\\n", name, tb_vfs_result_name(opened));
        return false;
    }
    (void)tb_stream_read(&file, text, sizeof(text) - 1, &length);
    (void)tb_stream_close(&file);
    (void)tb_fmt_print("%s\\n", text);
    return true;
}

int main(int count, char **values)
{
    char problem[1024] = {0};
    if (count == 2 && strcmp(values[1], "--version") == 0)
    {
        (void)tb_fmt_print("%s\\n", PROJECT_VERSION);
        return EXIT_SUCCESS;
    }
    tb_vfs *const vfs = tb_vfs_create(NULL);
    if (tb_vfs_mount_carried(vfs, "", 0, &project_files, 0, problem, sizeof(problem)) !=
        TB_VFS_OK)
    {
        (void)tb_fmt_print_error("%s\\n", problem);
        tb_vfs_destroy(vfs);
        return 3;
    }
    const bool first = show(vfs, "data/greeting.txt");
    const bool second = show(vfs, "art/levels/one.txt");
    tb_vfs_destroy(vfs);
    return first && second ? EXIT_SUCCESS : 4;
}
'''


def run(directory, *arguments, program=badger, **extra):
    result = subprocess.run([str(program), *map(str, arguments)], cwd=directory,
                            capture_output=True, stdin=subprocess.DEVNULL,
                            env={**environment, **extra}, timeout=600)
    return (result.returncode, result.stdout.decode('utf-8', 'replace').replace('\r\n', '\n'),
            result.stderr.decode('utf-8', 'replace').replace('\r\n', '\n'))


def expect(condition, message, *output):
    if not condition:
        raise AssertionError('\n'.join([message, '--- output:', *map(str, output)]))


def write(path, text):
    # The make that macOS has compares times in whole seconds.
    time.sleep(1.1)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding='utf-8', newline='\n')


def describe(project, **files):
    path = project / 'project.json'
    write(path, json.dumps({**json.loads(path.read_text(encoding='utf-8')), 'build': files}))


def shows(program, *texts, status=0, **extra):
    """That a program, run from elsewhere, prints these and nothing else."""
    code, out, err = run(work, program=program, **extra)
    expect(code == status and out == ''.join(f'{text}\n' for text in texts),
           f'{program} shows {texts}', code, out, err)
    return err


def unpacked(out):
    archive = Path(out.strip())
    folder = work / 'unpacked' / archive.name.split('.zip')[0].split('.tar')[0]
    shutil.rmtree(folder, ignore_errors=True)
    if archive.suffix == '.zip':
        with zipfile.ZipFile(archive) as stream:
            stream.extractall(work / 'unpacked')
    else:
        with tarfile.open(archive) as stream:
            stream.extractall(work / 'unpacked')
    return folder, folder / f'Files{suffix}'


def ok(result, message):
    expect(result[0] == 0, message, *result)
    return result[1]


ok(run(projects, 'new', '--name', 'Files', '--type', 'tool', '--vcs', 'none', '--no-scaffold',
       '--yes'), 'made')
project = projects / 'Files'
for source in (project / 'src').rglob('*.c'):
    source.unlink()
write(project / 'src/main.c', MAIN)
write(project / 'src/files_test.c', '''#include "badger/test.h"
#include "badger/vfs.h"
#include "badger_project.h"

TB_TEST(files, are_read_by_a_test_too)
{
    tb_vfs *const vfs = tb_vfs_create(NULL);
    tb_vfs_info info = {TB_VFS_DIRECTORY, 0};
    TB_TEST_REQUIRE_INT(tb_vfs_mount_carried(vfs, "", 0, &project_files, 0, NULL, 0), ==, TB_VFS_OK);
    TB_TEST_EXPECT_INT(tb_vfs_query(vfs, "art/levels/one.txt", 18, &info), ==, TB_VFS_OK);
    TB_TEST_EXPECT_INT(info.kind, ==, TB_VFS_FILE);
    tb_vfs_destroy(vfs);
}
''')
greeting, level = project / 'data/greeting.txt', project / 'art/levels/one.txt'
write(greeting, GREETING)
write(level, LEVEL)

# What is wrong with the manifest's directories is said before anything is built.
for name, said in [('../elsewhere', 'is none'), ('art//levels', 'is none'), ('music', 'no directory')]:
    describe(project, directories=['data', name])
    status, out, err = run(project, 'build')
    expect(status == 1 and said in err and name in err, f'{name} is refused', out, err)
describe(project, directories=['data', 'art/levels'])

# To debug, the directories are read live: a change is seen without a build.
debug = Path(ok(run(project, 'build'), 'built').strip())
shows(debug, GREETING, LEVEL)
write(greeting, 'Changed since')
shows(debug, 'Changed since', LEVEL)
write(greeting, GREETING)
ok(run(project, 'test'), 'tested')
(project / 'data').rename(project / 'aside')
err = shows(debug, status=3)
expect('data' in err and 'badger package' in err, 'a directory that is gone is said', err)
(project / 'aside').rename(project / 'data')

# For release they are inside it, as they were when it was built.
release = Path(ok(run(project, 'build', '--release'), 'built for release').strip())
write(greeting, 'Changed since')
shows(release, GREETING, LEVEL)
ok(run(project, 'build', '--release'), 'built again')
shows(release, 'Changed since', LEVEL)
kept = level.read_text(encoding='utf-8')
level.unlink()
write(project / 'art/levels/two.txt', 'Another')
ok(run(project, 'build', '--release'), 'built without a file')
shows(release, 'Changed since', 'art/levels/one.txt: not found', status=4)
(project / 'art/levels/two.txt').unlink()
write(level, kept)
write(greeting, GREETING)
ok(run(project, 'test', '--release'), 'tested for release')

# Beside it, and obfuscated by a password: nothing of either can be read.
password = work / 'password.txt'
password.write_text(PASSWORD + '\n', encoding='utf-8')
describe(project, directories=['data', 'art/levels'], data='archive', obfuscate=True)
folder, program = unpacked(ok(run(project, 'package', BADGER_PACKAGE_PASSWORD=PASSWORD),
                              'packaged with a password'))
beside = folder / 'Files.bpk'
expect(beside.is_file(), 'the files are beside it', *folder.iterdir())
key = hashlib.sha256(b'Tenacious Badger package key v1:' + PASSWORD.encode()).digest()
for name in [program, beside]:
    held = name.read_bytes()
    for secret in [GREETING, LEVEL, PASSWORD, key.hex()]:
        expect(secret.encode() not in held, f'{name.name} has {secret}')
    expect(key[:8] not in held, f'{name.name} has the key')
expect(b'greeting.txt' not in beside.read_bytes(), 'the names are hidden too')
shows(program, GREETING, LEVEL)

# badger pack makes what the program reads, given the same password; another's is refused.
write(greeting, 'Packed by hand')
packed = run(project, 'pack', '--directory', 'data', '--directory', 'art/levels', '--output', beside,
             '--password-file', password)
expect('obfuscated' in ok(packed, 'packed'), 'it says so', *packed)
shows(program, 'Packed by hand', LEVEL)
ok(run(project, 'pack', '--directory', 'data', '-o', beside, '--password', 'another'), 'another')
err = shows(program, status=3)
expect('Files.bpk' in err and 'wrong key' in err, 'the wrong file is said', err)
beside.unlink()
err = shows(program, status=3)
expect('Files.bpk is missing' in err, 'the missing file is said', err)
write(greeting, GREETING)

# A build that reads them live needs no key, and makes none.
kept_key = project / '.badger/package.key'
expect(not kept_key.exists(), 'a password makes no key file')
ok(run(project, 'build'), 'built to debug')
expect(not kept_key.exists(), 'a live build makes no key file')

# The flags say otherwise than the manifest, and a debug package has its files with it.
folder, program = unpacked(ok(run(project, 'package', '--debug', '--data', 'embed'),
                              'packaged to debug'))
expect(not (folder / 'Files.bpk').exists() and kept_key.is_file(),
       'inside it, with a key made once', *folder.iterdir())
project.rename(projects / 'Moved')
shows(program, GREETING, LEVEL)
(projects / 'Moved').rename(project)
status, out, err = run(project, 'build', '--key-file', password, '--password', 'x')
expect(status == 2 and 'give one of' in err, 'two keys', out, err)
status, out, err = run(project, 'build', '--release', '--key-file', password)
expect(status == 1 and '64 hexadecimal' in err, 'a file that is no key', out, err)

# What badger pack refuses.
for arguments, said in [(['--directory', 'nowhere', '-o', 'a.bpk'], 'nowhere'),
                        (['--directory', 'data', '-o', 'data/a.bpk'], 'lies in what it would pack'),
                        (['--directory', 'data', '-o', 'no/such/a.bpk'], 'a.bpk')]:
    status, out, err = run(project, 'pack', *arguments)
    expect(status == 1 and said in err, f'pack {arguments}', out, err)
expect(not list(project.rglob('*.part')), 'nothing half written is left')

# CMake by itself, as an IDE runs it, ships them the same.
tree = work / 'tree'
shutil.rmtree(tree, ignore_errors=True)
settings = [] if os.name == 'nt' else ['-DCMAKE_BUILD_TYPE=Release']
ok(run(project, '-S', project, '-B', tree, *settings, f'-DBADGER_ENGINE={prefix}', program=cmake,
       BADGER_PACKAGE_PASSWORD=PASSWORD), 'configured')
ok(run(project, '--build', tree, '--config', 'Release', program=cmake), 'built by CMake')
program = tree / f'bin/Release/Files{suffix}'
expect((program.parent / 'Files.bpk').is_file(), 'beside it', *program.parent.iterdir())
shows(program, GREETING, LEVEL)
ok(run(project, 'pack', '--directory', 'data', '--directory', 'art/levels', '-o',
       program.parent / 'Files.bpk', BADGER_PACKAGE_PASSWORD=PASSWORD), 'packed without a key')
shows(program, GREETING, LEVEL)

# A library is loaded from anywhere, so what it reads is inside it.
ok(run(projects, 'new', '--name', 'Kit', '--type', 'library', '--vcs', 'none', '--yes'), 'a library')
describe(projects / 'Kit', data='archive')
status, out, err = run(projects / 'Kit', 'build', '--release')
expect(status == 1 and 'has its files inside it' in err, 'a library beside its files', out, err)
