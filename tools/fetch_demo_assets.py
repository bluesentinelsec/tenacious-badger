"""Fetch the larger assets the courtyard demo can use, which the repository
does not carry: photographs of the sky, from Poly Haven, under CC0.

    python tools/fetch_demo_assets.py            # fetch what is missing
    python tools/fetch_demo_assets.py --check    # say what is missing

Each file is checked against the SHA-256 below before it is kept, so a file
that changed at its source, or arrived in part, is refused. The demo runs
without any of them, and draws its own skies. The files go to
demo/scenes/courtyard/resources/courtyard/fetched/, which git ignores.
"""

import argparse
import hashlib
import pathlib
import sys
import urllib.error
import urllib.request

DESTINATION = (
    pathlib.Path(__file__).resolve().parent.parent
    / "demo/scenes/courtyard/resources/courtyard/fetched"
)
SKIES = "https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/4k/"
# Each file's name, its address, and its SHA-256.
ASSETS = [
    (
        "kloofendal_48d_partly_cloudy_puresky_4k.hdr",
        SKIES + "kloofendal_48d_partly_cloudy_puresky_4k.hdr",
        "3061c00a16ecae748e84fd6c44c04804f539c118bb66325db858bad87b11bf88",
    ),
    (
        "venice_sunset_4k.hdr",
        SKIES + "venice_sunset_4k.hdr",
        "f243a060f84df1437705d2e50bbdbcce66aa55ddb2d913c18eb3f87873213b10",
    ),
    (
        "moonless_golf_4k.hdr",
        SKIES + "moonless_golf_4k.hdr",
        "d114c8e235f7aeacc30a9efe3b8545ea4202f7a33933071a1066efb904f4ea16",
    ),
]
TIMEOUT_SECONDS = 60


def digest(data):
    return hashlib.sha256(data).hexdigest()


def fetch(name, address, expected):
    """Fetch one file, keep it when it is the one expected, and say how it went."""
    request = urllib.request.Request(address, headers={"User-Agent": "asset-fetch/1.0"})
    try:
        with urllib.request.urlopen(request, timeout=TIMEOUT_SECONDS) as response:
            data = response.read()
    except (urllib.error.URLError, TimeoutError) as error:
        print(f"{name}: could not be fetched: {error}", file=sys.stderr)
        return False
    if digest(data) != expected:
        print(f"{name}: is not the file expected, and was not kept", file=sys.stderr)
        return False
    partial = DESTINATION / (name + ".part")
    partial.write_bytes(data)
    partial.replace(DESTINATION / name)
    print(f"{name}: {len(data) / 1e6:.1f} MB")
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="fetch nothing; say what is missing")
    arguments = parser.parse_args()

    missing = []
    for name, address, expected in ASSETS:
        path = DESTINATION / name
        if not path.is_file() or digest(path.read_bytes()) != expected:
            missing.append((name, address, expected))
    if arguments.check or not missing:
        for name, _, _ in missing:
            print(f"missing: {name}")
        if not missing:
            print("every asset is here")
        return 1 if missing else 0
    DESTINATION.mkdir(parents=True, exist_ok=True)
    fetched = [fetch(*asset) for asset in missing]
    return 0 if all(fetched) else 1


if __name__ == "__main__":
    sys.exit(main())
