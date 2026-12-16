#!/usr/bin/env bash
set -euo pipefail

image=$(realpath "${1:?Usage: test-appimage.sh APPIMAGE}")
scratch=$(mktemp -d)
compositor=
trap 'if [[ -n $compositor ]]; then kill "$compositor" 2>/dev/null || true; wait "$compositor" 2>/dev/null || true; fi; rm -rf "$scratch"' EXIT

export APPIMAGE_EXTRACT_AND_RUN=1
export XDG_RUNTIME_DIR="$scratch/runtime"
mkdir -m 700 "$XDG_RUNTIME_DIR"
unset PARLA_RPC_SERVER
smoke() {
    local backend=$1
    shift
    export COSMOE_BACKEND="$backend"
    export DC_ACCOUNTS_PATH="$scratch/accounts-$backend"
    export PARLA_SMOKE_MARKER="$scratch/ready-$backend"
    timeout 60 "$@" "$image" --smoke-test
    grep -Fx 'GUI and Chatmail handshake OK' "$PARLA_SMOKE_MARKER"
}

smoke x11 env -u WAYLAND_DISPLAY xvfb-run -a -s '-screen 0 1280x800x24'
socket=wayland-parla
weston --backend=headless-backend.so --socket="$socket" --idle-time=0 > "$scratch/weston.log" 2>&1 &
compositor=$!
for ((attempt=0; attempt<100; attempt++)); do
    [[ ! -S "$XDG_RUNTIME_DIR/$socket" ]] || break
    kill -0 "$compositor" 2>/dev/null || break
    sleep .1
done
if [[ ! -S "$XDG_RUNTIME_DIR/$socket" ]]; then
    cat "$scratch/weston.log" >&2
    exit 1
fi
smoke wayland env -u DISPLAY WAYLAND_DISPLAY="$socket"
