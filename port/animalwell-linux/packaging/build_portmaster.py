#!/usr/bin/env python3
"""Build the Animal Well PortMaster ZIP, or stage a private test installation."""
import argparse
import hashlib
import json
import re
import shutil
from pathlib import Path
import shlex
import subprocess
import tempfile
import sys
from zipfile import ZIP_DEFLATED, ZipFile

from package_handheld import SOURCE, digest, validate_compact_shaders

sys.path.insert(0, str(SOURCE))
from prepare.generate_boot_slice import production_native_functions, replacement_map

PORTMASTER = SOURCE / "packaging/portmaster"
PORT_LAUNCHER = "Animal Well.sh"


def add_metadata(game, min_glibc):
    metadata = json.loads((PORTMASTER / "port.json").read_text())
    metadata["attr"]["min_glibc"] = min_glibc
    (game / "port.json").write_text(json.dumps(metadata, indent=2) + "\n")
    for name in ("README.md", "gameinfo.xml", "screenshot.png"):
        copy(PORTMASTER / name, game / name)


def write_zip(staging, output):
    paths = sorted(staging.rglob('*'))
    names = [path.relative_to(staging).as_posix() for path in paths]
    if len({name.casefold() for name in names}) != len(names):
        raise ValueError('Archive paths collide on case-insensitive filesystems')
    destination = output.open('xb')
    try:
        with destination, ZipFile(destination, 'w', ZIP_DEFLATED,
                                  compresslevel=9) as archive:
            for path, name in zip(paths, names):
                archive.write(path, name)
    except (Exception, KeyboardInterrupt):
        output.unlink()
        raise

def copy(source, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, destination)


def strip_debug_files(directory, strip):
    for path in directory.rglob("*"):
        if not path.is_file() or path.is_symlink():
            continue
        with path.open("rb") as stream:
            magic = stream.read(8)
        if magic.startswith(b"\x7fELF") or magic == b"!<arch>\n":
            subprocess.run([strip, "--strip-debug", path], check=True)


def glibc_versions(binary, *, definitions=False):
    report = subprocess.check_output(["readelf", "--version-info", binary], text=True)
    marker = "Version definition section" if definitions else "Version needs section"
    section = report.partition(marker)[2]
    if definitions:
        section = section.partition("Version needs section")[0]
    return {tuple(map(int, version.split(".")))
            for version in re.findall(r"Name: GLIBC_([0-9.]+)", section)}


def stage_toolchain(probe, destination, compiler=None):
    llvm = probe / "llvm-kit"
    compiler = compiler or llvm / "bin/clang-17"
    linker = llvm / "bin/ld.bfd"
    copy(compiler, destination / "bin/clang-17")
    copy(linker, destination / "bin/ld.bfd")
    shutil.copytree(llvm / "include", destination / "include")
    # These unused kernel headers contain distinct entries that collide on exFAT.
    shutil.copytree(probe / "kit/include/system", destination / "include/system",
                    ignore=shutil.ignore_patterns("netfilter*"))
    def library(name):
        for directory in (llvm / "lib", probe / "root/lib", probe / "root/usr/lib"):
            candidate = directory / name
            if candidate.is_file():
                return candidate
        raise FileNotFoundError(name)

    libraries = {"ld-musl-aarch64.so.1", "libc.musl-aarch64.so.1"}
    pending = [compiler, linker]
    pending.append(llvm / "lib/ld-musl-aarch64.so.1")
    while pending:
        binary = pending.pop()
        entries = subprocess.check_output(["readelf", "-d", binary], text=True)
        for line in entries.splitlines():
            if "(NEEDED)" not in line:
                continue
            name = line.split("[", 1)[1].split("]", 1)[0]
            if name not in libraries:
                libraries.add(name)
                pending.append(library(name))
    for name in sorted(libraries):
        source = library("ld-musl-aarch64.so.1" if name == "libc.musl-aarch64.so.1" else name)
        copy(source, destination / "lib" / name)


