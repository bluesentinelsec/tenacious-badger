"""Call the installed shared library from Python without headers or a C wrapper.

    python tests/ffi/ctypes_smoke.py --prefix stage/sdk
    python tests/ffi/ctypes_smoke.py --library build/bin/libbadger.so \\
        --include include --include build/generated

The first is an installed SDK. The second is a build tree, where the
library and its headers are not yet laid out as an SDK: the suite runs it.

A Python program has no headers: what it knows of the library it loaded is
what the library says of itself. Each check here does one meaningful thing
in a module, with nothing but `ctypes`: the library's version, checked
arithmetic, memory, the platform, strings, files, JSON, the job system, and
a piece of music rendered to WAV files, which Python reads for itself.
Then every function the public headers declare is looked up in the library
by its name, and compared with the list kept in docs/api-symbols.txt
(tests/ffi/api_symbols.py).
"""
import argparse
import ctypes
from pathlib import Path
import platform
import re
import struct
import sys
import tempfile
import threading
import time
import wave

sys.path.insert(0, str(Path(__file__).resolve().parent))
import api_symbols  # noqa: E402  (beside this file)

SIZE_MAX = ctypes.c_size_t(-1).value


class PathView(ctypes.Structure):
    """tb_path_view: a path's bytes and their number, passed by value."""
    _fields_ = [('data', ctypes.c_char_p), ('length', ctypes.c_size_t)]


def path_view(path):
    encoded = str(path).encode('utf-8')
    return PathView(encoded, len(encoded))


def library_path(prefix):
    """Where an installed SDK keeps the shared library."""
    relative = {'Windows': 'bin/badger.dll', 'Darwin': 'lib/libbadger.dylib',
                'Linux': 'lib/libbadger.so'}[platform.system()]
    return (Path(prefix) / relative).resolve(strict=True)


def check_version(library, includes):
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
    # The headers beside the library are the ones it was built with.
    header = next(Path(include) / 'badger/version.h' for include in includes
                  if (Path(include) / 'badger/version.h').is_file()).read_text(encoding='utf-8')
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


def check_strings(library):
    """Strings are UTF-8, measured in bytes, searched, and checked."""
    text = 'badger: h\u00e9llo'.encode('utf-8')
    library.tb_str_length.argtypes = [ctypes.c_char_p]
    library.tb_str_length.restype = ctypes.c_size_t
    if library.tb_str_length(text) != len(text):
        raise RuntimeError('External string length is not its bytes')
    library.tb_str_find.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_size_t,
                                    ctypes.c_char_p]
    library.tb_str_find.restype = ctypes.c_size_t
    if library.tb_str_find(text, 0, SIZE_MAX, 'h\u00e9'.encode('utf-8')) != 8:
        raise RuntimeError('External string search did not find its pattern')
    if library.tb_str_find(text, 0, SIZE_MAX, b'fox') != SIZE_MAX:
        raise RuntimeError('External string search found what is not there')
    library.tb_utf8_validate.argtypes = [ctypes.c_char_p, ctypes.c_size_t,
                                         ctypes.POINTER(ctypes.c_size_t)]
    library.tb_utf8_validate.restype = ctypes.c_bool
    error = ctypes.c_size_t(0)
    if not library.tb_utf8_validate(text, len(text), ctypes.byref(error)) or \
            error.value != len(text):
        raise RuntimeError('External UTF-8 validation refused well-formed text')
    broken = b'ok \xc3'
    if library.tb_utf8_validate(broken, len(broken), ctypes.byref(error)) or error.value != 3:
        raise RuntimeError('External UTF-8 validation did not say where the text is ill-formed')


