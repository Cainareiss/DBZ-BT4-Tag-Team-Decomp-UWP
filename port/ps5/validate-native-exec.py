#!/usr/bin/env python3
"""Check the fixed-address Prospero ELF before turning it into a signed SELF."""

import pathlib
import struct
import sys

PT_LOAD = 1
PT_DYNAMIC = 2
PT_SCE_PROCPARAM = 0x61000001
ET_SCE_EXEC = 0xFE00
BASE = 0x20000000
PAGE = 0x4000


def fail(message):
    raise SystemExit(f"invalid native PS5 ELF: {message}")


def main(path):
    data = pathlib.Path(path).read_bytes()
    if len(data) < 64 or data[:6] != b"\x7fELF\x02\x01":
        fail("expected a little-endian ELF64 file")
    header = struct.unpack_from("<16sHHIQQQIHHHHHH", data)
    _, elf_type, machine, _, entry, ph_offset, _, _, eh_size, ph_size, ph_count, *_ = header
    if elf_type != ET_SCE_EXEC or machine != 62 or eh_size != 64 or ph_size != 56:
        fail("wrong ELF type, architecture, or header size")
    if not ph_count or ph_offset + ph_count * ph_size > len(data):
        fail("missing or truncated program headers")

    segments = [struct.unpack_from("<IIQQQQQQ", data, ph_offset + i * ph_size)
                for i in range(ph_count)]
    loads = [p for p in segments if p[0] == PT_LOAD]
    if not loads or min(p[3] for p in loads) != BASE:
        fail("fixed load address is not 0x20000000")
    if not any(p[0] == PT_SCE_PROCPARAM for p in segments):
        fail("missing Prospero process parameters")
    if not any(p[0] == PT_DYNAMIC for p in segments):
        fail("missing dynamic segment")

    ranges = []
    for p in loads:
        _, flags, offset, address, _, file_size, memory_size, alignment = p
        if memory_size < file_size or offset + file_size > len(data):
            fail("truncated or invalid PT_LOAD segment")
        if alignment != PAGE or offset % PAGE != address % PAGE:
            fail("PT_LOAD offset and address do not align to 0x4000")
        ranges.append((address, address + memory_size, flags))
    ranges.sort()
    if any(a[1] > b[0] for a, b in zip(ranges, ranges[1:])):
        fail("PT_LOAD virtual ranges overlap")
    if not any(start <= entry < end and flags & 1 for start, end, flags in ranges):
        fail("entry point is outside executable memory")
    print(f"Native PS5 ELF: {len(loads)} nonoverlapping loads, entry 0x{entry:x}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: validate-native-exec.py <eboot.elf>")
    main(sys.argv[1])
