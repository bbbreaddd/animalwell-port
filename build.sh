#!/usr/bin/env bash
set -euo pipefail

root="$(cd -- "$(dirname -- "$0")" && pwd)"
src="$root/port/animalwell-linux"
build_root="${AW_BUILD_ROOT:-$root/build}"
output=
usage() {
    cat <<'HELP'
Usage:
  ./build.sh "/path/to/Animal Well.exe"
  ./build.sh --portmaster [output.zip]

See README.md for dependencies.
HELP
}

if [[ ${1:-} == --help || ${1:-} == -h ]]; then
    usage
    exit 0
fi
if [[ ${1:-} == --portmaster ]]; then
    shift
    [[ $# -le 1 ]] || { usage >&2; exit 2; }
    output="${1:-$root/dist/animalwell.zip}"
else
    [[ $# == 1 && -f "$1" ]] || { usage >&2; exit 2; }
fi

revision=d519b5a748e94e620880a4de8efe5979ef7c7018
framework="${AW_FRAMEWORK:-$build_root/framework}"
if [[ ! -e "$framework" ]]; then
    mkdir -p "$(dirname -- "$framework")"
    git clone https://github.com/NightSightProductions/Recomp-Framework.git "$framework"
    git -C "$framework" checkout --detach "$revision"
fi
if [[ "$(git -C "$framework" rev-parse HEAD)" != "$revision" ]]; then
    echo "Recomp-Framework must be checked out at $revision: $framework" >&2
    exit 1
fi

if [[ -n ${output:-} ]]; then
    exec python3 "$root/tools/build-portmaster.py" "$build_root/portmaster" "$framework" "$output"
fi

exe="$(realpath -- "$1")"
build="$build_root/desktop"
mkdir -p "$build"
cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
jobs="${CMAKE_BUILD_PARALLEL_LEVEL:-4}"
cmake --build "$build" --parallel "$jobs" --target aw-translate aw-compile aw-prepare
generated="$(mktemp -d "$build/.generate.XXXXXX")"
trap 'rm -rf -- "$generated"' EXIT
"$build/aw-translate" "$exe" "$src/prepare/translation/ranges.txt" \
    "$src/prepare/translation/metadata.txt" "$generated/translated"
python3 "$src/prepare/generate_boot_slice.py" "$build/aw-compile" \
    "$framework" "$generated/translated" "$build/boot"
"$build/aw-prepare" "$exe" "$generated/shaders" --shaders-only
cmake -S "$src" -B "$build" -DAW_FRAMEWORK="$framework" -DAW_PRIVATE_BOOT="$build/boot"
cmake --build "$build" --parallel "$jobs" --target aw-boot
mkdir -p "$build/shaders"
cp "$generated/shaders/"* "$build/shaders/"
printf '\nRun from the repository root:\n'
printf 'AW_SAVE_DIR=%q AW_HANDHELD_PROFILE=handheld AW_COMPACT_SHADER_DIR=%q %q %q %q\n' \
    "$build/saves" "$src/patches/shaders/handheld" "$build/aw-boot" "$exe" "$build/shaders"
