"""Stage, archive, extract, and smoke-test native Release exports of badger (stdlib only).

The export is badger, the studio and toolchain, with the engine library and the
files it reads at run time: its content (Demo/: the host's screens, each demo's
files, and the cards) and the shader libraries (Shaders/). On Windows and Linux
they sit beside the executable; on macOS the export assembles Badger.app around
the build's plain executable, with the library in Contents/Frameworks and the
files in Contents/Resources, where badger looks for them (docs/releasing.md).

The export also carries the compiled engine a project in C is built with
(Engine/), so that a compiler and CMake are all that such a project needs. The
extracted export makes, builds, tests and runs projects to prove it.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import shutil
import subprocess
import tarfile
import tempfile
import xml.etree.ElementTree as ET
import zipfile

from verify_install import check_projects

ROOT = Path(__file__).resolve().parents[1]


def run(arguments, **options):
    try:
        return subprocess.run([str(value) for value in arguments], check=True,
                              text=True, capture_output=True, timeout=60, **options).stdout
    except subprocess.CalledProcessError as error:
        raise RuntimeError(f"Native tool failed: {error.cmd}\n{error.stdout}{error.stderr}") from error


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def verify_windows_signatures(folder, publisher, leaving_out=None):
    """Every binary of the folder is signed with the project's certificate, but
    for those in `leaving_out`, a directory of another publisher's."""
    certificate = folder / 'self-signing.cer'
    description = folder / 'signing.json'
    require(certificate.is_file() and description.is_file(),
            'Windows exports require signing metadata; enable TB_WINDOWS_SELF_SIGN')
    signing = json.loads(description.read_text(encoding='utf-8-sig'))
    require(signing['publisher'] == publisher, 'Unexpected signing metadata publisher')
    with certificate.open('rb') as stream:
        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
    require(digest.lower() == signing['certificate_sha256'].lower(), 'Signing certificate fingerprint mismatch')
    binaries = [path for path in folder.rglob('*') if path.suffix.lower() in ['.exe', '.dll', '.pyd']
                and (leaving_out is None or leaving_out not in path.parents)]
    require(binaries, 'No Windows binaries found for signature verification')
    with tempfile.TemporaryDirectory(prefix='tb-signatures-') as temporary:
        manifest = Path(temporary) / 'binaries.txt'
        manifest.write_text('\n'.join(str(path.resolve()) for path in binaries) + '\n', encoding='utf-8-sig')
        # Windows' environment is copied with its names in capitals. PowerShell 5 loads the
        # modules of its successor if it inherits where they are.
        environment = os.environ.copy()
        environment.pop('PSMODULEPATH', None)
        run(['powershell', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
             '-File', ROOT / 'scripts/windows/Sign-Binary.ps1', '-Action', 'VerifyManifest',
             '-FilePath', manifest, '-CertificateFile', certificate], env=environment)
    return signing


def verify_font_licenses(folder):
    """The licenses of the fonts the engine carries travel with it (NOTICE)."""
    expected = sorted(path.name for path in (ROOT / 'resources/fonts/licenses').iterdir())
    shipped = folder / 'licenses/fonts'
    require(shipped.is_dir(), 'Missing the licenses of the embedded fonts')
    for name in expected + ['README.md']:
        require((shipped / name).is_file(), f'Missing font license: {name}')
    require('Px437 IBM VGA 8x16' in (folder / 'NOTICE').read_text(encoding='utf-8'),
            'Missing the attribution of the embedded fonts')


def copy_font_licenses(folder):
    shutil.copytree(ROOT / 'resources/fonts/licenses', folder / 'licenses/fonts')
    shutil.copy2(ROOT / 'resources/fonts/README.md', folder / 'licenses/fonts/README.md')


def verify_mruby_license(folder):
    """mruby's MIT license travels with the engine library that carries it (NOTICE)."""
    shipped = folder / 'licenses/mruby/LICENSE'
    require(shipped.is_file(), 'Missing the license of mruby')
    require(shipped.read_bytes() == (ROOT / 'src/mruby/LICENSE').read_bytes(),
            'The shipped license of mruby is not its license')
    require('mruby 3.4.0' in (folder / 'NOTICE').read_text(encoding='utf-8'),
            'Missing the attribution of mruby')


