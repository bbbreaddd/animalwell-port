#!/bin/sh
set -eu

if [ "$(id -u)" -ne 0 ]; then
    exec sudo sh "$0" "$@"
fi

apt-get update
apt-get install -y --no-install-recommends \
    ca-certificates curl git python3 cmake ninja-build clang g++ pkg-config \
    binutils binutils-aarch64-linux-gnu g++-aarch64-linux-gnu lld llvm patch unzip libsdl2-dev libgles-dev libvkd3d-dev \
    libspirv-cross-c-shared-dev spirv-tools libcapstone-dev

pkg-config --atleast-version=5 capstone || {
    echo "Capstone 5 or newer is required. Use Debian 13 or newer." >&2
    exit 1
}
