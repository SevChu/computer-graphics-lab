#!/usr/bin/env bash
set -euo pipefail

task_test=false
case "${1:-}" in
  --test|-Test) task_test=true ;;
  '') ;;
  *) echo "Usage: $0 [--test]" >&2; exit 2 ;;
esac
if [[ $# -gt 1 ]]; then echo "Usage: $0 [--test]" >&2; exit 2; fi
if [[ $(uname -s) != Darwin ]]; then
  echo 'This script builds the macOS Cocoa backend. On Windows, use build.ps1.' >&2
  exit 1
fi
task_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
cd "$task_root"
task_compiler=${CXX:-clang++}
task_sdk=$(xcrun --sdk macosx --show-sdk-path)
task_flags=(-std=c++17 -Wall -Wextra -Wpedantic -g -isysroot "$task_sdk" -I include)
task_sources=(src/rasterize_line.cpp src/rasterize_arc.cpp src/rasterize_stroke.cpp
  src/arc_by_endpoints.cpp src/arc_tool.cpp src/canvas.cpp src/polygon.cpp
  src/scan_convert_polygon.cpp src/scanline_fill.cpp src/clip_line.cpp src/scene.cpp src/document.cpp src/park_animation.cpp)
mkdir -p build/macos
task_objects=()
for task_source in "${task_sources[@]}"; do
  task_object="build/macos/$(basename "${task_source%.cpp}").o"
  "$task_compiler" "${task_flags[@]}" -c "$task_source" -o "$task_object"
  task_objects+=("$task_object")
done
"$task_compiler" "${task_flags[@]}" -c src/main.cpp -o build/macos/main.o
"$task_compiler" "${task_flags[@]}" -fobjc-arc -c src/macos_window.mm -o build/macos/macos_window.o
"$task_compiler" "${task_flags[@]}" "${task_objects[@]}" build/macos/main.o \
  build/macos/macos_window.o -framework Cocoa -framework UniformTypeIdentifiers -o build/graphics_lab
echo "Built: $task_root/build/graphics_lab"

if "$task_test"; then
  # The application test supplies its own window adapter and uses the real main.
  for task_test_file in tests/*_test.cpp; do
    task_name=$(basename "${task_test_file%.cpp}")
    task_test_objects=("${task_objects[@]}")
    if [[ $task_name == application_flow_test ]]; then task_test_objects+=(build/macos/main.o); fi
    "$task_compiler" "${task_flags[@]}" "$task_test_file" "${task_test_objects[@]}" \
      -o "build/$task_name"
    "build/$task_name"
  done
fi
