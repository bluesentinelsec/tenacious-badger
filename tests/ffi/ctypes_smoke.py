"""Call the installed shared library from Python without headers or a C wrapper.

    python tests/ffi/ctypes_smoke.py --prefix stage/sdk

A Python program has no headers: what it knows of the library it loaded is
what the library says of itself. Each check here does one meaningful thing
in a module, with nothing but `ctypes`.
"""
import argparse
import ctypes
from pathlib import Path
import platform
import re


def library_path(prefix):
    """Where an installed SDK keeps the shared library."""
    relative = {'Windows': 'bin/badger.dll', 'Darwin': 'lib/libbadger.dylib',
                'Linux': 'lib/libbadger.so'}[platform.system()]
    return (Path(prefix) / relative).resolve(strict=True)


def check_version(library, prefix):
    """The library says its version and its ABI, and refuses a program of another."""
    library.tb_runtime_version_string.argtypes = []
    library.tb_runtime_version_string.restype = ctypes.c_char_p
    library.tb_runtime_version_release.argtypes = []
    library.tb_runtime_version_release.restype = ctypes.c_char_p
    for name in ('tb_runtime_version_major', 'tb_runtime_version_minor',
                 'tb_runtime_version_patch', 'tb_runtime_abi'):
        getattr(library, name).argtypes = []
        getattr(library, name).restype = ctypes.c_uint32
    release = library.tb_runtime_version_release().decode('utf-8')
    numbers = (library.tb_runtime_version_major(), library.tb_runtime_version_minor(),
               library.tb_runtime_version_patch())
    if release != '.'.join(str(number) for number in numbers):
        raise RuntimeError(f'The library says release {release} and numbers {numbers}')
    if not library.tb_runtime_version_string().decode('utf-8').startswith(release):
        raise RuntimeError('The library\'s version does not begin with its release')
    # The headers installed beside the library are the ones it was built with.
    header = (Path(prefix) / 'include/badger/version.h').read_text(encoding='utf-8')
    installed = re.search(r'#define TB_VERSION_RELEASE "([^"]+)"', header).group(1)
    if installed != release:
        raise RuntimeError(f'The library is {release} and its installed headers are {installed}')

    class Version(ctypes.Structure):
        _fields_ = [('major', ctypes.c_uint32), ('minor', ctypes.c_uint32),
                    ('patch', ctypes.c_uint32), ('abi', ctypes.c_uint32)]

    library.tb_runtime_version_get.argtypes = [ctypes.POINTER(Version)]
    library.tb_runtime_version_get.restype = None
    library.tb_runtime_check.argtypes = [ctypes.POINTER(Version), ctypes.c_char_p, ctypes.c_size_t]
    library.tb_runtime_check.restype = ctypes.c_int
    loaded = Version()
    library.tb_runtime_version_get(ctypes.byref(loaded))
    if (loaded.major, loaded.minor, loaded.patch) != numbers or loaded.abi != library.tb_runtime_abi():
        raise RuntimeError('The library\'s version in one call is not its version in four')
    why = ctypes.create_string_buffer(384)
    if library.tb_runtime_check(ctypes.byref(loaded), why, len(why)) != 0 or why.value:
        raise RuntimeError('The library refused a program built for its own version')
    other = Version(loaded.major, loaded.minor, loaded.patch, loaded.abi + 1)
    if library.tb_runtime_check(ctypes.byref(other), why, len(why)) == 0:
        raise RuntimeError('The library accepted a program built for another ABI')
    if b'build the program again' not in why.value:
        raise RuntimeError('The library refused a program without saying what to do')
    return release


