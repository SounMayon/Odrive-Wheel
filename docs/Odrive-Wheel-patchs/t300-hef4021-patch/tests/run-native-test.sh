#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CXX="${CXX:-c++}"
OUT1="${TMPDIR:-/tmp}/test_t300_decode"
OUT2="${TMPDIR:-/tmp}/test_t300_driver_native"

"$CXX" -std=c++17 -Wall -Wextra -Werror \
  -I "$ROOT/files/Odrive-Wheel/inc" \
  "$ROOT/tests/test_t300_decode.cpp" \
  -o "$OUT1"
"$OUT1"

"$CXX" -std=c++17 -Wall -Wextra -Werror \
  -I "$ROOT/tests/stubs" \
  -I "$ROOT/files/Odrive-Wheel/inc" \
  "$ROOT/files/Odrive-Wheel/src/t300_buttons.cpp" \
  "$ROOT/tests/test_t300_driver_native.cpp" \
  -o "$OUT2"
"$OUT2"
