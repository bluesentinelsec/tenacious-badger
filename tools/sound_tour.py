"""Run each of the sound engine's programs, one after the other.

    python tools/sound_tour.py                 build them, then run them all
    python tools/sound_tour.py --list          say what there is
    python tools/sound_tour.py --only piano    one of them, or several with more --only
    python tools/sound_tour.py --bin build/release/bin    run what is built already
    python tools/sound_tour.py --check         run all of them unseen and unheard, as a test does

Each says first what it is and what to try. Enter begins it, `s` skips it and
`q` ends the tour; closing a program's window goes on to the next. What the
programs write goes to `build/sound-tour/files`, or to where --files says.
"""
import argparse
import shutil
import subprocess
import sys
import webbrowser
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUFFIX = '.exe' if sys.platform == 'win32' else ''
# What an example's own tests say when there is no window system to run in.
CANNOT_RUN_HERE = 77
UNSEEN = ['--renderer=null', '--frames=3']


class Stop:
    """One program of the tour."""

    def __init__(self, name, title, text, arguments=(), plays=(), page=None, window=False,
                 quiet=None):
        self.name = name
        self.title = title
        self.text = text
        self.arguments = arguments  # Of the program; {data} and {files} are filled in.
        self.plays = plays  # WAV files that it writes, to be played afterwards.
        self.page = page  # A page that it writes, to be opened afterwards.
        self.window = window
        self.quiet = quiet  # Its arguments instead, when it is run as a test.


TOUR = [
    Stop('headless_synth', 'An instrument from a file',
         'A phrase played by an instrument that is one short JSON file, rendered without a sound\n'
         'device and then played.',
         ['{data}/glass-organ.json', '{files}/phrase.wav'], plays=['phrase.wav']),
    Stop('chiptune', 'Five sound chips at once',
         'A Commodore 64 sings, a Game Boy runs, a Super Nintendo holds the chords, a NES has the\n'
         'bass and a Sega Genesis drums.',
         ['{files}/tune.json', '{files}/tune.wav'], plays=['tune.wav']),
    Stop('score_player', 'A MusicXML score, played',
         'A blues for a small jazz band, read from a score and played as it is performed. Its bar\n'
         'is shown. Ctrl+C ends it.',
         ['{data}/badger-blues.musicxml'],
         quiet=['{data}/badger-blues.musicxml', '--wav', '{files}/blues.wav']),
    Stop('synth_three_ways', 'One synthesizer, written three ways',
         'From signal primitives alone, on the band, and on the band with parts of its own. The\n'
         'three files should sound the same.',
         ['{files}/three'], plays=['three-1.wav', 'three-2.wav', 'three-3.wav']),
    Stop('game_sound', 'What a game does with sound',
         'Walk among things that sound: they have a side, a distance and a pitch that bends as you\n'
         'pass. Try the pause, the volumes, and the door, through which the music goes on.',
         window=True, quiet=UNSEEN),
    Stop('instrument_workshop', 'Where instruments are made',
         'Change a parameter while a note sounds, and save the instrument. Change its file in an\n'
         'editor and it is heard at once.',
         ['{files}/my-instrument.json'], window=True,
         quiet=['{files}/quiet-instrument.json', *UNSEEN]),
    Stop('piano', 'A piano on the computer\'s keyboard',
         'The two rows of letters are the keys, Space is the pedal, Left and Right move the octave.\n'
         'The window says how long a key took. A MIDI keyboard plays too: plug it in, and press\n'
         '"MIDI keyboard" until its name is shown.',
         window=True, quiet=UNSEEN),
    Stop('listening', 'Every instrument, to be judged',
         'Thirty-five phrases, in a page that opens in the browser. Under each it says what to\n'
         'listen for. What sounds wrong is worth writing down by its name.',
         ['{files}/listening'], page='listening/index.html'),
]


def build(directory, names):
    """Configure and build the programs. Returns where they are."""
    print(f'Building {len(names)} programs in {directory}: the first time takes some minutes.',
          flush=True)
    commands = [
        ['cmake', '-S', str(ROOT), '-B', str(directory), '-DCMAKE_BUILD_TYPE=Release',
         '-DTB_BUILD_EXAMPLES=ON', '-DTB_BUILD_TESTS=OFF'],
        ['cmake', '--build', str(directory), '--config', 'Release', '--parallel', '--target',
         *names]]
    log = directory / 'sound-tour.log'
    directory.mkdir(parents=True, exist_ok=True)
    with open(log, 'w', encoding='utf-8') as output:
        for command in commands:
            if subprocess.run(command, stdout=output, stderr=subprocess.STDOUT,
                              check=False).returncode != 0:
                sys.exit(f'sound_tour: {" ".join(command[:3])} failed; {log} says why')
    return directory


