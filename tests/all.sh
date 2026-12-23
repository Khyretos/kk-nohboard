#!/bin/sh
# Runs all tests on hidden desktops and tells how much of the code they go through. Fails below 85%.
#   cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DKK_COVERAGE=ON && cmake --build build && tests/all.sh build
set -eu
here=$(cd "$(dirname "$0")" && pwd)
build=$(cd "${1:-build}" && pwd)
find "$build" -name '*.gcda' -delete
"$here/desktop.sh" ctest --test-dir "$build" --output-on-failure
# Plain Wayland, for what is different there.
KK_DESKTOP=wayland "$here/desktop.sh" "$build/kk-ui-tests" -tc='key prompts*,settings: every*,the keyboard window*,when the keys*,the right button*,the keyboard can be hidden*'
"$here/coverage.py" "$build" --min 85
