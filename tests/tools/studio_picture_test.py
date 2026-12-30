#!/usr/bin/env python3
"""Draw a demo with the studio, and compare its last frame with reference pictures.

    python tests/tools/studio_picture_test.py BADGER DEMO FRAMES REFERENCE.bmp... -- [OPTIONS...]
    python tests/tools/studio_picture_test.py --write BADGER DEMO FRAMES REFERENCE.bmp -- [OPTIONS...]

OPTIONS are badger's: --renderer vulkan. The clock moves a tick a frame, so that every run draws
the same moment. The frame is averaged down to the size of a reference, so that what is compared is
what the picture shows, however each GPU rounds. It is drawn at one size in pixels and then fitted
to the window, whose own size depends on the display's scale: fine detail averages to other colors
when it is drawn at another.

The frame has to match one of the references. A demo has more than one where the engine draws it
otherwise on purpose: with less on a processor than on a GPU.

It exits with 77, skipped, where the machine has no window or not that renderer.
"""
import os
import struct
import subprocess
import sys
import tempfile

SKIPPED = 77
REFERENCE_WIDTH = 80
REFERENCE_HEIGHT = 45
# Of 255: how far the picture may be on average, and any of its parts.
MOST_ON_AVERAGE = 1.0
MOST_ANYWHERE = 24.0
DRAWN_AT = ['--set', 'display.stretch_render_mode=viewport', '--set', 'display.design_width=1280',
            '--set', 'display.design_height=720']


def read_bitmap(path):
    """A BMP of 24 or 32 bits a pixel: its width, height, and rows of (blue, green, red)."""
    with open(path, 'rb') as file:
        data = file.read()
    offset, = struct.unpack_from('<I', data, 10)
    width, height = struct.unpack_from('<ii', data, 18)
    bits, = struct.unpack_from('<H', data, 28)
    if data[:2] != b'BM' or bits not in (24, 32):
        raise ValueError('%s is not a bitmap of 24 or 32 bits' % path)
    size = bits // 8
    stride = (width * size + 3) // 4 * 4
    rows = []
    for row in range(abs(height)):
        at = offset + stride * row
        line = data[at:at + width * size]
        rows.append([line[channel::size] for channel in range(3)])
    if height > 0:
        rows.reverse()
    return width, abs(height), rows


def shrink(bitmap, width, height):
    """The average of each part of a picture, as a flat list of width * height * 3."""
    from_width, from_height, rows = bitmap
    small = []
    for y in range(height):
        top = y * from_height // height
        bottom = max((y + 1) * from_height // height, top + 1)
        for x in range(width):
            left = x * from_width // width
            right = max((x + 1) * from_width // width, left + 1)
            count = (bottom - top) * (right - left)
            for channel in range(3):
                total = sum(sum(rows[row][channel][left:right]) for row in range(top, bottom))
                small.append(total / count)
    return small


def write_bitmap(path, small):
    """Write a reference, from shrink()."""
    stride = (REFERENCE_WIDTH * 3 + 3) // 4 * 4
    pixels = bytearray()
    for row in reversed(range(REFERENCE_HEIGHT)):
        at = row * REFERENCE_WIDTH * 3
        line = bytes(round(value) for value in small[at:at + REFERENCE_WIDTH * 3])
        pixels += line.ljust(stride, b'\0')
    with open(path, 'wb') as file:
        file.write(struct.pack('<2sIHHI', b'BM', 54 + len(pixels), 0, 0, 54))
        file.write(struct.pack('<IiiHHIIiiII', 40, REFERENCE_WIDTH, REFERENCE_HEIGHT, 1, 24, 0,
                               len(pixels), 2835, 2835, 0, 0))
        file.write(pixels)


def draw(badger, demo, frames, options):
    """The demo's last frame; exits where it cannot be drawn."""
    with tempfile.TemporaryDirectory() as directory:
        path = os.path.join(directory, 'frame.bmp')
        command = [os.path.abspath(badger), 'studio', '--demo', demo, '--card', '--frames', frames,
                   '--capture', path] + DRAWN_AT + options
        done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              check=False)
        output = done.stdout.decode('utf-8', 'replace')
        if 'error: no window' in output or 'error: no renderer' in output:
            print(output)
            sys.exit(SKIPPED)
        if done.returncode != 0 or not os.path.isfile(path):
            print(output)
            sys.exit('%s exited with %d' % (' '.join(command), done.returncode))
        return read_bitmap(path)


def main():
    arguments = sys.argv[1:]
    write = arguments[:1] == ['--write']
    if write:
        arguments = arguments[1:]
    if '--' not in arguments or arguments.index('--') < 4:
        sys.exit(__doc__)
    split = arguments.index('--')
    badger, demo, frames = arguments[:3]
    references = arguments[3:split]
    frame = draw(badger, demo, frames, arguments[split + 1:])
    if write:
        write_bitmap(references[0], shrink(frame, REFERENCE_WIDTH, REFERENCE_HEIGHT))
        print('wrote %s' % references[0])
        return
    matched = False
    for path in references:
        reference = read_bitmap(path)
        wanted = shrink(reference, reference[0], reference[1])
        drawn = shrink(frame, reference[0], reference[1])
        apart = [abs(a - b) for a, b in zip(wanted, drawn)]
        average = sum(apart) / len(apart)
        print('%s: %.2f apart on average, %.0f at most' % (os.path.basename(path), average,
                                                           max(apart)))
        matched = matched or (average <= MOST_ON_AVERAGE and max(apart) <= MOST_ANYWHERE)
    if not matched:
        sys.exit('the frame matches no reference; look at it, and write a reference again with '
                 '--write if it is right')


if __name__ == '__main__':
    main()
