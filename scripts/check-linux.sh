#!/usr/bin/env bash
# Run from any directory; suitable for an Ubuntu desktop or CI.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build_dir="${HOME_BUILD_DIR:-$root/build-linux}"
cmake -S "$root" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DHOME_BUILD_PANEL=ON
cmake --build "$build_dir" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
(cd "$build_dir" && ctest --output-on-failure)
printf '\nBinaries: %s/bin\n' "$build_dir"
