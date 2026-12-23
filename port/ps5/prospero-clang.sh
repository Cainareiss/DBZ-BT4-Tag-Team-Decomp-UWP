#!/bin/sh
# Clang frontend for the public Prospero payload SDK.
set -eu

sdk=${PS5_PAYLOAD_SDK:-}
if [ -z "$sdk" ] || [ ! -d "$sdk/target/include" ]; then
    echo "PS5_PAYLOAD_SDK must point to the initialized public PS5 payload SDK" >&2
    exit 2
fi

compiler=${PS5_CLANG:-clang}
for arg in "$@"; do
    case "$arg" in
        *.cc|*.cpp|*.cxx) compiler=${PS5_CXX:-clang++} ;;
    esac
done

exec "$compiler" \
    -target x86_64-sie-ps5 \
    -fvisibility-nodllstorageclass=default \
    -isysroot "$sdk" \
    -isystem "$sdk/target/include/c++/v1" \
    -isystem "$sdk/target/include" \
    -fno-stack-protector -fno-plt -femulated-tls \
    -msse2 -mfpmath=sse \
    -DBT4_PS5_BUILD=1 \
    "$@"
