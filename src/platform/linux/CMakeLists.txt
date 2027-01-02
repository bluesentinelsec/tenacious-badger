# A program that links the shared library compiles this too, for its own calls.
set(TB_MATH_VERSIONS_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/math_versions.c"
    CACHE INTERNAL "The math functions, bound to versions that every glibc has")
set_source_files_properties("${TB_MATH_VERSIONS_SOURCE}" TARGET_DIRECTORY badger badger_static
    PROPERTIES COMPILE_OPTIONS "-fno-lto;-fno-builtin")
target_sources(badger PRIVATE "${TB_MATH_VERSIONS_SOURCE}")
target_sources(badger_static PRIVATE "${TB_MATH_VERSIONS_SOURCE}")
set(TB_PLATFORM_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/virtual_memory.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/virtual_memory.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/fs.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/file_lock.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/fs.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/fs_location.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/abort.c"
    # Catching crashes and writing to stderr are the same on Linux and macOS,
    # except where a signal's context says which instruction raised it.
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/crash.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/crash_context.c"
    # The environment is the C library's on Linux and macOS.
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/environment.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/error_stream.c"
    # Loading a library is the same on Linux and macOS, except where the
    # system's own libraries are.
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/library.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/library_system.c"
    # The arguments are main's own on Linux and macOS.
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/process.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/process_run.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/process_spawn.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/process_outcome.c"
    # Being asked to stop: the shared front, then signals behind it, the
    # same on Linux and macOS.
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/shutdown.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/shutdown.c"
    # A loaded library's record, the checks of its name, and its messages.
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/library.c"
    # Capturing a stack and naming an address are the same on Linux and macOS.
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/stack.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/atomic.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/condition.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/processors.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/random.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/system.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/system_info.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/system_proc.c"
    # The names and units of badger/system.h that need nothing from a system.
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/system_text.c"
    # Naming a thread and giving it a priority are not part of POSIX.
    "${CMAKE_CURRENT_SOURCE_DIR}/thread_native.c"
    # Shared by every adapter that names threads.
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/name.c"
    # The line that says what a crash was, without the C library.
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/crash_text.c"
    # A semaphore is built from the adapter's mutex and condition variable.
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/semaphore.c"
    # Waiting for a moment is built from the adapter's sleep and clock.
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/wait.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/time.c"
    # POSIX threads are the same on Linux and macOS, except where a condition
    # variable waits for a limited time: that part is condition.c.
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/thread.c"
    CACHE INTERNAL "Selected platform adapter sources")
target_sources(badger PRIVATE ${TB_PLATFORM_SOURCES})
target_sources(badger_static PRIVATE ${TB_PLATFORM_SOURCES})

# Windows and displays: the shared front, then Wayland and X11 behind it, each
# loaded at run time. Windowing is built on the foundation modules, which the
# adapter beneath them is not, so it is not part of the adapter's own sources
# and tests.
set(TB_WINDOW_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/window.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/window_size.c"
    # The clipboard: the shared front; what Wayland's and X11's share, in
    # standard C; and each behind it.
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/window_clipboard.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/clipboard_transfer.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/window.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/window_wayland.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/window_wayland_clipboard.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/window_x11.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/window_x11_clipboard.c"
    CACHE INTERNAL "Selected windowing sources")
target_sources(badger PRIVATE ${TB_WINDOW_SOURCES})
target_sources(badger_static PRIVATE ${TB_WINDOW_SOURCES})

# Gamepads: the shared front, then evdev behind it: the devices of
# /dev/input, watched with inotify. What a device's codes mean is standard
# C, in gamepad_evdev.c, and so are the mappings that say it for the
# devices SDL's database names, of which Linux's are built in. They are
# built on the foundation modules, as windowing is.
include("${PROJECT_SOURCE_DIR}/cmake/EmbedGamepadDatabase.cmake")
tb_embed_gamepad_database(TB_GAMEPAD_DATABASE_SOURCE "Linux")
set(TB_GAMEPAD_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/gamepad.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/gamepad_mapping.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/gamepad.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/gamepad_evdev.c"
    "${TB_GAMEPAD_DATABASE_SOURCE}"
    CACHE INTERNAL "Selected gamepad sources")
target_sources(badger PRIVATE ${TB_GAMEPAD_SOURCES})
target_sources(badger_static PRIVATE ${TB_GAMEPAD_SOURCES})

# Audio devices: the shared front, then PipeWire, or ALSA where no PipeWire
# daemon runs, behind it, each loaded at run time. What a PipeWire format
# is, as bytes, is standard C, in audio_pipewire_pod.c. They are built on the
# foundation modules, as windowing is.
set(TB_AUDIO_DEVICE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/audio_device.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/audio_device.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/audio_alsa.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/audio_pipewire.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/audio_pipewire_pod.c"
    CACHE INTERNAL "Selected audio device sources")
target_sources(badger PRIVATE ${TB_AUDIO_DEVICE_SOURCES})
target_sources(badger_static PRIVATE ${TB_AUDIO_DEVICE_SOURCES})

# MIDI ports: ALSA's sequencer, through libasound loaded at run time, behind the front in src/midi.
# They are built on the foundation modules, as windowing is.
set(TB_MIDI_PORT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/midi.c"
    CACHE INTERNAL "Selected MIDI port sources")
target_sources(badger PRIVATE ${TB_MIDI_PORT_SOURCES})
target_sources(badger_static PRIVATE ${TB_MIDI_PORT_SOURCES})

# The shader compilers, DXC and D3DCompiler, which are unavailable here:
# DXIL runs only on D3D12, and DXBC only on D3D11. They are built on the
# foundation modules, as windowing is.
set(TB_DXC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/../posix/dxc.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../posix/d3dcompiler.c"
    CACHE INTERNAL "Selected shader compiler sources")
target_sources(badger PRIVATE ${TB_DXC_SOURCES})
target_sources(badger_static PRIVATE ${TB_DXC_SOURCES})

# The terminal driver: termios, TIOCGWINSZ and SIGWINCH, the same on Linux
# and macOS. The front it serves is src/terminal, built on the foundation
# modules, as windowing is.
set(TB_TERMINAL_DRIVER_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/../posix/terminal.c"
    CACHE INTERNAL "Selected terminal driver sources")
target_sources(badger PRIVATE ${TB_TERMINAL_DRIVER_SOURCES})
target_sources(badger_static PRIVATE ${TB_TERMINAL_DRIVER_SOURCES})

# Directory watching: the shared front, then inotify behind it, with a
# watch for each directory of a tree. It is built on the foundation modules, as
# windowing is.
set(TB_WATCH_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/watch.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/watch.c"
    CACHE INTERNAL "Selected directory watching sources")
target_sources(badger PRIVATE ${TB_WATCH_SOURCES})
target_sources(badger_static PRIVATE ${TB_WATCH_SOURCES})

# The message box: the desktop's own dialog program,
# kdialog or zenity, run as a program. It is built on the foundation modules, as
# windowing is.
set(TB_MESSAGE_BOX_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/message_box.c"
    CACHE INTERNAL "Selected message box sources")
target_sources(badger PRIVATE ${TB_MESSAGE_BOX_SOURCES})
target_sources(badger_static PRIVATE ${TB_MESSAGE_BOX_SOURCES})
