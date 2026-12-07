#!/usr/bin/env python3
"""Adapt the pinned RADV link helper to LLVM resource layouts used by Fedora."""
import pathlib
import sys

path = pathlib.Path(sys.argv[1])
text = path.read_text()
upstream = '    builtins="$("$compiler" --print-resource-dir)/lib/linux/libclang_rt.builtins-x86_64.a"\n'
portable = '''    local resource_dir
    resource_dir="$($compiler --print-resource-dir)"
    builtins="$resource_dir/lib/linux/libclang_rt.builtins-x86_64.a"
    if [[ ! -f $builtins ]]; then
        for candidate in "$resource_dir"/lib/*/libclang_rt.builtins*.a; do
            [[ -f $candidate ]] || continue
            builtins=$candidate
            break
        done
    fi
'''
if portable in text:
    raise SystemExit(0)
if upstream not in text:
    raise SystemExit(f"unrecognized RADV link helper: {path}")
path.write_text(text.replace(upstream, portable, 1))