def stage_linker_inputs(probe, destination):
    args = probe / "link/args"
    system_libraries = {
        "libSDL2.so": "libSDL2-2.0.so.0",
        "libGLESv2.so": "libGLESv2.so.2",
        "libld.so.2": "ld-linux-aarch64.so.1",
        **{f"lib{name}.so.{version}": f"lib{name}.so.{version}"
           for name, version in (("c", 6), ("m", 6), ("pthread", 0),
                                 ("dl", 2), ("rt", 1), ("util", 1), ("resolv", 2))},
    }
    # Generated boot objects remain in the argument list as placeholders.
    # aw-compile replaces them with objects produced from the player's EXE.
    arguments = shlex.split(args.read_text())
    selected = []
    for index, argument in enumerate(arguments):
        if not argument.startswith("link/"):
            continue
        relative = Path(argument).relative_to("link")
        if relative.parts[0] == "lib":
            if relative.name in system_libraries:
                arguments[index] = "system:" + system_libraries[relative.name]
            elif relative.suffix in {".a", ".o"}:
                copy(probe / argument, destination / relative)
            else:
                raise ValueError(f"Unexpected system linker input: {relative}")
            continue
        if relative.parts[:2] == ("CMakeFiles", "aw-boot.dir"):
            generated = re.fullmatch(r"boot_([0-9a-f]+)\.c\.o", relative.name)
            if generated:
                selected.append(generated[1])
                continue
            if relative.name == "unresolved.c.o" or relative.name == "boot_dispatch.c.o":
                continue
            if len(relative.parts) < 4 or relative.parts[2] not in {"runtime", "patches"}:
                raise ValueError(f"Unexpected linker input: {relative}")
        elif relative.parts[0] not in {"recovered", "libawcore.a"}:
            raise ValueError(f"Unexpected linker input: {relative}")
        copy(probe / argument, destination / relative)
    if any("\n" in argument or "\r" in argument for argument in arguments):
        raise ValueError("Linker arguments cannot contain line breaks")
    (destination / "args").write_text("\n".join(arguments) + "\n")

    return selected, {arg.removeprefix("--wrap=F_") for arg in arguments if arg.startswith("--wrap=F_")}


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv and argv[0] == "stage":
        from package_handheld import main as stage_main
        return stage_main(argv[1:], prog="build_portmaster.py stage")

    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("probe", "framework", "translator", "capstone", "capstone-license",
                 "compiler-driver", "shader-preparer"):
        parser.add_argument(f"--{name}", required=True, type=Path)
    parser.add_argument("--output", type=Path, default=SOURCE.parents[1] / "dist/animalwell.zip")
    parser.add_argument("--compiler", type=Path,
                        help="ARM64 object-only Clang built by prepare/build_small_clang.py")
    parser.add_argument("--compact-shaders", type=Path, default=SOURCE / "patches/shaders/handheld")
    args = parser.parse_args(argv)
    if args.output.exists() or args.output.suffix.lower() != ".zip":
        parser.error("Choose a new .zip output path")
    strip = shutil.which("llvm-strip")
    if strip is None:
        parser.error("Install llvm-strip to build the PortMaster ZIP")
    estimates = (SOURCE / "include/x86_estimates.h").read_bytes()
    if estimates not in args.translator.read_bytes():
        parser.error("Rebuild aw-translate with the current x86 estimate helpers")
    semantics = (SOURCE / "include/x86_semantics.h").read_bytes()
    if semantics not in args.translator.read_bytes():
        parser.error("Rebuild aw-translate with the current x86 instruction helpers")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    baseline = max(glibc_versions(args.probe / "link/lib/libc.so.6", definitions=True))
    min_glibc = ".".join(map(str, baseline))
    with tempfile.TemporaryDirectory(prefix="aw-portmaster-") as temporary:
        staging = Path(temporary)
        game = staging / "animalwell"
        kit = game / "kit"
        (game / "gamedata").mkdir(parents=True)
        add_metadata(game, min_glibc=min_glibc)
        copy(PORTMASTER / PORT_LAUNCHER, staging / PORT_LAUNCHER)
        for source in (PORTMASTER / "animalwell/kit").glob("*"):
            if source.is_file():
                copy(source, kit / source.name)
        replacements = replacement_map()
        native = production_native_functions(replacements)
        (kit / "native-functions.txt").write_text("\n".join(sorted(native)) + "\n")
        copy(args.framework / "runtime/cpu.h", kit / "cpu.h")
        copy(SOURCE / "include/x86_estimates.h", kit / "x86_estimates.h")
        copy(SOURCE / "include/x86_semantics.h", kit / "x86_semantics.h")
        copy(args.framework / "LICENSE", game / "licenses/recomp-framework.txt")
        for name in ("LICENSE", "editor-LICENSE"):
            copy(SOURCE / "third_party" / name, game / "licenses" / name)
        copy(args.shader_preparer, kit / "aw-prepare")
        copy(args.compiler_driver, kit / "aw-compile")
        copy(args.translator, kit / "aw-translate")
        copy(args.capstone, kit / "libcapstone.so.5")
        copy(args.capstone_license, game / "licenses/capstone.txt")
        for binary in (kit / "aw-compile", kit / "aw-prepare", kit / "aw-translate", kit / "libcapstone.so.5"):
            header = subprocess.check_output(["readelf", "-h", binary], text=True)
            if not any(line.split(":")[-1].strip() == "AArch64" for line in header.splitlines()):
                raise ValueError(f"{binary.relative_to(kit)} must be an ARM64 binary")
            required = max(glibc_versions(binary), default=())
            if required > baseline:
                raise ValueError(f"{binary.relative_to(kit)} exceeds the glibc {min_glibc} baseline")
        stage_toolchain(args.probe, kit / "toolchain", args.compiler)
        selected, wrappers = stage_linker_inputs(args.probe, kit / "link")
        if (not selected or len(set(selected)) != len(selected) or set(selected) & native
                or wrappers != set(replacements["recovered_renderer_wrappers"])
                or not wrappers.issubset(selected)):
            raise ValueError("Linker inputs do not match the current boot slice")
        translation = SOURCE / "prepare/translation"
        ranges = dict(line.split() for line in (translation / "ranges.txt").read_text().splitlines())
        missing = set(selected) - ranges.keys()
        if missing:
            raise ValueError(f"Missing translation ranges for: {', '.join(sorted(missing))}")
        (kit / "ranges.txt").write_text("".join(f"{address} {ranges[address]}\n"
                                               for address in sorted(selected)))
        copy(translation / "metadata.txt", kit / "metadata.txt")
        for name in validate_compact_shaders(args.compact_shaders):
            copy(args.compact_shaders / name, kit / "compact-shaders" / name)
        # Keep the executable tools as supplied. Only strip inputs to the game linker.
        strip_debug_files(kit / "link", strip)
        cache_id = hashlib.sha256()
        for path in sorted(kit.rglob("*")):
            if path.is_file():
                cache_id.update(path.relative_to(kit).as_posix().encode() + b"\0")
                cache_id.update(bytes.fromhex(digest(path)))
        (kit / "cache-id").write_text(cache_id.hexdigest() + "\n")
        write_zip(staging, args.output)
    print(args.output)


if __name__ == "__main__":
    main()
