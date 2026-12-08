#!/usr/bin/env python3
"""Build the ARM64 preparation kit without translating the game."""

import argparse
import hashlib
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "port/animalwell-linux"
PREPARE = SRC / "prepare"
sys.path.insert(0, str(PREPARE))
from build_small_clang import checked_input
from generate_boot_slice import production_native_functions, replacement_map


def run(*args, **kwargs):
    return subprocess.run(args, check=True, **kwargs)


def fetch(directory, url, digest):
    path = directory / url.rsplit("/", 1)[1]
    if not path.exists():
        tmp = path.with_suffix(path.suffix + ".part")
        run("curl", "-fLsS", "--retry", "3", "--max-time", "180", "-o", tmp, url)
        verify(tmp, digest)
        tmp.replace(path)
    verify(path, digest)
    return path


def verify(path, digest):
    with path.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != digest:
            raise ValueError(f"Checksum mismatch for {path}")


def prepare_dependencies(work, downloads):
    if not (work / "zig").is_dir():
        machine = os.uname().machine
        if machine != "x86_64":
            raise ValueError("Building the ARM64 kit requires an x86-64 Linux host")
        archive = fetch(downloads, "https://ziglang.org/download/0.15.2/zig-x86_64-linux-0.15.2.tar.xz",
                        "02aa270f183da276e5b5920b1dac44a63f1a49e55050ebde3aecc9eb82f93239")
        with tarfile.open(archive) as files:
            files.extractall(work, filter="data")
        (work / "zig-x86_64-linux-0.15.2").rename(work / "zig")
    sdk = work / "shader-sdk"
    if not (sdk / ".ready").is_file():
        for line in Path(__file__).with_name("arm64-shader-sdk.sha256").read_text().splitlines():
            digest, path = line.split()
            package = fetch(downloads, "https://ports.ubuntu.com/ubuntu-ports/" + path, digest)
            run("dpkg-deb", "-x", package, sdk)
        (sdk / ".ready").touch()
    capstone = work / "capstone"
    if not (capstone / ".ready").is_file():
        wheel = fetch(downloads,
                      "https://files.pythonhosted.org/packages/45/d9/dbeadb9fcd461e608ce79b1cb647fed6baa812fa6e1c68b0ba5ef81291af/"
                      "capstone-5.0.9-py3-none-manylinux_2_17_aarch64.manylinux2014_aarch64.whl",
                      "41772ad0c71aa5d3e97d541e802593c2e71fb94ac7e20d4202f97ce2a3eb8ed5")
        with ZipFile(wheel) as archive:
            archive.extractall(capstone)
        (capstone / ".ready").touch()
    return work / "zig/zig", sdk, capstone


def compiler_kit(work, downloads, probe):
    kit = probe / "llvm-kit"
    alpine = work / "alpine"
    alpine.mkdir(exist_ok=True)
    for digest, name in [
        ("680a7675677f0e4acc5472ffc6637db89d922a467bc3075ed96347033c879005", "binutils-2.41-r1.apk"),
        ("baf9e548478f298f8fa1f6e5f1f2052467caf029cb41c96d3dd2066946e69669", "jansson-2.14-r4.apk"),
        ("6685d4a557c963a198426edbf9ecc66fa1f12bfe51185df69173984d67bd1b40", "musl-1.2.4_git20230717-r6.apk"),
        ("bf24d3dc0964fe73c2ae534a9de4dfc06474d522c9a1331906d0f97afb29c827", "libgcc-13.2.1_git20231014-r0.apk"),
        ("6d67c4d38a7d5704760fd5247fd148126f84cef0acaacf17be36068abe1c418f", "libstdc++-13.2.1_git20231014-r0.apk"),
        ("cbdda08ba73f314f12b15a3594a2b5b1495d07f0835a235032efd1757bd17288", "zlib-1.3.1-r0.apk"),
        ("2da48feb890443801150c5910e46f6d079c7a7acf0504ef4f79eb6f4a241dba9", "zstd-libs-1.5.5-r8.apk"),
    ]:
        run("tar", "-xzf", checked_input(downloads, name, digest), "--no-same-owner",
            "--warning=no-unknown-keyword", "-C", alpine)
    (kit / "bin").mkdir(parents=True, exist_ok=True)
    shutil.copy2(alpine / "usr/bin/ld.bfd", kit / "bin/ld.bfd")
    (kit / "lib").mkdir(exist_ok=True)
    for name in ("ld-musl-aarch64.so.1", "libgcc_s.so.1", "libz.so.1",
                 "libbfd-2.41.so", "libctf.so.0", "libjansson.so.4",
                 "libsframe.so.1", "libstdc++.so.6", "libzstd.so.1"):
        source = next(path for path in (alpine / "lib" / name, alpine / "usr/lib" / name)
                      if path.is_file())
        target = kit / "lib" / name
        target.unlink(missing_ok=True)
        shutil.copy2(source, target)
    compiler = kit / "bin/clang-17"
    identity = hashlib.sha256()
    for name in ("build_small_clang.py", "small_clang.patch", "small_clang.sha256"):
        identity.update((PREPARE / name).read_bytes())
    compiler_id = identity.hexdigest() + "\n"
    stamp = compiler.with_suffix(".build-id")
    if not compiler.is_file() or not stamp.is_file() or stamp.read_text() != compiler_id:
        with tempfile.TemporaryDirectory(dir=compiler.parent) as temporary:
            pending = Path(temporary) / compiler.name
            run(sys.executable, PREPARE / "build_small_clang.py", pending, "--downloads", downloads)
            pending.replace(compiler)
        stamp.write_text(compiler_id)
    resource = Path(subprocess.check_output(["clang", "-print-resource-dir"], text=True).strip())
    shutil.copytree(resource / "include", kit / "include", dirs_exist_ok=True)