def copy_mruby_license(folder):
    (folder / 'licenses/mruby').mkdir(parents=True, exist_ok=True)
    shutil.copy2(ROOT / 'src/mruby/LICENSE', folder / 'licenses/mruby/LICENSE')


BUNDLE = 'Badger.app'


def resources(folder, system):
    """Where an export keeps badger's files: beside the executable, or in a
    macOS bundle's Resources, where badger looks for them."""
    if system == 'Darwin':
        return folder / BUNDLE / 'Contents/Resources'
    return folder


def shader_directory(folder, system):
    """Where an export keeps the renderer's shader libraries."""
    return resources(folder, system) / 'Shaders'


def copy_shader_libraries(build, folder, system):
    """The shader libraries the build wrote (bin/Shaders/<backend>.tbsl), which
    a Release game needs: it compiles no shaders at run time. Returns their
    names, for the check of the export."""
    built = build / 'bin/Shaders'
    libraries = sorted(path.name for path in built.glob('*.tbsl')) if built.is_dir() else []
    if libraries:
        destination = shader_directory(folder, system)
        destination.mkdir(parents=True, exist_ok=True)
        for name in libraries:
            shutil.copy2(built / name, destination / name)
    return libraries


def verify_shader_libraries(folder, metadata, system):
    """Every shader library the build wrote travels with the export, whole.
    Windows always has D3D12's and D3D11's, since the build compiles them there."""
    libraries = metadata['shader_libraries']
    if system == 'Windows':
        require('d3d12.tbsl' in libraries, 'The build wrote no D3D12 shader library')
        require('d3d11.tbsl' in libraries, 'The build wrote no D3D11 shader library')
    if system == 'Darwin':
        require('metal.tbsl' in libraries, 'The build wrote no Metal shader library')
    require('opengl.tbsl' in libraries, 'The build wrote no OpenGL shader library')
    require('software.tbsl' in libraries, 'The build wrote no shader library for software')
    if system in ('Windows', 'Linux'):
        require('vulkan.tbsl' in libraries, 'The build wrote no Vulkan shader library')
    for name in libraries:
        library = shader_directory(folder, system) / name
        require(library.is_file(), f'Missing shader library: {name}')
        digest = hashlib.sha256(library.read_bytes()).hexdigest()
        require(digest == metadata['shader_library_sha256'][name],
                f'Shader library differs from the build: {name}')


def content_directory(folder, system):
    """Where an export keeps badger's content: Demo/, its screens, each
    demo's files and the cards."""
    return resources(folder, system) / 'Demo'


def copy_content(build, folder, system):
    """badger's content as the build laid it out beside the executable.
    Returns each file's digest by its path in the content, for the check of
    the export."""
    built = build / 'bin/Demo'
    require(built.is_dir(), 'The build wrote no content for badger')
    destination = content_directory(folder, system)
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copytree(built, destination)
    return {path.relative_to(built).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
            for path in sorted(built.rglob('*')) if path.is_file()}


def verify_content(folder, metadata, system):
    """Every file of badger's content travels with the export, whole: the
    screens' files among them, which `badger selftest` then builds."""
    files = metadata['content_sha256']
    for screen in ['home', 'pause', 'options_menu']:
        require(f'Content/UI/{screen}.json' in files, f'The export carries no {screen} screen')
    for name, expected in files.items():
        path = content_directory(folder, system) / name
        require(path.is_file(), f'Missing content: {name}')
        require(hashlib.sha256(path.read_bytes()).hexdigest() == expected,
                f'Content differs from the build: {name}')


def badger_of(folder, system):
    """The export's executable."""
    return folder / {'Windows': 'badger.exe', 'Darwin': f'{BUNDLE}/Contents/MacOS/badger'}.get(
        system, 'badger')


def copy_engine(build, folder, system):
    """Install the engine as a project links it: headers, libraries, the CMake
    package and badger-pack, without badger itself, which the export has."""
    engine = resources(folder, system) / 'Engine'
    run(['cmake', '--install', build, '--config', 'Release', '--prefix', engine])
    for name in ['badger.exe', 'badger', 'badger-runtime-source.txt']:
        (engine / 'bin' / name).unlink(missing_ok=True)


