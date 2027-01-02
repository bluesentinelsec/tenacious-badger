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
    "${CMAKE_CURRENT_SOURCE_DIR}/random.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/system.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/system_info.c"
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

# Windows and displays: the shared front, then Cocoa behind it, reached
# through the Objective-C runtime and AppKit loaded at run time. Windowing is
# built on the foundation modules, which the adapter beneath them is not, so
# it is not part of the adapter's own sources and tests.
set(TB_WINDOW_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/window.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/window_size.c"
    # The clipboard: the shared front, then the general pasteboard behind it.
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/window_clipboard.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/window.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/window_clipboard.c"
    CACHE INTERNAL "Selected windowing sources")
target_sources(badger PRIVATE ${TB_WINDOW_SOURCES})
target_sources(badger_static PRIVATE ${TB_WINDOW_SOURCES})

# Gamepads: the shared front, then the GameController framework behind it,
# reached through the Objective-C runtime and loaded at run time, and the
# mappings of SDL's database, of which macOS's are built in. They are
# built on the foundation modules, as windowing is.
include("${PROJECT_SOURCE_DIR}/cmake/EmbedGamepadDatabase.cmake")
tb_embed_gamepad_database(TB_GAMEPAD_DATABASE_SOURCE "Mac OS X")
set(TB_GAMEPAD_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/gamepad.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/gamepad_mapping.c"
    "${TB_GAMEPAD_DATABASE_SOURCE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/gamepad.c"
    CACHE INTERNAL "Selected gamepad sources")
target_sources(badger PRIVATE ${TB_GAMEPAD_SOURCES})
target_sources(badger_static PRIVATE ${TB_GAMEPAD_SOURCES})

# Audio devices: the shared front, then Core Audio's HAL output unit behind
# it, through CoreAudio, AudioToolbox and CoreFoundation loaded at run time.
# They are built on the foundation modules, as windowing is.
set(TB_AUDIO_DEVICE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/audio_device.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/audio_device.c"
    CACHE INTERNAL "Selected audio device sources")
target_sources(badger PRIVATE ${TB_AUDIO_DEVICE_SOURCES})
target_sources(badger_static PRIVATE ${TB_AUDIO_DEVICE_SOURCES})

# MIDI ports: Core MIDI, loaded at run time, behind the front in src/midi.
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

# Directory watching: the shared front, then FSEvents behind it, through
# CoreServices and CoreFoundation loaded at run time. It is built on the foundation modules, as
# windowing is.
set(TB_WATCH_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared/watch.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/watch.c"
    CACHE INTERNAL "Selected directory watching sources")
target_sources(badger PRIVATE ${TB_WATCH_SOURCES})
target_sources(badger_static PRIVATE ${TB_WATCH_SOURCES})

# The message box: the system's notification alert, from
# CoreFoundation loaded at run time. It is built on the foundation modules, as
# windowing is.
set(TB_MESSAGE_BOX_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/message_box.c"
    CACHE INTERNAL "Selected message box sources")
target_sources(badger PRIVATE ${TB_MESSAGE_BOX_SOURCES})
target_sources(badger_static PRIVATE ${TB_MESSAGE_BOX_SOURCES})
