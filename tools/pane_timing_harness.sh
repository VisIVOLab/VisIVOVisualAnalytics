#!/bin/sh
# Builds tools/pane_timing_harness.cpp against an already built application tree: it
# takes the compile and link lines ninja uses for src/main.cpp and for the application,
# and swaps the harness in for main.cpp, so nothing is compiled twice.
#
#   tools/pane_timing_harness.sh <build dir>          # build/pane_timing_harness
#   VISIVO_PANE_DEBUG=1 QT_QPA_PLATFORM=offscreen \
#       build/pane_timing_harness <backend url> <token> <table path on the backend>
#
# The application must be built first (cmake --build <build dir>). Needs ninja.
set -e
build=${1:?usage: pane_timing_harness.sh <build dir>}
here=$(cd "$(dirname "$0")" && pwd)
cmds=$(mktemp)
ninja -C "$build" -t commands VisIVOVisualAnalytics > "$cmds"
main_o=CMakeFiles/VisIVOVisualAnalytics.dir/src/main.cpp.o

# 1. The harness, compiled as main.cpp is (flags, defines, include paths).
compile=$(grep -- "-o $main_o " "$cmds" | head -n 1 \
    | sed -e "s| -MD -MT [^ ]* -MF [^ ]*||" \
          -e "s|-o $main_o|-o pane_timing_harness.o|" \
          -e "s| -c [^ ]*src/main.cpp| -c $here/pane_timing_harness.cpp|")
(cd "$build" && sh -c "$compile")

# 2. The application's link line with the harness in place of main.cpp.
link=$(grep -- "-o VisIVOVisualAnalytics.app/Contents/MacOS/VisIVOVisualAnalytics" "$cmds" \
    | tail -n 1 \
    | sed -e "s|$main_o|pane_timing_harness.o|" \
          -e "s|-o VisIVOVisualAnalytics.app/Contents/MacOS/VisIVOVisualAnalytics|-o pane_timing_harness|")
(cd "$build" && sh -c "$link")
rm -f "$cmds"
echo "built $build/pane_timing_harness"
