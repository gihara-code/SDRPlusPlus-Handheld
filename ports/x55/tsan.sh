#!/usr/bin/env bash
# DSP-04: the IQ buffer start/stop stress under ThreadSanitizer, natively on the PC.
set -euo pipefail
SRC="$(cd "$(dirname "$0")/../.." && pwd)"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
clang++ -std=c++17 -O1 -g -fsanitize=thread -pthread -I"$SRC/ports/x55/host-stubs" -I"$SRC/core/src" \
  "$SRC/ports/x55/test_iq_buffer.cpp" -o "$OUT/iq-buffer"
TSAN_OPTIONS="halt_on_error=0 exitcode=66" timeout 900 "$OUT/iq-buffer"