def metadata_check(folder, metadata, system):
    version = metadata['version']
    publisher = metadata['publisher']
    identifier = metadata['identifier']
    require((folder / 'LICENSE').is_file(), 'Missing Apache-2.0 license')
    require(publisher in (folder / 'NOTICE').read_text(), 'Missing personal attribution')
    verify_font_licenses(folder)
    verify_mruby_license(folder)
    verify_shader_libraries(folder, metadata, system)
    verify_content(folder, metadata, system)
    if system == 'Windows':
        verify_windows_signatures(folder, publisher)
        executable = folder / 'badger.exe'
        environment = os.environ.copy()
        environment['TB_EXPORTED_EXE'] = str(executable)
        environment['TB_EXPECTED_VERSION'] = version
        environment['TB_EXPECTED_PUBLISHER'] = publisher
        command = "$info = (Get-Item $env:TB_EXPORTED_EXE).VersionInfo; if ($info.CompanyName -ne $env:TB_EXPECTED_PUBLISHER -or $info.ProductName -ne 'Tenacious Badger' -or $info.ProductVersion -ne $env:TB_EXPECTED_VERSION -or $info.FileDescription -ne 'Tenacious Badger Studio') { throw 'Incorrect native executable metadata' }"
        run(['powershell', '-NoProfile', '-Command', command], env=environment)
        vswhere = Path(os.environ['ProgramFiles(x86)']) / 'Microsoft Visual Studio/Installer/vswhere.exe'
        installation = Path(run([vswhere, '-latest', '-products', '*', '-requires',
                                 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
                                 '-property', 'installationPath']).strip())
        tools_version = (installation / 'VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt').read_text().strip()
        dumpbin = installation / 'VC/Tools/MSVC' / tools_version / 'bin/Hostx64/x64/dumpbin.exe'
        for binary in [executable, folder / 'badger.dll']:
            imports = run([dumpbin, '/dependents', binary]).lower()
            require(not any(name in imports for name in ['vcruntime', 'msvcp', 'asan', 'ubsan']),
                    f'Unexpected redistributable or sanitizer dependency in {binary.name}')
    elif system == 'Darwin':
        bundle = folder / BUNDLE
        executable = bundle / 'Contents/MacOS/badger'
        with (bundle / 'Contents/Info.plist').open('rb') as stream:
            info = plistlib.load(stream)
        require(info['CFBundleIdentifier'] == identifier, 'Incorrect bundle identifier')
        require(info['CFBundleShortVersionString'] == version, 'Incorrect bundle version')
        require(info['CFBundleVersion'] == version, 'Incorrect bundle build version')
        require(publisher in info['NSHumanReadableCopyright'], 'Incorrect bundle publisher')
        require(info['CFBundleExecutable'] == 'badger', 'Incorrect bundle executable')
        require(info['LSMinimumSystemVersion'] == metadata['macos_deployment_target'],
                'Incorrect bundle minimum system')
        require((bundle / 'Contents/Resources/badger.icns').is_file(), 'Missing macOS icon')
        require((bundle / 'Contents/Frameworks/libbadger.dylib').is_file(), 'Missing bundled engine')
        run(['codesign', '--verify', '--deep', '--strict', bundle])
        load_commands = run(['otool', '-l', executable])
        require('@executable_path/../Frameworks' in load_commands, 'Missing relative bundle runtime path')
        imports = run(['otool', '-L', executable]).lower()
        require('asan' not in imports and 'ubsan' not in imports, 'Sanitizer in release bundle')
    else:
        executable = folder / 'badger'
        desktop = folder / 'share/applications' / f'{identifier}.desktop'
        entry = desktop.read_text()
        require('Exec=badger' in entry and 'Terminal=false' in entry, 'Incorrect desktop entry')
        tree = ET.parse(folder / 'share/metainfo' / f'{identifier}.metainfo.xml')
        require(tree.findtext('id') == identifier, 'Incorrect AppStream identifier')
        require(tree.findtext('developer/name') == publisher, 'Incorrect AppStream publisher')
        require(tree.findtext('project_license') == 'Apache-2.0', 'Incorrect project license')
        require((folder / 'share/icons/hicolor/256x256/apps' / f'{identifier}.png').is_file(),
                'Missing Linux application icon')
        imports = run(['ldd', executable]).lower()
        require('not found' not in imports, 'Missing exported runtime library')
        require('asan' not in imports and 'ubsan' not in imports, 'Sanitizer in release archive')
        require(str(folder.resolve()).lower() in imports, 'Engine loaded outside the export')
    environment = os.environ.copy()
    for key in ['LD_LIBRARY_PATH', 'DYLD_LIBRARY_PATH', 'DYLD_FALLBACK_LIBRARY_PATH']:
        environment.pop(key, None)
    output = run([executable, 'selftest'], cwd=folder, env=environment).splitlines()
    # The release, or the release plus semver build metadata: + and the commit.
    require(len(output) == 3, f'Export smoke test failed: {output}')
    identity = output[0]
    release = f'badger {version}'
    if identity.startswith(release + '+'):
        commit = identity[len(release) + 1:]
        require(commit != '' and all(character in '0123456789abcdef' for character in commit),
                f'Export version is not a commit: {identity}')
    else:
        require(identity == release, f'Export smoke test failed: {output}')
    require(output[1:] == ['runtime: loaded',
                           'content: the home, pause and options screens build'],
            f'Export smoke test failed: {output}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--output', type=Path, default=Path('dist'))
    arguments = parser.parse_args()
    build = arguments.build.resolve()
    output = arguments.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    metadata = json.loads((build / 'desktop-metadata.json').read_text())
    require(metadata['version'] == (ROOT / 'VERSION').read_text().strip(), 'Build version is stale')
    system = platform.system()
    require(metadata['system'] == system, 'Only native exports are currently supported')
    cache = (build / 'CMakeCache.txt').read_text()
    for line in cache.splitlines():
        if line.startswith('CMAKE_BUILD_TYPE:STRING='):
            require(line.split('=', 1)[1] in ['', 'Release'], 'Export a Release build')
    architecture = {'amd64': 'x86_64', 'x86_64': 'x86_64', 'arm64': 'arm64', 'aarch64': 'arm64'}[platform.machine().lower()]
    operating_system = {'Windows': 'windows', 'Darwin': 'macos', 'Linux': 'linux'}[system]
    name = f"tenacious-badger-{metadata['version']}-{operating_system}-{architecture}"
    with tempfile.TemporaryDirectory(prefix='tb-export-') as staging:
        folder = Path(staging) / name
        folder.mkdir()
        if system == 'Windows':
            for binary in ['badger.exe', 'badger.dll']:
                shutil.copy2(build / 'bin' / binary, folder / binary)
            for document in ['self-signing.cer', 'signing.json']:
                shutil.copy2(build / 'signing' / document, folder / document)
            metadata['signing'] = json.loads((folder / 'signing.json').read_text(encoding='utf-8-sig'))
            metadata['minimum_runtime'] = 'Windows 10 or newer, x86_64; standard C runtime statically linked'
            launch = 'Run badger.exe for the studio, or from a terminal with a command: badger.exe help lists them. Windows binaries are signed with a local self-created certificate; self-signing.cer is the public certificate.'
        elif system == 'Darwin':
            bundle = folder / BUNDLE
            for part in ['MacOS', 'Frameworks', 'Resources']:
                (bundle / 'Contents' / part).mkdir(parents=True)
            shutil.copy2(build / 'generated/Info.plist', bundle / 'Contents/Info.plist')
            shutil.copy2(build / 'bin/badger', bundle / 'Contents/MacOS/badger')
            shutil.copy2(ROOT / 'resources/icons/badger.icns', bundle / 'Contents/Resources/badger.icns')
            for library in sorted((build / 'bin/lib').glob('libbadger*.dylib')):
                destination = bundle / 'Contents/Frameworks' / library.name
                if library.is_symlink():
                    destination.symlink_to(os.readlink(library))
                else:
                    shutil.copy2(library, destination)
            for library in (bundle / 'Contents/Frameworks').glob('*.dylib'):
                if not library.is_symlink():
                    run(['codesign', '--force', '--sign', '-', '--timestamp=none', library])
            run(['codesign', '--force', '--sign', '-', '--timestamp=none', bundle])
            metadata['minimum_runtime'] = 'macOS 13 or newer, Apple silicon'
            metadata['signing'] = 'Ad-hoc signed; not Developer ID signed or notarized'
            launch = 'Open Badger.app for the studio, or run Badger.app/Contents/MacOS/badger from Terminal with a command: badger help lists them. The app is ad-hoc signed, not notarized.'
        else:
            shutil.copy2(build / 'bin/badger', folder / 'badger')
            shutil.copytree(build / 'bin/lib', folder / 'lib', symlinks=True)
            identifier = metadata['identifier']
            for category, extension in [('applications', 'desktop'), ('metainfo', 'metainfo.xml')]:
                destination = folder / 'share' / category
                destination.mkdir(parents=True)
                shutil.copy2(build / 'generated' / f'{identifier}.{extension}', destination)
            for size, extension in [('256x256', 'png'), ('scalable', 'svg')]:
                destination = folder / f'share/icons/hicolor/{size}/apps'
                destination.mkdir(parents=True)
                shutil.copy2(ROOT / 'resources/icons' / f'badger.{extension}', destination / f'{identifier}.{extension}')
            metadata['minimum_runtime'] = f"Linux with {platform.libc_ver()[0]} {platform.libc_ver()[1]} or newer ({architecture})"
            launch = 'Run ./badger for the studio, or with a command from a terminal: ./badger help lists them. Desktop metadata is in share/ for optional desktop integration.'
        metadata['shader_libraries'] = copy_shader_libraries(build, folder, system)
        metadata['shader_library_sha256'] = {
            name: hashlib.sha256((build / 'bin/Shaders' / name).read_bytes()).hexdigest()
            for name in metadata['shader_libraries']}
        metadata['content_sha256'] = copy_content(build, folder, system)
        copy_engine(build, folder, system)
        if system == 'Darwin':
            # The bundle's seal covers its resources: sign it again with them.
            run(['codesign', '--force', '--sign', '-', '--timestamp=none', folder / BUNDLE])
        for document in ['LICENSE', 'NOTICE']:
            shutil.copy2(ROOT / document, folder / document)
        copy_font_licenses(folder)
        copy_mruby_license(folder)
        (folder / 'README.txt').write_text(f"Tenacious Badger — under construction\n\n{launch}\n\nbadger is the Tenacious Badger studio and toolchain. With no command it opens the studio, a home screen of the engine's demos: choose one to play it, and Escape or Start pauses it. From a terminal it makes, runs, tests, documents and formats projects: badger new, run, test, doc and format. The renderer's compiled shaders are in Shaders/, and the studio's screens, demos' files and cards in Demo/, and the compiled engine that a project in C is built with in Engine/ (Contents/Resources in the macOS bundle). A project in C needs a C compiler and CMake: badger new makes one. Run badger selftest to check that it is whole.\nPublisher: {metadata['publisher']}\nLicense: Apache-2.0\n", encoding='utf-8')
        (folder / 'BUILD-INFO.json').write_text(json.dumps(metadata, indent=2) + '\n')
        metadata_check(folder, metadata, system)
        if system == 'Linux':
            archive = output / f'{name}.tar.gz'
            with tarfile.open(archive, 'w:gz') as stream:
                stream.add(folder, arcname=name)
        else:
            archive = output / f'{name}.zip'
            if system == 'Darwin':
                run(['ditto', '-c', '-k', '--keepParent', folder, archive])
            else:
                with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as stream:
                    for path in sorted(folder.rglob('*')):
                        if path.is_file():
                            stream.write(path, path.relative_to(folder.parent))
        with tempfile.TemporaryDirectory(prefix='tb-extract-') as extracted:
            if system == 'Darwin':
                run(['ditto', '-x', '-k', archive, extracted])
            elif system == 'Linux':
                with tarfile.open(archive) as stream:
                    stream.extractall(extracted, filter='data')
            else:
                with zipfile.ZipFile(archive) as stream:
                    stream.extractall(extracted)
            metadata_check(Path(extracted) / name, metadata, system)
            check_projects(badger_of(Path(extracted) / name, system), 'Release')
    with archive.open('rb') as stream:
        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
    archive.with_name(archive.name + '.sha256').write_text(f'{digest}  {archive.name}\n')
    print(f'Validated native export: {archive.name}\nSHA-256: {digest}')


if __name__ == '__main__':
    main()
