#!/bin/bash
set -Eeuo pipefail
cd -- "$(dirname -- "$0")"
kit="$PWD"
exe="$1"
destination="$2"
same_cache_id() {
    [[ -s cache-id && -f "$1" && -r "$1" ]] &&
        [[ "$(<cache-id)" == "$(<"$1")" ]]
}
ready() {
    [[ -s cache-id && -x "$destination/aw-boot" && -d "$destination/cache" ]] &&
        same_cache_id "$destination/build-id"
}
if [[ "$exe" == --ready ]]; then
    ready
    exit
fi
exec 9>"${destination%/*}/launch.lock"
if ! flock -n 9; then
    echo 'Animal Well preparation is already running.'
    exit 1
fi
if [[ ! -s cache-id ]]; then
    echo 'The preparation kit is incomplete. Reinstall the Animal Well ZIP.'
    exit 1
fi
# Reuse an existing install when it was made with the same kit.
legacy="${destination%/*}/local-v2"
if [[ ! -e "$destination" && -x "$legacy/aw-boot" && -d "$legacy/cache" ]] &&
    same_cache_id "$legacy/ready"; then
    mv -T -- "$legacy" "$destination"
fi
if [[ ! -e "$destination/build-id" && -x "$destination/aw-boot" && -d "$destination/cache" ]] &&
    same_cache_id "$destination/ready"; then
    mv -- "$destination/ready" "$destination/build-id"
fi

remove_build_tools() {
    # The launcher still uses the readiness marker and compact shaders.
    if ! rm -rf -- aw-compile aw-prepare aw-translate cpu.h x86_estimates.h x86_semantics.h libcapstone.so.5 link metadata.txt \
        native-functions.txt ranges.txt toolchain; then
        echo 'The game is ready, but some preparation files could not be removed.' >&2
    fi
}
if ready; then
    remove_build_tools
    exit 0
fi
echo 'Preparing Animal Well. The first launch takes several minutes.'

stage="$(mktemp -d "${destination}.stage-XXXXXX")"
work=
cleanup() {
    if [[ -n "$work" ]]; then rm -rf -- "$work"; fi
    rm -rf -- "$stage"
}
trap cleanup EXIT
if [[ -d /dev/shm && -w /dev/shm ]] && [[ "$(df -Pk /dev/shm | awk 'NR == 2 {print $4}')" -ge 131072 ]]; then
    work="$(mktemp -d /dev/shm/aw-portmaster-XXXXXX)"
else
    work="$(mktemp -d "$stage/build-XXXXXX")"
fi
printf 'Step 1 of 4: Translating game functions\n'
chmod +x aw-translate
LD_LIBRARY_PATH="$kit${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    ./aw-translate "$exe" ranges.txt metadata.txt "$work/translated"
printf 'Step 2 of 4: Generating shaders\n'
chmod +x aw-prepare
./aw-prepare "$exe" "$stage/cache" --shaders-only
printf 'Step 3 of 4: Compiling game code\n'
chmod +x aw-compile toolchain/lib/ld-musl-aarch64.so.1
./aw-compile "$kit" "$work"
printf 'Step 4 of 4: Installing the prepared game\n'
cp "$work/aw-boot" "$stage/aw-boot"
chmod +x "$stage/aw-boot"
rm -rf -- "$work"
work=
cp cache-id "$stage/build-id"

previous=
if [[ -e "$destination" || -L "$destination" ]]; then
    previous="$(mktemp -d "${destination}.previous-XXXXXX")"
    mv -T -- "$destination" "$previous/install"
fi
if ! mv -T -- "$stage" "$destination"; then
    if [[ -n "$previous" ]]; then mv -T -- "$previous/install" "$destination"; fi
    exit 1
fi
if [[ -n "$previous" ]]; then rm -rf -- "$previous"; fi
remove_build_tools
