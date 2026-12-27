"""Fetch NVIDIA Streamline, the libraries through which the engine reaches
DLSS, DLSS Frame Generation and Reflex, which the repository does not carry.

    python tools/fetch_streamline.py            # fetch what is missing
    python tools/fetch_streamline.py --check    # say what is missing

The release is pinned, and checked against the SHA-256 below before anything
is taken out of it. Only the libraries they need are kept, and NVIDIA's
licenses with them, in vendor/streamline/, which git ignores. A Windows build
that finds them there copies them to `streamline` beside its programs.

The libraries are NVIDIA's, under NVIDIA's licenses, which are fetched with
them. A program that ships them owes what those ask: read them first.
"""

import argparse
import hashlib
import io
import pathlib
import sys
import urllib.error
import urllib.request
import zipfile

VERSION = "2.14.16"
ADDRESS = (
    "https://github.com/NVIDIA-RTX/Streamline/releases/download/"
    f"v{VERSION}/streamline-sdk-v{VERSION}.zip"
)
DIGEST = "32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b"
DESTINATION = pathlib.Path(__file__).resolve().parent.parent / "vendor/streamline"
# What is kept, by its path in the archive.
FILES = [
    "bin/x64/sl.interposer.dll",
    "bin/x64/sl.common.dll",
    "bin/x64/sl.dlss.dll",
    "bin/x64/nvngx_dlss.dll",
    "bin/x64/sl.dlss_d.dll",
    "bin/x64/nvngx_dlssd.dll",
    "bin/x64/sl.dlss_g.dll",
    "bin/x64/nvngx_dlssg.dll",
    "bin/x64/sl.reflex.dll",
    "bin/x64/sl.pcl.dll",
    "bin/x64/nvngx_dlss.license.txt",
    "bin/x64/reflex.license.txt",
    "license.txt",
]
TIMEOUT_SECONDS = 60


def fetch():
    """The archive's bytes, when it is the one expected."""
    request = urllib.request.Request(ADDRESS, headers={"User-Agent": "asset-fetch/1.0"})
    with urllib.request.urlopen(request, timeout=TIMEOUT_SECONDS) as response:
        data = response.read()
    if hashlib.sha256(data).hexdigest() != DIGEST:
        raise ValueError("the archive is not the one expected, and nothing was kept")
    return data


def member(archive, wanted):
    """The archive's entry of a path, which may be under one directory."""
    for name in archive.namelist():
        if name == wanted or name.partition("/")[2] == wanted:
            return archive.read(name)
    raise ValueError(f"the archive holds no {wanted}")


def missing():
    version = DESTINATION / "version.txt"
    if not version.is_file() or version.read_text(encoding="utf-8").strip() != VERSION:
        return list(FILES)
    return [name for name in FILES if not (DESTINATION / pathlib.PurePosixPath(name).name).is_file()]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="fetch nothing; say what is missing")
    arguments = parser.parse_args()

    absent = missing()
    if not absent:
        print(f"Streamline {VERSION} is in {DESTINATION}")
        return 0
    if arguments.check:
        for name in absent:
            print(f"missing: {name}")
        return 1
    try:
        with zipfile.ZipFile(io.BytesIO(fetch())) as archive:
            contents = {name: member(archive, name) for name in FILES}
    except (urllib.error.URLError, TimeoutError, ValueError, zipfile.BadZipFile) as error:
        print(f"Streamline {VERSION}: {error}", file=sys.stderr)
        return 1
    DESTINATION.mkdir(parents=True, exist_ok=True)
    for name, data in contents.items():
        (DESTINATION / pathlib.PurePosixPath(name).name).write_bytes(data)
    # Last, so that a fetch cut short is not taken for a whole one.
    (DESTINATION / "version.txt").write_text(VERSION + "\n", encoding="utf-8")
    print(f"Streamline {VERSION}: {sum(map(len, contents.values())) / 1e6:.1f} MB in {DESTINATION}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
