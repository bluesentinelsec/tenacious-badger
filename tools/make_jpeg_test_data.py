"""Write the JPEG files that tests/media/bitmap_jpeg_test.c reads, with libjpeg.

Run it once, by hand, with Pillow installed: the files it writes are kept in
the repository, and nothing of the build or the tests runs this script.
The tests hold what each file must decode to.

    python tools/make_jpeg_test_data.py
"""
import pathlib
import random

from PIL import Image

WIDTH = 37
HEIGHT = 29
FOLDER = pathlib.Path(__file__).resolve().parent.parent / 'tests' / 'data' / 'jpeg'


def ramp():
    """Red grows across and green down; blue is a square in the middle."""
    image = Image.new('RGB', (WIDTH, HEIGHT))
    for y in range(HEIGHT):
        for x in range(WIDTH):
            blue = 200 if 12 <= x < 24 and 8 <= y < 20 else 60
            image.putpixel((x, y), (x * 6, y * 8, blue))
    return image


def noise():
    """Pixels of no pattern, whose blocks need every length of code."""
    numbers = random.Random(7)
    image = Image.new('RGB', (WIDTH, HEIGHT))
    for y in range(HEIGHT):
        for x in range(WIDTH):
            image.putpixel((x, y), tuple(numbers.randrange(256) for _ in range(3)))
    return image


def main():
    FOLDER.mkdir(parents=True, exist_ok=True)
    picture = ramp()
    files = {
        'baseline-444.jpg': (picture, {'subsampling': 0}),
        'baseline-422.jpg': (picture, {'subsampling': 1}),
        'baseline-420.jpg': (picture, {'subsampling': 2}),
        'baseline-restarts.jpg': (picture, {'subsampling': 2, 'restart_marker_blocks': 2}),
        'progressive-444.jpg': (picture, {'subsampling': 0, 'progressive': True}),
        'progressive-420.jpg': (picture, {'subsampling': 2, 'progressive': True}),
        'progressive-restarts.jpg': (picture, {'subsampling': 0, 'progressive': True,
                                               'restart_marker_blocks': 3}),
        'rgb.jpg': (picture, {'keep_rgb': True, 'subsampling': 0}),
        'gray.jpg': (picture.convert('L'), {}),
        'gray-progressive.jpg': (picture.convert('L'), {'progressive': True}),
        'cmyk.jpg': (picture.convert('CMYK'), {}),
        'noise-baseline.jpg': (noise(), {'subsampling': 0}),
        'noise-progressive.jpg': (noise(), {'subsampling': 2, 'progressive': True}),
    }
    for name, (image, options) in files.items():
        image.save(FOLDER / name, format='JPEG', quality=97, **options)


if __name__ == '__main__':
    main()
