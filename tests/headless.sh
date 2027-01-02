#!/bin/sh
# The window on a real compositor, without touching the desktop: tam-pane runs
# on wlroots' headless backend with a private XDG_RUNTIME_DIR. At two scales
# the window opens, sleeps without waking, and closes.
#
#   tests/headless.sh BIN TAM_PANE
#
# Skipped (not failed) when the tam-pane build is missing.
set -eu
bin=$(realpath "$1")
pane=$2
if [ ! -x "$pane" ]; then
    echo "headless: skipped (no tam-pane build at $pane)"
    exit 0
fi
pane=$(realpath "$pane")

make_ws() {
    ws="$1/ws"
    mkdir -p "$ws/alpha"
    git -C "$ws/alpha" init -q -b dev
    git -C "$ws/alpha" config user.name "Test"
    git -C "$ws/alpha" config user.email "test@example.com"
    printf '# Alpha\n\nHello.\n' > "$ws/alpha/README.md"
    git -C "$ws/alpha" add -- README.md
    git -C "$ws/alpha" commit -q -m "Initial commit"
    printf 'changed\n' >> "$ws/alpha/README.md"
}

one() {
    scale=$1
    dir=$(mktemp -d /tmp/tam-knox-headless.XXXXXX)
    chmod 700 "$dir"
    pid=
    window=
    # shellcheck disable=SC2154
    trap 'status=$?; [ -z "$window" ] || kill "$window" 2>/dev/null || :;
          [ -z "$pid" ] || kill "$pid" 2>/dev/null || :; wait; rm -rf "$dir"; exit $status' EXIT
    mkdir "$dir/config"
    make_ws "$dir"
    printf 'tp.monitor{ output = "HEADLESS-1", mode = "1280x1000@60", position = "0x0", scale = %s }\n' \
        "$scale" > "$dir/pane.lua"
    unset WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY TAM_PANE_SOCKET TAM_PANE_BIN XDG_SESSION_ID TAM_UI
    export XDG_RUNTIME_DIR="$dir" XDG_CONFIG_HOME="$dir/config" XDG_STATE_HOME="$dir"
    export DBUS_SESSION_BUS_ADDRESS="unix:path=$dir/no-bus"
    WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 \
        "$pane" -d -c "$dir/pane.lua" > "$dir/log" 2>&1 &
    pid=$!
    until_true 'ls "$dir"/tam-pane/wayland-*.sock'
    socket=$(ls "$dir"/tam-pane/wayland-*.sock)
    display=${socket##*/}
    WAYLAND_DISPLAY=${display%.sock} HOME="$dir" "$bin" --gui "$dir/ws" 2> "$dir/err" &
    window=$!
    until_true 'grep -q "content visible.*app=org.tamlinux.Knox" "$dir/log"'

    # Idle means not waking at all.
    sleep 1
    before=$(wakes)
    sleep 1.5
    after=$(wakes)
    [ "$before" = "$after" ] || { echo "headless: woke $((after - before)) times while idle"; exit 1; }

    "$pane" msg -S "$socket" dispatch close > /dev/null
    status=0
    wait "$window" || status=$?
    window=
    [ "$status" = 0 ] || { echo "headless: exit status $status"; cat "$dir/err"; exit 1; }
    echo "headless: scale $scale: opened, slept and closed"
}

wakes() { awk '/ctxt_switches/ { n += $2 } END { print n }' "/proc/$window/status"; }

until_true() {
    tries=0
    until eval "$1" > /dev/null 2>&1; do
        tries=$((tries + 1))
        [ "$tries" -lt 200 ] || { echo "headless: never true: $1"; tail -5 "$dir/log"; cat "$dir/err" 2>/dev/null || :; exit 1; }
        sleep 0.05
    done
}

(one 1.0) & first=$!
(one 1.5) & second=$!
bad=0
wait "$first" || bad=1
wait "$second" || bad=1
exit "$bad"