def check_sums(library):
    """Checked arithmetic: a sum, and an overflow refused with the output left alone."""
    library.tb_sum_i32.argtypes = [ctypes.c_int32, ctypes.c_int32, ctypes.POINTER(ctypes.c_int32)]
    library.tb_sum_i32.restype = ctypes.c_bool
    for left, right, expected in [(2, 3, 5), (-2, -3, -5), (2147483647, 0, 2147483647),
                                  (-2147483648, 2147483647, -1)]:
        output = ctypes.c_int32(0)
        if not library.tb_sum_i32(left, right, ctypes.byref(output)) or output.value != expected:
            raise RuntimeError('External C ABI sum invocation failed')
    for left, right in [(2147483647, 1), (-2147483648, -1)]:
        output = ctypes.c_int32(123)
        if library.tb_sum_i32(left, right, ctypes.byref(output)) or output.value != 123:
            raise RuntimeError('External C ABI overflow contract failed')
    size_max = ctypes.c_size_t(-1).value
    for name, left, right, expected in [('tb_size_add', size_max - 1, 1, size_max),
                                        ('tb_size_add', size_max, 1, None),
                                        ('tb_size_multiply', size_max // 3, 3, size_max),
                                        ('tb_size_multiply', size_max // 2 + 1, 2, None)]:
        function = getattr(library, name)
        function.argtypes = [ctypes.c_size_t, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
        function.restype = ctypes.c_bool
        output = ctypes.c_size_t(123)
        succeeded = function(left, right, ctypes.byref(output))
        if succeeded != (expected is not None) or output.value != (expected or 123):
            raise RuntimeError(f'External {name} overflow contract failed')


def check_memory(library):
    """Allocation is counted, zero-filled, and an arena recycles what it gave."""
    library.tb_assert_library_enabled.argtypes = []
    library.tb_assert_library_enabled.restype = ctypes.c_bool
    if library.tb_assert_library_enabled() not in (True, False):
        raise RuntimeError('External assertion-setting query failed')
    library.tb_memory_allocation_count.argtypes = []
    library.tb_memory_allocation_count.restype = ctypes.c_size_t
    library.tb_calloc.argtypes = [ctypes.c_size_t, ctypes.c_size_t]
    library.tb_calloc.restype = ctypes.c_void_p
    library.tb_free.argtypes = [ctypes.c_void_p]
    library.tb_free.restype = None
    blocks_before = library.tb_memory_allocation_count()
    block = library.tb_calloc(16, 4)
    if not block or ctypes.string_at(block, 64) != bytes(64):
        raise RuntimeError('External allocation did not return zero-filled memory')
    if library.tb_memory_allocation_count() != blocks_before + 1:
        raise RuntimeError('External allocation was not counted')
    library.tb_free(block)
    if library.tb_memory_allocation_count() != blocks_before:
        raise RuntimeError('External free was not counted')
    library.tb_arena_create.argtypes = [ctypes.c_size_t]
    library.tb_arena_create.restype = ctypes.c_void_p
    library.tb_arena_calloc.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_size_t,
                                        ctypes.c_size_t]
    library.tb_arena_calloc.restype = ctypes.c_void_p
    library.tb_arena_reset.argtypes = [ctypes.c_void_p]
    library.tb_arena_reset.restype = None
    library.tb_arena_destroy.argtypes = [ctypes.c_void_p]
    library.tb_arena_destroy.restype = None
    arena = library.tb_arena_create(4096)
    first = library.tb_arena_calloc(arena, 16, 4, 64)
    if not first or first % 64 != 0 or ctypes.string_at(first, 64) != bytes(64):
        raise RuntimeError('External arena allocation was not aligned and zero-filled')
    library.tb_arena_reset(arena)
    if library.tb_arena_calloc(arena, 16, 4, 64) != first:
        raise RuntimeError('External arena reset did not recycle its memory')
    library.tb_arena_destroy(arena)
    if library.tb_memory_allocation_count() != blocks_before:
        raise RuntimeError('External arena destruction did not release its memory')


def check_platform(library):
    """The platform layer: a clock that does not go back, and a thread with an identifier."""
    library.tb_platform_clock_nanoseconds.argtypes = []
    library.tb_platform_clock_nanoseconds.restype = ctypes.c_uint64
    first = library.tb_platform_clock_nanoseconds()
    if library.tb_platform_clock_nanoseconds() < first:
        raise RuntimeError('External platform clock invocation failed')
    library.tb_thread_current_id.argtypes = []
    library.tb_thread_current_id.restype = ctypes.c_uint64
    if library.tb_thread_current_id() == 0:
        raise RuntimeError('External thread identifier invocation failed')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--prefix', type=Path, required=True)
    arguments = parser.parse_args()
    path = library_path(arguments.prefix)
    library = ctypes.CDLL(str(path))
    release = check_version(library, arguments.prefix)
    check_sums(library)
    check_memory(library)
    check_platform(library)
    print(f'Python ctypes successfully invoked the installed C ABI: {path.name} {release}')


if __name__ == '__main__':
    main()