def configure_runtime(work, zig, sdk, capstone, framework, jobs):
    build = work / "runtime"
    boot = work / "empty-boot"
    boot.mkdir(exist_ok=True)
    (boot / "unresolved.c").touch()
    addresses = {line.split()[0] for line in (PREPARE / "translation/ranges.txt").read_text().splitlines()}
    addresses.update(production_native_functions(replacement_map()))
    (boot / "funcs.h").write_text("#pragma once\n" + "".join(
        f"void F_{address}(CPU *c);\n" for address in sorted(addresses)))
    pc = work / "pkgconfig"
    pc.mkdir(exist_ok=True)
    sdl = sdk / "usr"
    for name, version, header, library in [
        ("capstone", "5.0.9", capstone / "capstone/include", capstone / "capstone/lib"),
        ("sdl2", "2.30.0", sdl / "include/SDL2", sdl / "lib/aarch64-linux-gnu"),
        ("glesv2", "3.2", sdl / "include", sdl / "lib/aarch64-linux-gnu"),
    ]:
        link_name = "SDL2" if name == "sdl2" else "GLESv2" if name == "glesv2" else name
        (pc / f"{name}.pc").write_text(
            f"Name: {name}\nDescription: ARM64 {name}\nVersion: {version}\n"
            f"Cflags: -I{header}\nLibs: -L{library} -l{link_name}\n")
    # SDL's generated config header is installed in the multiarch include tree.
    headers = sdl / "include/aarch64-linux-gnu"
    for language, driver in (("cc", "cc"), ("cxx", "c++")):
        wrapper = work / language
        wrapper.write_text("#!/bin/sh\nexec " + shlex.join(
            [str(zig), driver, "-target", "aarch64-linux-gnu.2.28", "-mcpu=baseline",
             "-isystem", str(headers)]) + ' "$@"\n')
        wrapper.chmod(0o755)
    env = {**os.environ, "PKG_CONFIG_LIBDIR": str(pc), "PKG_CONFIG_PATH": ""}
    run("cmake", "-S", SRC, "-B", build, "-G", "Ninja", "-DAW_SHADERS=OFF",
        "-DCMAKE_SYSTEM_NAME=Linux", "-DCMAKE_SYSTEM_PROCESSOR=aarch64",
        "-DCMAKE_LINK_DEPENDS_USE_LINKER=OFF",
        f"-DCMAKE_C_COMPILER={work / 'cc'}", f"-DCMAKE_CXX_COMPILER={work / 'cxx'}",
        "-DCMAKE_BUILD_TYPE=Release", f"-DAW_PRIVATE_BOOT={boot}", f"-DAW_FRAMEWORK={framework}",
        f"-DAW_CROSS_ROOT={sdk}", env=env)
    targets = subprocess.check_output(["ninja", "-C", build, "-t", "targets", "all"], text=True)
    native = [line.split(":")[0] for line in targets.splitlines()
              if line.startswith(("CMakeFiles/aw-boot.dir/runtime/", "CMakeFiles/aw-boot.dir/patches/"))
              and ": " in line and line.split(":")[0].endswith(".o")]
    run("cmake", "--build", build, "--parallel", jobs, "--target",
        "aw-compile", "aw-translate", "libawcore.a", "recovered/libanimalwell-recovered.a", *native)
    return build, native


