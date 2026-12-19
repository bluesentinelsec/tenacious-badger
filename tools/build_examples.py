"""Build and test every example alone, against an installed SDK.

    python tools/build_examples.py --prefix stage/sdk --configuration Debug
    python tools/build_examples.py --prefix stage/sdk --configuration Debug --only hello

An example is a program that consumes the library as an outside project does
(docs/examples.md). The build proves it of each one: the examples are copied
out of the checkout, so that nothing of the library's tree is beside them,
and each is configured, built and tested against the installed headers and
libraries alone, linked with the static library and with the shared one.
"""
import argparse
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXAMPLES = ROOT / 'examples'


def example_names():
    """The examples: each directory of examples/ that has a CMakeLists.txt."""
    return sorted(path.parent.name for path in EXAMPLES.glob('*/CMakeLists.txt'))


def build_example(name, source, build, prefix, configuration, signing_module):
    command = ['cmake', '-S', str(source / name), '-B', str(build / name),
               f'-DCMAKE_PREFIX_PATH={prefix}']
    if platform.system() == 'Windows':
        command += ['-G', 'Visual Studio 18 2026', '-A', 'x64',
                    f'-DTB_CONSUMER_SIGNING_MODULE={signing_module}']
    else:
        command += [f'-DCMAKE_BUILD_TYPE={configuration}']
    subprocess.run(command, check=True)
    subprocess.run(['cmake', '--build', str(build / name), '--config', configuration,
                    '--parallel'], check=True)
    subprocess.run(['ctest', '--test-dir', str(build / name), '-C', configuration,
                    '--output-on-failure', '--no-tests=error'], check=True)


def build_examples(prefix, configuration, only):
    prefix = Path(prefix).resolve()
    names = example_names()
    if only:
        unknown = sorted(set(only) - set(names))
        if unknown:
            raise SystemExit(f'no such example: {", ".join(unknown)}')
        names = [name for name in names if name in only]
    if not names:
        raise SystemExit('examples/ holds no example')
    scratch = None
    if platform.system() == 'Windows':
        # MSBuild warns about incremental builds under the system temp folder.
        # Keep this isolated, disposable build outside both it and the checkout.
        scratch = Path.home() / '.cache/tenacious-badger/example-checks'
        scratch.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='tb-examples-', dir=scratch) as temporary:
        root = Path(temporary)
        source = root / 'examples'
        shutil.copytree(EXAMPLES, source)
        signing_module = None
        if platform.system() == 'Windows':
            # Development signing policy, copied apart from the examples: it
            # contributes no engine source and no header.
            policy = root / 'policy'
            (policy / 'cmake').mkdir(parents=True)
            (policy / 'scripts/windows').mkdir(parents=True)
            shutil.copy2(ROOT / 'cmake/WindowsSigning.cmake', policy / 'cmake')
            shutil.copy2(ROOT / 'scripts/windows/Sign-Binary.ps1', policy / 'scripts/windows')
            signing_module = policy / 'cmake/WindowsSigning.cmake'
        for name in names:
            print(f'== example: {name}', flush=True)
            build_example(name, source, root / 'build', prefix, configuration, signing_module)
    print(f'Built and tested {len(names)} example(s) alone against {prefix}.')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--prefix', type=Path, required=True,
                        help='where the SDK was installed')
    parser.add_argument('--configuration', choices=['Debug', 'Release'], required=True)
    parser.add_argument('--only', action='append', default=[],
                        help='an example to build; may be given more than once')
    args = parser.parse_args()
    build_examples(args.prefix, args.configuration, args.only)


if __name__ == '__main__':
    sys.exit(main())
