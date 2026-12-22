#!/bin/sh
# Runs a command on a desktop that nobody sees: tests/desktop.sh ctest --test-dir build
# Needs Xvfb. KK_DESKTOP=wayland uses Weston instead.
set -eu
dir=$(mktemp -d)
trap 'kill $desk 2>/dev/null || true; wait 2>/dev/null || true; rm -rf "$dir"' EXIT
export XDG_RUNTIME_DIR="$dir"
chmod 700 "$dir"
unset DISPLAY WAYLAND_DISPLAY HYPRLAND_INSTANCE_SIGNATURE
if [ "${KK_DESKTOP:-x11}" = wayland ]; then
    weston --backend=headless-backend.so --width=3000 --height=1600 --socket=kk-test --idle-time=0 >"$dir/log" 2>&1 &
    desk=$!
    export WAYLAND_DISPLAY=kk-test SDL_VIDEO_DRIVER=wayland
    ready="$dir/kk-test"
else
    Xvfb -displayfd 3 -screen 0 3000x1600x24 -nolisten tcp 3>"$dir/display" >"$dir/log" 2>&1 &
    desk=$!
    ready="$dir/display"
fi
for _ in $(seq 50); do
    [ -s "$ready" ] || [ -S "$ready" ] && break
    sleep 0.1
done
[ -n "${WAYLAND_DISPLAY:-}" ] || export DISPLAY=":$(cat "$dir/display")"
"$@"
