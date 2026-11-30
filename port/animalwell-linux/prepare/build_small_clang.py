"""Build the ARM64 musl, object-only Clang 17 for the first-launch kit."""

import argparse
import hashlib
import os
import shutil
import subprocess
import tempfile
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
ALPINE = "https://dl-cdn.alpinelinux.org/alpine/v3.19/main/aarch64/"
LLVM = "https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-17.0.5/clang/tools/driver/"


def verify(path, expected):
    with path.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != expected:
            raise ValueError(f"Checksum mismatch for {path.name}")


def checked_input(downloads, name, expected):
    path = downloads / name
    if not path.is_file():
        origin = ALPINE if name.endswith(".apk") else LLVM
        with tempfile.TemporaryDirectory(dir=downloads) as stage:
            fetched = Path(stage) / name
            with urllib.request.urlopen(origin + name, timeout=60) as response, fetched.open("wb") as out:
                shutil.copyfileobj(response, out)
            verify(fetched, expected)
            fetched.replace(path)
    verify(path, expected)
    return path


def run(*args, cwd=None, stdin=None):
    subprocess.run(args, check=True, cwd=cwd, stdin=stdin)


def build(work, downloads):
    sdk = work / "sdk"
    sdk.mkdir()
    for line in HERE.joinpath("small_clang.sha256").read_text().splitlines():
        expected, name = line.split()
        path = checked_input(downloads, name, expected)
        if name.endswith(".apk"):
            run("tar", "-xzf", path, "--no-same-owner", "--warning=no-unknown-keyword", "-C", sdk)
        else:
            shutil.copyfile(path, work / "cc1_main.cpp")
    with HERE.joinpath("small_clang.patch").open("rb") as patch:
        run("patch", "--batch", "cc1_main.cpp", cwd=work, stdin=patch)

    usr = sdk / "usr"
    cpp = usr / "include/c++/13.2.1"
    llvm = usr / "lib/llvm17"
    gcc = usr / "lib/gcc/aarch64-alpine-linux-musl/13.2.1"
    clang = os.environ.get("CLANGXX", "clang++")
    resource = Path(subprocess.check_output([clang, "-print-resource-dir"], text=True).strip())
    run(clang, "--target=aarch64-linux-musl", "-nostdinc",
        "-isystem", cpp, "-isystem", cpp / "aarch64-alpine-linux-musl",
        "-isystem", llvm / "include", "-isystem", resource / "include",
        "-isystem", usr / "include", f"-ffile-prefix-map={sdk}=/aw-clang-sdk",
        "-O2", "-fPIC", "-ffunction-sections", "-fdata-sections", "-std=c++17",
        "-c", "cc1_main.cpp", "-o", "cc1_main.o", cwd=work)

    def library(name):
        for directory in (sdk / "lib", usr / "lib"):
            if (directory / name).is_file():
                return directory / name
        raise FileNotFoundError(name)

    # The bundled musl loader supports packed relative relocations.
    binary = work / "clang-17"
    run(os.environ.get("LLD", "ld.lld"), "-m", "aarch64linux", "-pie",
        "--gc-sections", "--pack-dyn-relocs=relr", "--as-needed",
        "--dynamic-linker", "/lib/ld-musl-aarch64.so.1", "-o", binary,
        usr / "lib/Scrt1.o", usr / "lib/crti.o", gcc / "crtbeginS.o", "cc1_main.o",
        "--start-group", *sorted((llvm / "lib").glob("libclang*.a")),
        *sorted((llvm / "lib").glob("libLLVM*.a")), gcc / "libgcc.a", "--end-group",
        *(library(name) for name in ("libz.so.1", "libzstd.so.1", "libstdc++.so.6",
                                     "libgcc_s.so.1", "ld-musl-aarch64.so.1")),
        gcc / "crtendS.o", usr / "lib/crtn.o", cwd=work)
    run("aarch64-linux-gnu-strip", "--strip-all", binary)
    return binary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--downloads", type=Path, default=Path.home() / ".cache/aw-small-clang")
    args = parser.parse_args()
    if args.output.exists():
        parser.error("Choose a new output path")
    args.downloads.mkdir(parents=True, exist_ok=True)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="aw-small-clang-") as temporary:
        shutil.copy2(build(Path(temporary), args.downloads), args.output)
    print(f"{args.output}: {args.output.stat().st_size:,} bytes")


if __name__ == "__main__":
    main()
