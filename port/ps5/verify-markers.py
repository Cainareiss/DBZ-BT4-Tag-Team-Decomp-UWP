#!/usr/bin/env python3
"""Verify BT4's hidden game-data markers inside an exFAT title image."""

import hashlib
import pathlib
import sys

from mkpfs.exfat import ExfatReader


def main() -> int:
    if len(sys.argv) != 3:
        raise SystemExit("usage: verify-markers.py <app-dir> <image.exfat>")
    app = pathlib.Path(sys.argv[1])
    image_path = pathlib.Path(sys.argv[2])
    markers = (
        "gamedata/.bt4-language",
        "gamedata/.installed-bt4-b14rev2",
    )

    with image_path.open("rb") as image:
        reader = ExfatReader(image)
        entries = {
            entry.rel_path: entry
            for entry in reader.iter_files()
            if entry.rel_path in markers
        }
        for marker in markers:
            entry = entries.get(marker)
            if entry is None:
                raise SystemExit(f"missing marker in image: {marker}")
            expected = hashlib.sha256((app / marker).read_bytes()).digest()
            actual_hash = hashlib.sha256()
            for chunk in reader.read_file(entry):
                actual_hash.update(chunk)
            if actual_hash.digest() != expected:
                raise SystemExit(f"marker differs in image: {marker}")
            print(f"verified {marker}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
