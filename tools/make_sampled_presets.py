"""Makes the small recordings that presets of resources/instruments carry.

Nothing was recorded: each is worked out here, from the tones and the noise
that it is made of, so that it is the engine's own. A preset is written by
hand but for its "pcm16", which this fills in by the sample's name.

    python tools/make_sampled_presets.py            writes them
    python tools/make_sampled_presets.py --check    fails where one differs

A sound that is held is made of whole turns of its loop, so that its end meets
its beginning.
"""

from __future__ import annotations

import argparse
import base64
import math
import random
import re
import struct
import sys
from pathlib import Path

PRESETS = Path(__file__).resolve().parent.parent / "resources" / "instruments"
RATE = 16000
NES_RATE = 33144


def note_frequency(note: float) -> float:
    return 440.0 * 2.0 ** ((note - 69.0) / 12.0)


def to_peak(samples: list[float], peak: float) -> list[float]:
    largest = max(abs(sample) for sample in samples)
    return [sample * peak / largest for sample in samples]


def turns_of_loop(length: int, tones: dict[int, tuple[float, float]]) -> list[float]:
    """The sum of tones, each a number of turns in `length`, a size and a phase."""
    samples = [0.0] * length
    for turns, (size, phase) in sorted(tones.items()):
        for index in range(length):
            samples[index] += size * math.sin(2.0 * math.pi * (turns * index / length + phase))
    return samples


def ensemble(seed: int, note: float, length: int, spread: float, loudness) -> list[float]:
    """Many players of one note: every harmonic is a small cloud of tones."""
    chance = random.Random(seed)
    pitch = note_frequency(note)
    tones: dict[int, tuple[float, float]] = {}
    harmonic = 1
    while pitch * harmonic < RATE * 0.45:
        center = pitch * harmonic * length / RATE
        width = max(0.35, spread * center)
        for turns in range(max(1, int(center - 3 * width)), int(center + 3 * width) + 2):
            near = math.exp(-0.5 * ((turns - center) / width) ** 2)
            size = loudness(harmonic, pitch * harmonic) * near * (0.5 + chance.random())
            if size > 1e-5:
                tones[turns] = (size, chance.random())
        harmonic += 1
    return turns_of_loop(length, tones)


def formants(frequency: float, peaks: list[tuple[float, float, float]]) -> float:
    return sum(size / (1.0 + ((frequency - at) / width) ** 2) for at, width, size in peaks)


def strings() -> list[float]:
    return ensemble(1, 60, 2048, 0.0045, lambda harmonic, hertz: harmonic**-0.9 / (1.0 + (hertz / 4500.0) ** 2))


def choir() -> list[float]:
    vowel = [(700.0, 130.0, 1.0), (1150.0, 150.0, 0.55), (2700.0, 250.0, 0.16), (3400.0, 300.0, 0.1)]
    return ensemble(2, 60, 2048, 0.004, lambda harmonic, hertz: harmonic**-0.4 * (0.04 + formants(hertz, vowel)))


def brass() -> list[float]:
    return ensemble(3, 60, 1024, 0.0, lambda harmonic, hertz: harmonic**-0.5 / (1.0 + (hertz / 2400.0) ** 4))


def flute() -> list[float]:
    sizes = {1: 1.0, 2: 0.32, 3: 0.16, 4: 0.05, 5: 0.03}
    samples = ensemble(4, 72, 1024, 0.0, lambda harmonic, hertz: sizes.get(harmonic, 0.0))
    chance = random.Random(5)
    breath = {turns: (0.006 * chance.random(), chance.random()) for turns in range(40, 260)}
    return [one + other for one, other in zip(samples, turns_of_loop(1024, breath))]


def bass() -> list[float]:
    """A plucked string that settles into a loop of whole turns."""
    length, loop_start, loop = 3072, 2560, 512
    turns = round(note_frequency(36) * loop / RATE)
    samples = [0.0] * length
    for harmonic in range(1, 41):
        frequency = turns * harmonic / loop
        if frequency > 0.45:
            break
        size = abs(math.sin(math.pi * harmonic * 0.19)) / harmonic
        fall = 0.0006 * (1.0 + 0.35 * harmonic)
        for index in range(length):
            held = min(index, loop_start)
            samples[index] += size * math.exp(-fall * held) * math.sin(2.0 * math.pi * frequency * index)
    return samples


def struck(seed: int, rate: int, seconds: float, skin, noise_size: float, noise_fall: float) -> list[float]:
    chance = random.Random(seed)
    samples = []
    phase = before = 0.0
    count = int(rate * seconds) // 16 * 16
    for index in range(count):
        time = index / rate
        frequency, size = skin(time)
        phase += frequency / rate
        white = chance.uniform(-1.0, 1.0)
        noise = 0.5 * (white + before)
        before = white
        ends = min(1.0, (count - 1 - index) / 200.0)
        samples.append((size * math.sin(2.0 * math.pi * phase) + noise_size * math.exp(-time / noise_fall) * noise) * ends)
    return samples


def kick(rate: int, seconds: float) -> list[float]:
    return struck(6, rate, seconds, lambda t: (48.0 + 190.0 * math.exp(-t / 0.018), math.exp(-t / 0.07)), 0.25, 0.004)


def snare() -> list[float]:
    return struck(7, RATE, 0.12, lambda t: (185.0 + 90.0 * math.exp(-t / 0.01), 0.7 * math.exp(-t / 0.035)), 0.7, 0.04)


def hat() -> list[float]:
    """Noise with no end, whose layer's envelope makes it a closed or an open hat."""
    chance = random.Random(8)
    white = [chance.uniform(-1.0, 1.0) for _ in range(1024)]
    return [white[index] - white[index - 1] for index in range(1024)]


def looped(tuned: list[float]) -> list[float]:
    return to_peak(tuned, 0.8)


SAMPLES = {
    "chips/snes-strings.json": {"strings": lambda: looped(strings())},
    "chips/snes-choir.json": {"choir": lambda: looped(choir())},
    "chips/snes-brass.json": {"brass": lambda: looped(brass())},
    "chips/snes-flute.json": {"flute": lambda: looped(flute())},
    "chips/snes-bass.json": {"bass": lambda: looped(bass())},
    "chips/snes-drums.json": {
        "kick": lambda: looped(kick(RATE, 0.16)),
        "snare": lambda: looped(snare()),
        "hat": lambda: looped(hat()),
    },
    "chips/nes-drums.json": {"kick": lambda: looped(kick(NES_RATE, 0.14))},
}


def as_text(samples: list[float]) -> str:
    values = [max(-32768, min(32767, math.floor(sample * 32767.0 + 0.5))) for sample in samples]
    return base64.b64encode(struct.pack(f"<{len(values)}h", *values)).decode("ascii")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="write nothing, and fail where a file differs")
    check = parser.parse_args().check
    differing = []
    for name, samples in SAMPLES.items():
        path = PRESETS / name
        text = before = path.read_text(encoding="utf-8")
        for sample, make in samples.items():
            pattern = re.compile(r'("name": "%s",[^{}]*?"pcm16":\s*")[^"]*(")' % sample)
            made = as_text(make())
            text, count = pattern.subn(lambda found: found.group(1) + made + found.group(2), text)
            if count == 0:
                sys.exit(f"{path}: no sample named {sample}")
        if text != before:
            differing.append(name)
            if not check:
                path.write_text(text, encoding="utf-8", newline="\n")
    for name in differing:
        print(f"{name}: {'differs; run tools/make_sampled_presets.py' if check else 'written'}")
    return 1 if check and differing else 0


if __name__ == "__main__":
    sys.exit(main())
