"""Make, extract and check the release of a program that is one executable (stdlib only).

    python tools/package_program.py --build build/release --program foundry
        [--output dist] [--play vulkan] [--software]

The program is one badger_demo_add(... PROGRAM) built (demo/program.cmake): its
executable carries its files, so its release is that executable, with its
licenses and how to start it, as its platform has a program: a ZIP on Windows,
Name.app in a ZIP on macOS, a tar.gz with desktop metadata on Linux.

On Windows NVIDIA's libraries for DLSS and Reflex go beside it, in streamline/,
with their licenses, where tools/fetch_streamline.py has put them in
vendor/streamline/ (decision 0055). A release made without them draws with the
engine's own upscaler.

--play NAME also draws some frames with that graphics API, from the extracted
release, and checks that they show something; it needs a display.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import shutil
import struct
import subprocess
import tarfile
import tempfile
import xml.etree.ElementTree as ET
import zipfile

from package_desktop import (ROOT, copy_font_licenses, copy_mruby_license, require, run,
                             verify_font_licenses, verify_mruby_license,
                             verify_windows_signatures)
from program_imports import beyond_base

STREAMLINE = ROOT / 'vendor/streamline'
OPERATING_SYSTEMS = {'Windows': 'windows', 'Darwin': 'macos', 'Linux': 'linux'}
ARCHITECTURES = {'amd64': 'x86_64', 'x86_64': 'x86_64', 'arm64': 'arm64', 'aarch64': 'arm64'}
# What a few frames may take on a processor alone, in seconds.
PLAY_SECONDS = 300
# The fewest different colors a picture of a scene has; a frame that was only
# cleared has one.
FEWEST_COLORS = 64


def bundle_name(metadata):
    return f"{metadata['title']}.app"


def executable_path(folder, metadata, system):
    if system == 'Windows':
        return folder / f"{metadata['name']}.exe"
    if system == 'Darwin':
        return folder / bundle_name(metadata) / 'Contents/MacOS' / metadata['name']
    return folder / metadata['name']


def digest_of(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def verify_streamline(folder, metadata):
    """Each of NVIDIA's libraries is the one fetched and signed by NVIDIA, and
    its licenses are beside it."""
    shipped = folder / 'streamline'
    expected = metadata['streamline_sha256']
    if not expected:
        require(not shipped.exists(), 'NVIDIA libraries the build information does not name')
        return
    for name, digest in expected.items():
        require((shipped / name).is_file(), f'Missing from streamline/: {name}')
        require(digest_of(shipped / name) == digest, f'streamline/{name} differs from the one fetched')
    for name in ['license.txt', 'nvngx_dlss.license.txt', 'reflex.license.txt']:
        require(name in expected, f"Missing NVIDIA's license: {name}")
    environment = {**os.environ, 'TB_STREAMLINE': str(shipped)}
    environment.pop('PSModulePath', None)
    command = ("$ErrorActionPreference = 'Stop'; "
               "foreach ($file in Get-ChildItem -LiteralPath $env:TB_STREAMLINE -Filter *.dll) { "
               "$signature = Get-AuthenticodeSignature -LiteralPath $file.FullName; "
               "if ($signature.Status -ne 'Valid' -or "
               "$signature.SignerCertificate.Subject -notmatch 'O=\"?NVIDIA Corporation') "
               "{ throw ($file.Name + ' is not signed by NVIDIA') } }")
    run(['powershell', '-NoProfile', '-NonInteractive', '-Command', command], env=environment)


def verify_windows(folder, metadata):
    verify_windows_signatures(folder, metadata['publisher'], leaving_out=folder / 'streamline')
    environment = {**os.environ, 'TB_PROGRAM': str(executable_path(folder, metadata, 'Windows')),
                   'TB_TITLE': metadata['title'], 'TB_VERSION': metadata['version'],
                   'TB_PUBLISHER': metadata['publisher']}
    command = ("$info = (Get-Item -LiteralPath $env:TB_PROGRAM).VersionInfo; "
               "if ($info.CompanyName -ne $env:TB_PUBLISHER -or $info.ProductName -ne $env:TB_TITLE "
               "-or $info.ProductVersion -ne $env:TB_VERSION "
               "-or $info.FileDescription -ne $env:TB_TITLE) "
               "{ throw 'Incorrect native executable metadata' }")
    run(['powershell', '-NoProfile', '-Command', command], env=environment)
    verify_streamline(folder, metadata)


def verify_macos(folder, metadata):
    bundle = folder / bundle_name(metadata)
    with (bundle / 'Contents/Info.plist').open('rb') as stream:
        info = plistlib.load(stream)
    expected = {'CFBundleIdentifier': metadata['identifier'],
                'CFBundleDisplayName': metadata['title'],
                'CFBundleExecutable': metadata['name'],
                'CFBundleShortVersionString': metadata['version'],
                'CFBundleVersion': metadata['version'],
                'LSMinimumSystemVersion': metadata['macos_deployment_target']}
    for key, value in expected.items():
        require(info[key] == value, f'Info.plist has {key} {info[key]}, not {value}')
    require(metadata['publisher'] in info['NSHumanReadableCopyright'], 'Incorrect bundle publisher')
    require((bundle / 'Contents/Resources' / info['CFBundleIconFile']).is_file(), 'Missing icon')
    run(['codesign', '--verify', '--deep', '--strict', bundle])


def verify_linux(folder, metadata):
    identifier = metadata['identifier']
    entry = (folder / 'share/applications' / f'{identifier}.desktop').read_text(encoding='utf-8')
    require(f"Exec={metadata['name']}\n" in entry and f"Name={metadata['title']}\n" in entry,
            'Incorrect desktop entry')
    tree = ET.parse(folder / 'share/metainfo' / f'{identifier}.metainfo.xml')
    require(tree.findtext('id') == identifier, 'Incorrect AppStream identifier')
    require(tree.findtext('developer/name') == metadata['publisher'], 'Incorrect AppStream publisher')
    for size, extension in [('256x256', 'png'), ('scalable', 'svg')]:
        require((folder / f'share/icons/hicolor/{size}/apps/{identifier}.{extension}').is_file(),
                f'Missing {size} icon')


def verify(folder, metadata, system):
    """Everything the release says of itself, and that it runs."""
    executable = executable_path(folder, metadata, system)
    require((folder / 'LICENSE').is_file(), 'Missing Apache-2.0 license')
    require(metadata['publisher'] in (folder / 'NOTICE').read_text(encoding='utf-8'),
            'Missing personal attribution')
    # The licenses NOTICE, which is the engine's, points to.
    verify_font_licenses(folder)
    verify_mruby_license(folder)
    {'Windows': verify_windows, 'Darwin': verify_macos, 'Linux': verify_linux}[system](folder, metadata)
    needed = beyond_base(executable)
    require(needed == [], f'{executable.name} is linked to {needed}')
    # With no player's file of this machine read or written.
    with tempfile.TemporaryDirectory(prefix='tb-player-') as player:
        environment = {**os.environ, 'HOME': player, 'XDG_CONFIG_HOME': player, 'APPDATA': player}
        name = f"{metadata['name']} {metadata['version']}"
        said = run([executable, '--version'], cwd=folder, env=environment).strip()
        # The release, or the release and the commit it was built from.
        require(said == name or said.startswith(name + '+'), f'It says that it is {said}')
        run([executable, '--selftest'], cwd=folder, env=environment)


def colors_of(picture):
    """How many colors a 24- or 32-bit BMP has."""
    data = picture.read_bytes()
    start, = struct.unpack_from('<I', data, 10)
    width, height, _, bits = struct.unpack_from('<iiHH', data, 18)
    size = bits // 8
    stride = (width * size + 3) // 4 * 4
    return len({data[start + row * stride + column * size:][:3]
                for row in range(0, abs(height), 4) for column in range(0, width, 4)})


def play(folder, metadata, system, renderer, software):
    """Draw enough frames that the program has loaded, and look at the last."""
    with tempfile.TemporaryDirectory(prefix='tb-player-') as player:
        picture = Path(player) / 'frame.bmp'
        # A macOS program finds the window system by its user's own home.
        environment = {**os.environ, 'XDG_CONFIG_HOME': player, 'APPDATA': player}
        arguments = [executable_path(folder, metadata, system), f'--renderer={renderer}',
                     '--no-audio', f"--settings-file={Path(player) / 'none.cfg'}",
                     '--set=display.window_mode=windowed', '--set=display.window_width=960',
                     '--set=display.window_height=540', '--set=gameplay.pause_when_unfocused=false',
                     '--frames=40', f'--capture={picture}'] + (['--software'] if software else [])
        result = subprocess.run([str(value) for value in arguments], cwd=folder, env=environment,
                                capture_output=True, text=True, timeout=PLAY_SECONDS)
        said = result.stdout + result.stderr
        require(result.returncode == 0, f'It ended with {result.returncode}:\n{said}')
        require(f'drawing with {renderer} on ' in said, f'It drew with another API:\n{said}')
        colors = colors_of(picture)
        require(colors >= FEWEST_COLORS, f'Its picture has only {colors} colors')
    print(f"Played {metadata['name']} with {renderer}: {colors} colors")


def stage_windows(build, folder, metadata):
    shutil.copy2(build / 'bin' / f"{metadata['name']}.exe", folder)
    for document in ['self-signing.cer', 'signing.json']:
        shutil.copy2(build / 'signing' / document, folder / document)
    metadata['signing'] = json.loads((folder / 'signing.json').read_text(encoding='utf-8-sig'))
    metadata['minimum_runtime'] = 'Windows 10 or newer, x86_64'
    metadata['streamline_sha256'] = {}
    lines = [f"Run {metadata['name']}.exe.",
             'It is signed with a self-made certificate, whose public half is self-signing.cer, so '
             'Windows may ask before it first runs.']
    if (STREAMLINE / 'version.txt').is_file():
        shutil.copytree(STREAMLINE, folder / 'streamline')
        metadata['streamline_sha256'] = {path.name: digest_of(path)
                                         for path in sorted((folder / 'streamline').iterdir())}
        lines.append('streamline/ holds the libraries of NVIDIA DLSS and NVIDIA Reflex, which it uses '
                     'on a GeForce RTX. They are (c) NVIDIA Corporation, under the licenses beside '
                     'them. NVIDIA, GeForce RTX, NVIDIA DLSS and NVIDIA Reflex are trademarks or '
                     'registered trademarks of NVIDIA Corporation.')
    return lines


def stage_macos(build, folder, metadata):
    bundle = folder / bundle_name(metadata)
    for part in ['MacOS', 'Resources']:
        (bundle / 'Contents' / part).mkdir(parents=True)
    generated = build / 'generated/programs' / metadata['name']
    shutil.copy2(generated / 'Info.plist', bundle / 'Contents/Info.plist')
    shutil.copy2(build / 'bin' / metadata['name'], bundle / 'Contents/MacOS')
    shutil.copy2(ROOT / 'resources/icons/badger.icns',
                 bundle / 'Contents/Resources' / f"{metadata['name']}.icns")
    run(['codesign', '--force', '--sign', '-', '--timestamp=none', bundle])
    metadata['minimum_runtime'] = f"macOS {metadata['macos_deployment_target']} or newer, Apple silicon"
    metadata['signing'] = 'Ad-hoc signed; not Developer ID signed or notarized'
    return [f'Open {bundle.name}.',
            'It is signed on the machine that built it and not notarized, so macOS asks before it '
            'first runs: allow it in System Settings, under Privacy & Security.']


def stage_linux(build, folder, metadata):
    identifier = metadata['identifier']
    generated = build / 'generated/programs' / metadata['name']
    shutil.copy2(build / 'bin' / metadata['name'], folder)
    for category, extension in [('applications', 'desktop'), ('metainfo', 'metainfo.xml')]:
        (folder / 'share' / category).mkdir(parents=True)
        shutil.copy2(generated / f'{identifier}.{extension}', folder / 'share' / category)
    for size, extension in [('256x256', 'png'), ('scalable', 'svg')]:
        icons = folder / f'share/icons/hicolor/{size}/apps'
        icons.mkdir(parents=True)
        shutil.copy2(ROOT / f'resources/icons/badger.{extension}', icons / f'{identifier}.{extension}')
    library, version = platform.libc_ver()
    metadata['minimum_runtime'] = f'Linux with {library} {version} or newer'
    return [f"Run ./{metadata['name']}.",
            'share/ holds a desktop entry, metadata and icons, for a desktop that takes them.']


def make_archive(folder, output, system):
    if system == 'Linux':
        archive = output / f'{folder.name}.tar.gz'
        with tarfile.open(archive, 'w:gz') as stream:
            stream.add(folder, arcname=folder.name)
        return archive
    archive = output / f'{folder.name}.zip'
    if system == 'Darwin':
        run(['ditto', '-c', '-k', '--keepParent', folder, archive])
        return archive
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as stream:
        for path in sorted(folder.rglob('*')):
            if path.is_file():
                stream.write(path, path.relative_to(folder.parent))
    return archive


def extract(archive, destination, system):
    if system == 'Darwin':
        run(['ditto', '-x', '-k', archive, destination])
    elif system == 'Linux':
        with tarfile.open(archive) as stream:
            stream.extractall(destination, filter='data')
    else:
        with zipfile.ZipFile(archive) as stream:
            stream.extractall(destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--program', required=True)
    parser.add_argument('--output', type=Path, default=Path('dist'))
    parser.add_argument('--play', metavar='RENDERER')
    parser.add_argument('--software', action='store_true', help='play on the software adapter')
    arguments = parser.parse_args()
    build = arguments.build.resolve()
    output = arguments.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    system = platform.system()
    description = build / 'generated/programs' / arguments.program / 'program.json'
    require(description.is_file(), f'{arguments.program} is not a program of {build}')
    metadata = json.loads(description.read_text(encoding='utf-8'))
    require(metadata['version'] == (ROOT / 'VERSION').read_text().strip(), 'Build version is stale')
    for line in (build / 'CMakeCache.txt').read_text(encoding='utf-8').splitlines():
        if line.startswith('CMAKE_BUILD_TYPE:STRING='):
            require(line.split('=', 1)[1] in ['', 'Release'], 'Release a Release build')
    architecture = ARCHITECTURES[platform.machine().lower()]
    name = f"{metadata['name']}-{metadata['version']}-{OPERATING_SYSTEMS[system]}-{architecture}"
    with tempfile.TemporaryDirectory(prefix='tb-program-') as staging:
        folder = Path(staging) / name
        folder.mkdir()
        stage = {'Windows': stage_windows, 'Darwin': stage_macos, 'Linux': stage_linux}[system]
        launch = stage(build, folder, metadata)
        for document in ['LICENSE', 'NOTICE']:
            shutil.copy2(ROOT / document, folder / document)
        copy_font_licenses(folder)
        copy_mruby_license(folder)
        (folder / 'README.txt').write_text('\n\n'.join(
            [f"{metadata['title']} {metadata['version']}", metadata['summary'], *launch,
             'Escape, or Start on a gamepad, pauses it, and its options are in that menu.',
             f"Made with Tenacious Badger by {metadata['publisher']}. License: Apache-2.0 (LICENSE); "
             'what it carries of others is in NOTICE.']) + '\n', encoding='utf-8')
        (folder / 'BUILD-INFO.json').write_text(json.dumps(metadata, indent=2) + '\n', encoding='utf-8')
        verify(folder, metadata, system)
        archive = make_archive(folder, output, system)
    with tempfile.TemporaryDirectory(prefix='tb-extract-') as extracted:
        extract(archive, extracted, system)
        verify(Path(extracted) / name, metadata, system)
        if arguments.play is not None:
            play(Path(extracted) / name, metadata, system, arguments.play, arguments.software)
    digest = digest_of(archive)
    archive.with_name(archive.name + '.sha256').write_text(f'{digest}  {archive.name}\n')
    print(f'Validated release: {archive.name} ({archive.stat().st_size} bytes)\nSHA-256: {digest}')


if __name__ == '__main__':
    main()