def check_files(library):
    """A file is written, read back, and removed; a file that is not there
    is refused with a result that has a name."""

    class Allocator(ctypes.Structure):
        _fields_ = [('function', ctypes.c_void_p), ('context', ctypes.c_void_p)]

    class Buffer(ctypes.Structure):
        _fields_ = [('data', ctypes.c_void_p), ('length', ctypes.c_size_t),
                    ('capacity', ctypes.c_size_t), ('allocator', Allocator)]

    library.tb_fs_write_file.argtypes = [PathView, ctypes.c_char_p, ctypes.c_size_t]
    library.tb_fs_write_file.restype = ctypes.c_int
    library.tb_fs_read_file.argtypes = [PathView, ctypes.c_void_p, ctypes.c_size_t,
                                        ctypes.POINTER(Buffer)]
    library.tb_fs_read_file.restype = ctypes.c_int
    library.tb_fs_buffer_free.argtypes = [ctypes.POINTER(Buffer)]
    library.tb_fs_buffer_free.restype = None
    library.tb_fs_remove.argtypes = [PathView]
    library.tb_fs_remove.restype = ctypes.c_int
    library.tb_fs_result_name.argtypes = [ctypes.c_int]
    library.tb_fs_result_name.restype = ctypes.c_char_p
    content = 'written through ctypes: \u00fc\n'.encode('utf-8') * 3
    with tempfile.TemporaryDirectory(prefix='tb-ffi-') as directory:
        # A name outside ASCII: paths are UTF-8 on every platform.
        path = Path(directory) / 'n\u00f6te.txt'
        if library.tb_fs_write_file(path_view(path), content, len(content)) != 0:
            raise RuntimeError('External file write failed')
        if path.read_bytes() != content:
            raise RuntimeError('External file write did not write what it was given')
        buffer = Buffer()
        if library.tb_fs_read_file(path_view(path), None, 4096, ctypes.byref(buffer)) != 0:
            raise RuntimeError('External file read failed')
        if ctypes.string_at(buffer.data, buffer.length) != content:
            raise RuntimeError('External file read did not read what was written')
        library.tb_fs_buffer_free(ctypes.byref(buffer))
        if buffer.data is not None or buffer.length != 0:
            raise RuntimeError('External file buffer was not zeroed when freed')
        if library.tb_fs_remove(path_view(path)) != 0 or path.exists():
            raise RuntimeError('External file removal failed')
        missing = library.tb_fs_read_file(path_view(path), None, 4096, ctypes.byref(buffer))
        if library.tb_fs_result_name(missing) != b'not found':
            raise RuntimeError('External read of a file that is not there was not refused by name')


def check_json(library):
    """JSON is parsed into a document in an arena, and its values are read;
    text that is not JSON is refused with where and why."""

    class Error(ctypes.Structure):
        _fields_ = [('result', ctypes.c_int), ('offset', ctypes.c_size_t),
                    ('line', ctypes.c_size_t), ('column', ctypes.c_size_t),
                    ('reason', ctypes.c_char_p)]

    library.tb_arena_create.argtypes = [ctypes.c_size_t]
    library.tb_arena_create.restype = ctypes.c_void_p
    library.tb_arena_destroy.argtypes = [ctypes.c_void_p]
    library.tb_arena_destroy.restype = None
    library.tb_json_parse.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_void_p,
                                      ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p),
                                      ctypes.POINTER(Error)]
    library.tb_json_parse.restype = ctypes.c_int
    library.tb_json_find.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
    library.tb_json_find.restype = ctypes.c_void_p
    library.tb_json_at.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
    library.tb_json_at.restype = ctypes.c_void_p
    library.tb_json_count.argtypes = [ctypes.c_void_p]
    library.tb_json_count.restype = ctypes.c_size_t
    library.tb_json_as_int64.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    library.tb_json_as_int64.restype = ctypes.c_bool
    library.tb_json_as_text.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_size_t)]
    library.tb_json_as_text.restype = ctypes.c_void_p
    arena = library.tb_arena_create(4096)
    text = b'{"name": "badger", "legs": 4, "tags": ["tenacious", "nocturnal"]}'
    root = ctypes.c_void_p()
    error = Error()
    if library.tb_json_parse(text, len(text), None, arena, ctypes.byref(root),
                             ctypes.byref(error)) != 0 or not root.value:
        raise RuntimeError('External JSON parse refused a document')
    legs = ctypes.c_int64(0)
    if not library.tb_json_as_int64(library.tb_json_find(root, b'legs', 4), ctypes.byref(legs)) \
            or legs.value != 4:
        raise RuntimeError('External JSON number was not read')
    length = ctypes.c_size_t(0)
    name = library.tb_json_as_text(library.tb_json_find(root, b'name', 4), ctypes.byref(length))
    if ctypes.string_at(name, length.value) != b'badger':
        raise RuntimeError('External JSON string was not read')
    tags = library.tb_json_find(root, b'tags', 4)
    second = library.tb_json_as_text(library.tb_json_at(tags, 1), ctypes.byref(length))
    if library.tb_json_count(tags) != 2 or ctypes.string_at(second, length.value) != b'nocturnal':
        raise RuntimeError('External JSON array was not read')
    if library.tb_json_find(root, b'wings', 5):
        raise RuntimeError('External JSON lookup found a member that is not there')
    broken = b'{"name": \n  badger}'
    if library.tb_json_parse(broken, len(broken), None, arena, ctypes.byref(root),
                             ctypes.byref(error)) == 0:
        raise RuntimeError('External JSON parse accepted text that is not JSON')
    if root.value or error.line != 2 or error.column != 3 or not error.reason:
        raise RuntimeError('External JSON parse did not say where and why it failed')
    library.tb_arena_destroy(arena)


