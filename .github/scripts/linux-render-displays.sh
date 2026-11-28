#!/usr/bin/env bash
# Virtual displays for native window and rendering tests on hosted Linux.
set -euo pipefail
sudo apt-get update
sudo apt-get install --yes --no-install-recommends xvfb weston
runtime="$(mktemp -d)"
chmod 700 "$runtime"
Xvfb :99 -screen 0 1920x1080x24 >"$runtime/xvfb.log" 2>&1 &
xpid=$!
XDG_RUNTIME_DIR="$runtime" weston --backend=headless --socket=wayland-tb \
    --idle-time=0 --width=1920 --height=1080 >"$runtime/weston.log" 2>&1 &
wpid=$!
for attempt in {1..100}; do
    if [[ -S /tmp/.X11-unix/X99 && -S "$runtime/wayland-tb" ]]; then
        break
    fi
    if ! kill -0 "$xpid" "$wpid"; then
        cat "$runtime/"*.log
        exit 1
    fi
    sleep 0.1
done
[[ -S /tmp/.X11-unix/X99 && -S "$runtime/wayland-tb" ]]
{
    echo "DISPLAY=:99"
    echo "XDG_RUNTIME_DIR=$runtime"
    echo "WAYLAND_DISPLAY=wayland-tb"
    echo "LIBGL_ALWAYS_SOFTWARE=1"
} >> "$GITHUB_ENV"
