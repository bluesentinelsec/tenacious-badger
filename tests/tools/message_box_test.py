"""Check that a program nobody reads tells its user why it failed, in a box.

    python message_box_test.py <tb_message_box_probe executable>

On Windows the box is found and closed as its user would. On Linux a program in
place of zenity writes down what it was asked to show. macOS's box is another
process's, which nothing here can close: only that none is shown is checked.
"""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import time

SECONDS = 15
probe = str(Path(sys.argv[1]).resolve())


def start(arguments, environment):
    return subprocess.Popen([probe, *arguments], env=environment, stdin=subprocess.DEVNULL,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def close_box(process, title):
    """Close the box of a process as its user may, and give the text it held."""
    import ctypes
    from ctypes import wintypes
    user = ctypes.WinDLL('user32', use_last_error=True)
    visit = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user.EnumWindows.argtypes = [visit, wintypes.LPARAM]
    user.EnumChildWindows.argtypes = [wintypes.HWND, visit, wintypes.LPARAM]
    user.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
    user.IsWindowVisible.argtypes = [wintypes.HWND]
    user.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
    WM_CLOSE = 0x0010

    def text(window):
        buffer = ctypes.create_unicode_buffer(2048)
        user.GetWindowTextW(window, buffer, len(buffer))
        return buffer.value

    said = ''
    ends = time.monotonic() + SECONDS
    while time.monotonic() < ends:
        found = []

        def look(window, _):
            owner = wintypes.DWORD()
            user.GetWindowThreadProcessId(window, ctypes.byref(owner))
            if (owner.value == process.pid and text(window) == title
                    and user.IsWindowVisible(window)):
                found.append(window)
            return True

        user.EnumWindows(visit(look), 0)
        if found:
            texts = []
            user.EnumChildWindows(found[0], visit(lambda child, _: texts.append(text(child)) or True),
                                  0)
            said = '\n'.join(texts) if any(texts) else said
            # Asked again until it goes: a box that has only just come may miss it.
            if said:
                user.PostMessageW(found[0], WM_CLOSE, 0, 0)
        elif process.poll() is not None:
            assert said, f'it ended with {process.returncode} and no box'
            return said
        time.sleep(0.05)
    raise AssertionError(f'no box named {title!r}, or one that does not close: {said!r}')


def shown(arguments, title, environment, temporary):
    """Run the probe to its end; its exit status, and what its box said."""
    record = temporary / 'shown.txt'
    record.unlink(missing_ok=True)
    process = start(arguments, environment)
    try:
        if os.name == 'nt':
            said = close_box(process, title)
        else:
            process.wait(SECONDS)
            said = record.read_text(encoding='utf-8')
            assert f'--title={title}\n' in said, said
            assert '--error\n' in said and '--no-markup\n' in said, said
        return process.wait(SECONDS), said
    finally:
        if process.poll() is None:
            process.kill()


with tempfile.TemporaryDirectory(prefix='tb-message-box-') as directory:
    temporary = Path(directory)
    environment = {**os.environ, 'HOME': directory, 'XDG_CONFIG_HOME': directory,
                   'APPDATA': directory}
    # With a pipe to read, a failure is written there and holds nobody up.
    for arguments in (['tell', 'Title', 'Message'], ['app']):
        read = subprocess.run([probe, *arguments], capture_output=True, env=environment,
                              timeout=SECONDS)
        assert read.returncode == 1, read
    assert b'no-such-renderer' in read.stderr, read
    if sys.platform == 'darwin':
        sys.exit(0)

    if os.name != 'nt':
        zenity = temporary / 'zenity'
        zenity.write_text('#!/bin/sh\nprintf "%s\\n" "$@" > "' + str(temporary / 'shown.txt')
                          + '"\n', encoding='utf-8')
        zenity.chmod(0o755)
        environment |= {'PATH': directory, 'DISPLAY': ':0', 'XDG_CURRENT_DESKTOP': 'GNOME'}
        # Where nobody is there to see one, none is waited for.
        blind = {name: value for name, value in environment.items()
                 if name not in ('DISPLAY', 'WAYLAND_DISPLAY')}
        assert start(['tell', 'Title', 'Message'], blind).wait(SECONDS) == 1
        # Asked for one all the same, it says why there is none.
        why = subprocess.run([probe, 'show', 'Title', 'Message'], capture_output=True, env=blind,
                             timeout=SECONDS)
        assert why.returncode == 1 and why.stdout.strip(), why

    message = 'A <b> & a "quote", caf\u00e9'
    status, said = shown(['tell', 'Probe', message], 'Probe', environment, temporary)
    assert status == 0 and message in said, (status, said)

    status, said = shown(['app'], 'Probe application', environment, temporary)
    assert status == 1 and 'no-such-renderer' in said, (status, said)

    # A game says where the rest is, and it is there.
    # Its screens are missing, or, where there is no display to open, its window is.
    status, said = shown([], 'Probe game', environment, temporary)
    reason = 'no window' if 'no window' in said and os.name != 'nt' else 'it is damaged: get it again'
    assert status == 1 and reason in said, (status, said)
    log = Path(said.split('More is written in ')[1].splitlines()[0])
    # Windows asks its shell for the player's directory, which no variable moves:
    # there the log is in the user's, under the probe's own name.
    home = Path(os.environ['APPDATA']) if os.name == 'nt' else temporary
    assert log.resolve() == (home / 'message-box-probe' / 'log.txt').resolve(), log
    written = log.read_text(encoding='utf-8')
    log.unlink()
    log.parent.rmdir()
    assert reason in written, written