def check_jobs(library):
    """The job system runs a caller's functions on its worker threads: here
    Python's own, each called once."""

    class Job(ctypes.Structure):
        _fields_ = [('slot', ctypes.c_uint32), ('generation', ctypes.c_uint32)]

    function_type = ctypes.CFUNCTYPE(None, ctypes.c_void_p)
    library.tb_jobs_create.argtypes = [ctypes.c_void_p]
    library.tb_jobs_create.restype = ctypes.c_void_p
    library.tb_jobs_destroy.argtypes = [ctypes.c_void_p]
    library.tb_jobs_destroy.restype = None
    library.tb_jobs_worker_count.argtypes = [ctypes.c_void_p]
    library.tb_jobs_worker_count.restype = ctypes.c_size_t
    library.tb_jobs_run.argtypes = [ctypes.c_void_p, function_type, ctypes.c_void_p]
    library.tb_jobs_run.restype = Job
    library.tb_jobs_wait.argtypes = [ctypes.c_void_p, Job]
    library.tb_jobs_wait.restype = None
    library.tb_jobs_wait_all.argtypes = [ctypes.c_void_p]
    library.tb_jobs_wait_all.restype = None
    library.tb_jobs_is_finished.argtypes = [ctypes.c_void_p, Job]
    library.tb_jobs_is_finished.restype = ctypes.c_bool
    lock = threading.Lock()
    seen = []

    def record(argument):
        with lock:
            seen.append(argument)

    # Kept until the jobs are done: the library calls it from its threads.
    callback = function_type(record)
    jobs = library.tb_jobs_create(None)
    if library.tb_jobs_worker_count(jobs) < 1:
        raise RuntimeError('External job system has no worker')
    first = library.tb_jobs_run(jobs, callback, 1000)
    library.tb_jobs_wait(jobs, first)
    if seen != [1000] or not library.tb_jobs_is_finished(jobs, first):
        raise RuntimeError('External job did not run before its wait returned')
    for number in range(1, 65):
        library.tb_jobs_run(jobs, callback, number)
    library.tb_jobs_wait_all(jobs)
    library.tb_jobs_destroy(jobs)
    if sorted(seen[1:]) != list(range(1, 65)):
        raise RuntimeError('External jobs did not each run once')


def wav_chunks(content):
    """The chunks of a WAV file, by a reader that shares nothing with the library's."""
    riff, size, form = struct.unpack_from('<4sI4s', content)
    if riff != b'RIFF' or form != b'WAVE' or size != len(content) - 8:
        raise RuntimeError('An exported file is not a RIFF file of its own size')
    chunks = {}
    at = 12
    while at < len(content):
        name, size = struct.unpack_from('<4sI', content, at)
        chunks[name] = content[at + 8:at + 8 + size]
        if len(chunks[name]) != size:
            raise RuntimeError(f'The chunk {name} of an exported file runs past its end')
        at += 8 + size + size % 2
    return chunks


def check_wav(path, sample_size, is_float, seconds):
    """An exported file is stereo at 48 kHz in the format it was asked for, as long as the piece,
    and not silent. Returns its samples, from -1 to 1."""
    chunks = wav_chunks(path.read_bytes())
    tag, channels, rate, per_second, frame_size, bits = struct.unpack_from('<HHIIHH',
                                                                           chunks[b'fmt '])
    if tag == 0xFFFE:
        tag = struct.unpack_from('<H', chunks[b'fmt '], 24)[0]
    expected = (3 if is_float else 1, 2, 48000, 48000 * 2 * sample_size, 2 * sample_size,
                8 * sample_size)
    if (tag, channels, rate, per_second, frame_size, bits) != expected:
        raise RuntimeError(f'{path.name} has another format than it was asked for')
    data = chunks[b'data']
    if len(data) != seconds * 48000 * frame_size:
        raise RuntimeError(f'{path.name} is not as long as its piece')
    if is_float:
        samples = struct.unpack(f'<{len(data) // 4}f', data)
    else:
        samples = [int.from_bytes(data[at:at + sample_size], 'little', signed=True)
                   / (1 << (8 * sample_size - 1)) for at in range(0, len(data), sample_size)]
    if not 0.01 < max(samples) <= 1.0:
        raise RuntimeError(f'{path.name} is silent, or too loud')
    return samples