def build_shader_tool(work, sdk):
    usr = sdk / "usr"
    lib = usr / "lib/aarch64-linux-gnu"
    sources = ["prepare.cpp", "assets.cpp", "hash.cpp", "shaders.cpp", "shader_cleanup.cpp"]
    libraries = ["vkd3d-shader", "spirv-cross-c", "spirv-cross-glsl", "spirv-cross-core",
                 "spirv-cross-hlsl", "spirv-cross-msl", "spirv-cross-reflect",
                 "spirv-cross-cpp", "spirv-cross-util", "SPIRV-Tools-opt", "SPIRV-Tools"]
    run("aarch64-linux-gnu-g++", "-std=c++20", "-O2", "-static", "-s", "-DAW_SHADERS=1",
        "-I", SRC / "include", "-I", usr / "include/vkd3d",
        "-I", usr / "include/spirv_cross", "-I", usr / "include",
        *(PREPARE / source for source in sources), "-Wl,--start-group",
        *(lib / f"lib{name}.a" for name in libraries), "-Wl,--end-group", "-o", work / "aw-prepare")


def stage_linker(work, zig, probe, build, native):
    link = probe / "link"
    lib = link / "lib"
    lib.mkdir(parents=True, exist_ok=True)
    smoke = work / "link-probe.cpp"
    smoke.write_text("int main() { return 0; }\n")
    result = run(zig, "c++", "-target", "aarch64-linux-gnu.2.28", "-fPIE", "-pie",
                 "-v", smoke, "-o", work / "link-probe", capture_output=True, text=True)
    driver = shlex.split(next(line for line in result.stderr.splitlines()
                              if line.startswith("ld.lld ") and "link-probe" in line))
    static = []
    for arg in driver:
        path = Path(arg)
        if path.is_file() and path.name in {"Scrt1.o", "libc.so.6", "libc++.a",
                                          "libc++abi.a", "libunwind.a", "libc_nonshared.a", "libcompiler_rt.a"}:
            shutil.copy2(path, lib / path.name)
            if path.suffix == ".a":
                static.append("link/lib/" + path.name)
    for name in ("crtbeginS.o", "crtendS.o"):
        path = Path(subprocess.check_output(["aarch64-linux-gnu-gcc", f"-print-file-name={name}"],
                                           text=True).strip())
        shutil.copy2(path, lib / name)
    archives = ["libawcore.a", "recovered/libanimalwell-recovered.a"]
    for name in [*native, *archives]:
        destination = link / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(build / name, destination)
    replacements = replacement_map()
    omit = production_native_functions(replacements)
    translated = [line.split()[0] for line in (PREPARE / "translation/ranges.txt").read_text().splitlines()
                  if line.split()[0] not in omit]
    guests = [f"boot_{address}.c.o" for address in translated] + ["boot_dispatch.c.o", "unresolved.c.o"]
    args = ["-m", "aarch64linux", "-pie", "--eh-frame-hdr", "--allow-shlib-undefined",
            "-dynamic-linker", "/lib/ld-linux-aarch64.so.1", "-o", "aw-boot",
            "link/lib/Scrt1.o", "link/lib/crtbeginS.o",
            *(f"--wrap=F_{address}" for address in sorted(replacements["recovered_renderer_wrappers"])),
            *("link/" + name for name in native),
            *("link/CMakeFiles/aw-boot.dir/generated/" + name for name in guests),
            *("link/" + name for name in archives),
            "system:libSDL2-2.0.so.0", "system:libGLESv2.so.2", "--as-needed", "--start-group",
            *static, "system:libm.so.6", "system:libpthread.so.0", "system:libc.so.6",
            "system:libdl.so.2", "--end-group", "link/lib/crtendS.o"]
    (link / "args").write_text(shlex.join(args) + "\n")
    headers = probe / "kit/include/system"
    for variant in ("any-linux-any", "aarch64-linux-any", "generic-glibc", "aarch64-linux-gnu"):
        shutil.copytree(zig.parent / "lib/libc/include" / variant, headers, dirs_exist_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("work", type=Path)
    parser.add_argument("framework", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.output.exists():
        parser.error(f"Output already exists: {args.output}")
    work = args.work.resolve()
    downloads = work / "downloads"
    downloads.mkdir(parents=True, exist_ok=True)
    probe = work / "probe"
    jobs = os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL", "4")
    zig, sdk, capstone = prepare_dependencies(work, downloads)
    compiler_kit(work, downloads, probe)
    build, native = configure_runtime(work, zig, sdk, capstone, args.framework.resolve(), jobs)
    build_shader_tool(work, sdk)
    stage_linker(work, zig, probe, build, native)
    run(sys.executable, SRC / "packaging/build_portmaster.py", "--probe", probe,
        "--framework", args.framework, "--translator", build / "aw-translate",
        "--capstone", capstone / "capstone/lib/libcapstone.so",
        "--capstone-license", capstone / "capstone-5.0.9.dist-info/LICENSE.TXT",
        "--compiler-driver", build / "aw-compile", "--shader-preparer", work / "aw-prepare",
        "--output", args.output)


if __name__ == "__main__":
    main()
