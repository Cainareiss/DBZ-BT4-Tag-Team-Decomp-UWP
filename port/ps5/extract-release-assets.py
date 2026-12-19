#!/usr/bin/env python3
"""Extract portable data folders from the Xbox v0.1.40 MSIX for PS5 packaging.

The UWP executable, DLLs, and package metadata are deliberately excluded.
Extracted assets stay local and are not added to the source repository.
"""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path, PurePosixPath
import shutil
import stat
from zipfile import ZipFile


ROOTS = {"fonts", "tbo", "translations"}
RELEASE_SHA256 = "3deb854f7ed142fc878cbcd616b51551979c5ccef24edc88ac953063c9bf1c6a"


def extract(msix: Path, destination: Path) -> tuple[int, int]:
    digest = hashlib.sha256()
    with msix.open("rb") as package_file:
        for block in iter(lambda: package_file.read(1024 * 1024), b""):
            digest.update(block)
    if digest.hexdigest() != RELEASE_SHA256:
        raise SystemExit(
            f"unexpected Xbox v0.1.40.0-R4 MSIX SHA-256: {digest.hexdigest()}"
        )

    if destination.is_symlink():
        raise SystemExit(f"destination must not be a symbolic link: {destination}")
    destination = destination.resolve()
    if destination.exists():
        if not destination.is_dir() or any(destination.iterdir()):
            raise SystemExit(f"destination must be a new or empty folder: {destination}")
    destination.mkdir(parents=True, exist_ok=True)

    files = total_bytes = 0
    with ZipFile(msix) as package:
        selected = []
        for entry in package.infolist():
            name = entry.filename
            path = PurePosixPath(name)
            if not path.parts or path.parts[0] not in ROOTS:
                continue
            if path.is_absolute() or "\\" in name or any(part in ("", ".", "..") for part in path.parts):
                raise SystemExit(f"unsafe package path: {name!r}")
            mode = (entry.external_attr >> 16) & 0xFFFF
            if stat.S_ISLNK(mode):
                raise SystemExit(f"symbolic link in package data is not allowed: {name!r}")
            target = destination.joinpath(*path.parts)
            if not target.resolve().is_relative_to(destination):
                raise SystemExit(f"package path escapes destination: {name!r}")
            selected.append((entry, target))

        found = {PurePosixPath(entry.filename).parts[0] for entry, _ in selected}
        if found != ROOTS:
            raise SystemExit(f"package is missing data folders: {', '.join(sorted(ROOTS - found))}")

        for entry, target in selected:
            if entry.is_dir():
                target.mkdir(parents=True, exist_ok=True)
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            with package.open(entry) as source, target.open("xb") as output:
                shutil.copyfileobj(source, output)
            files += 1
            total_bytes += entry.file_size

    return files, total_bytes


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("msix", type=Path, help="the verified Xbox release package")
    parser.add_argument("destination", type=Path, help="new local folder for fonts/, tbo/, and translations/")
    args = parser.parse_args()
    count, size = extract(args.msix, args.destination)
    print(f"Extracted {count} files ({size:,} bytes) to {args.destination.resolve()}")


if __name__ == "__main__":
    main()
