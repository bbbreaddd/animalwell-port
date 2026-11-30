#!/bin/bash
ports="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)" || exit 1
base="$ports/animalwell-dev"
set -euo pipefail
work="$base/handheld"
cd "$work"
exec 9>"$base/launch.lock"
flock -n 9 || { echo 'Animal Well is already running'; exit 1; }
mkdir -p saves-play logs
exec > >(tee logs/play.log) 2>&1
# A launcher is the complete profile boundary, including inherited diagnostics.
for variable in ${!AW_@}; do unset "$variable"; done
# Select compact rendering for gameplay rooms.
export AW_HANDHELD_PROFILE=handheld
if [[ -d "$work/compact-shaders-v1" ]]; then
    (cd "$work/compact-shaders-v1" && sha256sum -c SHA256SUMS)
    export AW_COMPACT_SHADER_DIR="$work/compact-shaders-v1"
fi
export AW_SAVE_DIR="$work/saves-play"
export LD_LIBRARY_PATH="$base/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/var/run}"
export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-alsa}" AUDIODEV="${AUDIODEV:-default}"
unset SDL_GAMECONTROLLER_IGNORE_DEVICES SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT

frontends=()
restore() {
    local status=$?
    trap - EXIT
    if ((${#frontends[@]})); then kill -CONT "${frontends[@]}" 2>/dev/null || true; fi
    exit "$status"
}
trap restore EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
# Resume only frontend processes that this launcher actually stopped.
for pid in $(pgrep -f '^emulationstation( |$)' || true); do
    state=$(awk '/^State:/ {print $2}' "/proc/$pid/status" 2>/dev/null || true)
    if [[ -n "$state" && "$state" != T && "$state" != t ]]; then
        kill -STOP "$pid"
        frontends+=("$pid")
    fi
done
./aw-boot "$base/gamedata/Animal Well.exe" "$work/cache-handheld-v1" 0
