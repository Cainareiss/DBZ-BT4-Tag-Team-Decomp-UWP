import os
import sys
import time

left, right = sys.argv[1:3]
block = 4 * 1024 * 1024
left_size = os.path.getsize(left)
right_size = os.path.getsize(right)
if left_size != right_size:
    raise SystemExit(f"Size mismatch: {left_size} != {right_size}")
checked = 0
started = time.monotonic()
with open(left, "rb", buffering=block) as a, open(right, "rb", buffering=block) as b:
    while True:
        left_chunk = a.read(block)
        right_chunk = b.read(block)
        if left_chunk != right_chunk:
            raise SystemExit(f"Byte mismatch near offset {checked}")
        if not left_chunk:
            break
        checked += len(left_chunk)
        if checked % (1024 * 1024 * 1024) < block:
            elapsed = time.monotonic() - started
            print(f"Compared {checked}/{left_size} bytes in {elapsed:.1f}s", flush=True)
print(f"Images match byte for byte: {checked} bytes", flush=True)