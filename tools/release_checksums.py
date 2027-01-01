"""Verify all native archives and write the release's aggregate SHA-256 manifest."""
import argparse
import hashlib
import json
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="the directory that holds the archives")
    parser.add_argument("--optional", metavar="TEXT",
                        help="a part of the names of archives that may be missing")
    arguments = parser.parse_args()
    folder = arguments.folder
    root = Path(__file__).resolve().parents[1]
    version = (root / "VERSION").read_text().strip()
    # The foundry is a project that badger packages, so its manifest gives its version and
    # badger gives its platforms their names.
    foundry = json.loads((root / "demo/scenes/foundry/project.json").read_text(encoding="utf-8"))["project_version"]
    platforms = {"windows-x86_64.zip", "macos-arm64.zip", "linux-x86_64.tar.gz"}
    expected = {f"tenacious-badger-{version}-{platform}" for platform in platforms}
    expected.update(f"foundry-{foundry}-{platform}"
                    for platform in ["windows-x64.zip", "macos-arm64.zip", "linux-x64.tar.gz"])
    expected.update(f"tenacious-badger-sdk-{version}-{platform}-{configuration}{extension}"
                    for platform, extension in [("windows-x86_64", ".zip"), ("macos-arm64", ".zip"), ("linux-x86_64", ".tar.gz")]
                    for configuration in ["debug", "release"])
    archives = {path.name: path for path in folder.iterdir() if path.name.endswith((".zip", ".tar.gz"))}
    missing = {name for name in expected - set(archives)
               if not arguments.optional or arguments.optional not in name}
    unexpected = set(archives) - expected
    if missing or unexpected:
        raise RuntimeError(f"Missing exports: {sorted(missing)}; unexpected: {sorted(unexpected)}")
    lines = []
    for name, path in sorted(archives.items()):
        with path.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        line = f"{digest}  {name}\n"
        if path.with_name(name + ".sha256").read_text() != line:
            raise RuntimeError(f"Archive checksum mismatch: {name}")
        lines.append(line)
    (folder / "SHA256SUMS").write_text("".join(lines), newline="\n")
    print(f"Verified {len(archives)} of {len(expected)} exports; wrote SHA256SUMS.")


if __name__ == "__main__":
    main()
