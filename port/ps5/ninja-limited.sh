#!/usr/bin/env bash
set -euo pipefail
exec "$(command -v ninja)" -j "${BUILD_JOBS:-2}" "$@"