def check_music(library):
    """A piece is written, given to an instrument and rendered, with no audio device, to files that
    a reader of Python's own takes: in 16 and 24 bits and in floats, which hold the same sound."""

    class Fraction(ctypes.Structure):
        _fields_ = [('numerator', ctypes.c_int64), ('denominator', ctypes.c_int64)]

    class Note(ctypes.Structure):
        _fields_ = [('at', Fraction), ('length', Fraction), ('note', ctypes.c_float),
                    ('velocity', ctypes.c_float), ('articulation', ctypes.c_int)]

    class Options(ctypes.Structure):
        _fields_ = [('format', ctypes.c_int), ('channels', ctypes.c_uint32),
                    ('most_tail', ctypes.c_double), ('with_stems', ctypes.c_bool),
                    ('no_dither', ctypes.c_bool), ('cancel', ctypes.c_void_p),
                    ('on_progress', ctypes.c_void_p), ('user', ctypes.c_void_p)]

    pointer = ctypes.c_void_p
    for name, result, arguments in (
            ('tb_sequence_create', pointer, [pointer]),
            ('tb_sequence_destroy', None, [pointer]),
            ('tb_sequence_add_track', ctypes.c_int, [pointer, ctypes.c_char_p, pointer]),
            ('tb_sequence_add_note', ctypes.c_int,
             [pointer, ctypes.c_size_t, ctypes.POINTER(Note)]),
            ('tb_band_create', ctypes.c_int, [pointer, ctypes.POINTER(pointer)]),
            ('tb_band_destroy', None, [pointer]),
            ('tb_band_add', ctypes.c_int,
             [pointer, ctypes.c_char_p, ctypes.c_char_p, pointer]),
            ('tb_band_export', ctypes.c_int,
             [pointer, pointer, ctypes.c_char_p, ctypes.POINTER(Options), pointer])):
        getattr(library, name).restype = result
        getattr(library, name).argtypes = arguments
    seconds = 4
    piece = library.tb_sequence_create(None)
    if library.tb_sequence_add_track(piece, b'tune', None) != 0:
        raise RuntimeError('External track failed')
    for beat in range(2 * seconds):
        note = Note(Fraction(beat, 1), Fraction(1, 1), 60.0 + beat, 0.8, 0)
        if library.tb_sequence_add_note(piece, 0, ctypes.byref(note)) != 0:
            raise RuntimeError('External note failed')
    sounds = []
    with tempfile.TemporaryDirectory(prefix='tb-ffi-') as directory:
        # The numbers of tb_sound_format: S16, S24 and F32.
        for number, sample_size, is_float in ((1, 2, False), (2, 3, False), (4, 4, True)):
            path = Path(directory) / f'tune{number}.wav'
            band = pointer()
            options = Options(number, 2, -1.0, False, True, None, None, None)
            if library.tb_band_create(None, ctypes.byref(band)) != 0:
                raise RuntimeError('External band failed')
            if library.tb_band_add(band, b'lead', b'snes-flute', None) != 0:
                raise RuntimeError('External instrument failed')
            began = time.monotonic()
            if library.tb_band_export(band, piece, str(path).encode('utf-8'),
                                      ctypes.byref(options), None) != 0:
                raise RuntimeError('External export failed')
            if time.monotonic() - began >= seconds:
                raise RuntimeError('A piece took as long to export as it takes to play')
            library.tb_band_destroy(band)
            sounds.append(check_wav(path, sample_size, is_float, seconds))
            if number == 1:
                with wave.open(str(path), 'rb') as opened:
                    if opened.getnframes() != seconds * 48000:
                        raise RuntimeError('Python reads another length than was written')
    library.tb_sequence_destroy(piece)
    for sound, step in zip(sounds, (1 / 32768, 1 / 8388608)):
        if any(abs(left - right) > step for left, right in zip(sound, sounds[2])):
            raise RuntimeError('The same piece in another format is another sound')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--prefix', type=Path, help='an installed SDK')
    parser.add_argument('--library', type=Path,
                        help='the shared library, in place of the SDK\'s')
    parser.add_argument('--include', type=Path, action='append', default=[],
                        help='a directory that holds badger/*.h, in place of the SDK\'s; may '
                             'be given more than once')
    arguments = parser.parse_args()
    if arguments.prefix is None and (arguments.library is None or not arguments.include):
        parser.error('--prefix, or --library and --include, are required')
    path = (arguments.library.resolve(strict=True) if arguments.library
            else library_path(arguments.prefix))
    includes = arguments.include or [arguments.prefix / 'include']
    library = ctypes.CDLL(str(path))
    release = check_version(library, includes)
    check_sums(library)
    check_memory(library)
    check_platform(library)
    check_strings(library)
    check_files(library)
    check_json(library)
    check_jobs(library)
    check_music(library)
    print(f'Python ctypes successfully invoked the installed C ABI: {path.name} {release}')
    # Every function the headers declare, by name.
    api_symbols.check(includes, library)


if __name__ == '__main__':
    main()
