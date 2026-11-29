#!/usr/bin/env bash
set -euo pipefail
REPO_ROOT="${1:-$PWD}"
if [[ -f "$REPO_ROOT/Odrive-Wheel/src/t300_buttons.cpp" ]]; then
  PROJECT="$REPO_ROOT/Odrive-Wheel"
elif [[ -f "$REPO_ROOT/src/t300_buttons.cpp" ]]; then
  PROJECT="$REPO_ROOT"
else
  echo "Cannot find Odrive-Wheel/src/t300_buttons.cpp under $REPO_ROOT" >&2
  exit 2
fi
HERE="$(cd "$(dirname "$0")" && pwd)"
CXX="${CXX:-g++}"
"$CXX" -std=c++17 -Wall -Wextra -Werror -I "$PROJECT/inc" \
  "$HERE/test_t300_decode.cpp" -o /tmp/test_t300_decode_repo
/tmp/test_t300_decode_repo
"$CXX" -std=c++17 -Wall -Wextra -Werror -I "$HERE/stubs" -I "$PROJECT/inc" \
  "$PROJECT/src/t300_buttons.cpp" "$HERE/test_t300_driver_native.cpp" \
  -o /tmp/test_t300_driver_repo
/tmp/test_t300_driver_repo
