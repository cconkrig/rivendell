#!/bin/sh
set -eu
source_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build_dir=/tmp/rivendell-timed-pad-standalone
output_dir=${1:?Specify a screenshot output directory}
mkdir -p "$build_dir" "$output_dir"
c++ -std=c++11 -fPIC -I"$source_dir/lib" \
  "$source_dir/tests/timed_pad_test.cpp" "$source_dir/lib/rdtimedpad.cpp" \
  $(pkg-config --cflags --libs Qt5Core) -o "$build_dir/timed_pad_test"
"$build_dir/timed_pad_test"
moc "$source_dir/lib/rdtimedpaddialog.h" -o "$build_dir/moc_rdtimedpaddialog.cpp"
c++ -std=c++11 -fPIC -I"$source_dir/lib" \
  "$source_dir/tests/timed_pad_editor_preview.cpp" \
  "$source_dir/lib/rdtimedpaddialog.cpp" "$source_dir/lib/rdtimedpad.cpp" \
  "$build_dir/moc_rdtimedpaddialog.cpp" \
  $(pkg-config --cflags --libs Qt5Widgets) -o "$build_dir/editor_preview"
QT_QPA_PLATFORM=offscreen "$build_dir/editor_preview" "$output_dir"