def find(directory, name):
    """A program, wherever in a build its generator puts it."""
    places = [directory, directory / 'bin', directory / 'bin' / 'Release']
    for place in places:
        if (place / (name + SUFFIX)).is_file():
            return place / (name + SUFFIX)
    found = sorted(directory.rglob(name + SUFFIX))
    found = [path for path in found if path.is_file()]
    if not found:
        sys.exit(f'sound_tour: no {name + SUFFIX} under {directory}')
    return found[0]


def ask(question):
    """What is typed, in small letters; `q` at the end of the input."""
    try:
        return input(question).strip().lower()
    except EOFError:
        return 'q'


def play(path):
    """Play a WAV file until it ends or Enter is pressed."""
    if sys.platform == 'win32':
        import winsound
        winsound.PlaySound(str(path), winsound.SND_FILENAME | winsound.SND_ASYNC)
        ask(f'  playing {path.name}; Enter goes on ')
        winsound.PlaySound(None, 0)
        return
    for player in ('afplay', 'pw-play', 'paplay', 'aplay'):
        if shutil.which(player):
            running = subprocess.Popen([player, str(path)], stderr=subprocess.DEVNULL)
            ask(f'  playing {path.name}; Enter goes on ')
            running.terminate()
            running.wait()
            return
    print(f'  nothing here plays {path}; open it yourself')


def run(stop, program, files, quiet):
    """Run one program. Returns whether it did what it should."""
    given = stop.quiet if quiet and stop.quiet is not None else stop.arguments
    data = program.parent / (stop.name + '.data')
    command = [str(program)] + [
        argument.replace('{data}', str(data)).replace('{files}', str(files)) for argument in given]
    try:
        status = subprocess.run(command, check=False,
                                stdout=subprocess.DEVNULL if quiet else None).returncode
    except KeyboardInterrupt:
        status = 0
    if status == CANNOT_RUN_HERE and stop.window:
        print(f'  {stop.name}: there is no window system here')
        return True
    if status != 0:
        print(f'  {stop.name} ended with {status}')
        return False
    missing = [name for name in [*stop.plays, *([stop.page] if stop.page else [])]
               if not (files / name).is_file()]
    for name in missing:
        print(f'  {stop.name} wrote no {name}')
    if not quiet and not missing:
        for name in stop.plays:
            play(files / name)
        if stop.page:
            webbrowser.open((files / stop.page).as_uri())
            ask('  The page is open in the browser; Enter goes on ')
    return not missing


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n', maxsplit=1)[0])
    parser.add_argument('--list', action='store_true', help='say what there is, and run nothing')
    parser.add_argument('--only', action='append', metavar='NAME',
                        choices=[stop.name for stop in TOUR], help='run this one')
    parser.add_argument('--bin', type=Path, help='where the programs are, built already')
    parser.add_argument('--build', type=Path, default=ROOT / 'build' / 'sound-tour',
                        help='where to build them')
    parser.add_argument('--files', type=Path, default=ROOT / 'build' / 'sound-tour' / 'files',
                        help='where what they write goes')
    parser.add_argument('--check', action='store_true', help='run them unseen and unheard')
    chosen = parser.parse_args()
    stops = [stop for stop in TOUR if not chosen.only or stop.name in chosen.only]
    if chosen.list:
        for stop in stops:
            print(f'{stop.name:20} {stop.title}')
        return 0
    places = chosen.bin.resolve() if chosen.bin else build(chosen.build.resolve(),
                                                           [stop.name for stop in stops])
    files = chosen.files.resolve()
    files.mkdir(parents=True, exist_ok=True)
    failed = []
    for number, stop in enumerate(stops, start=1):
        program = find(places, stop.name)
        print(f'\n{number} of {len(stops)}: {stop.title} ({stop.name})', flush=True)
        if not chosen.check:
            print('  ' + stop.text.replace('\n', '\n  '))
            answer = ask('  Enter begins, s skips, q quits ')
            if answer == 'q':
                break
            if answer == 's':
                continue
        if not run(stop, program, files, chosen.check):
            failed.append(stop.name)
    if failed:
        print(f'\nThese failed: {", ".join(failed)}')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
