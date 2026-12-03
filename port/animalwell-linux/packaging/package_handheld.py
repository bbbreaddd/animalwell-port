"""Stage a private handheld installation without changing the canonical game."""
import argparse
import hashlib
import json
import re
from pathlib import Path
import shutil
import struct
import tempfile
from datetime import datetime, timezone

EXE_SHA = '783ce715d09ada0faf116c5130bf768dcb3777624206d42c5ae3e6d115c84346'
CACHE_VERSION = EXE_SHA + '-v5-gles310'
PROFILE = 'handheld-v1'
COMPACT_MARKER = 'handheld-compact-v1'
GLOBAL_MARKER = 'handheld-global-v1'
COMPACT_DIRECTORY = 'compact-shaders-v1'
COMPACT_FILES = {f'{asset}.frag.glsl' for asset in (543, 544, 567, 576, 585)}
SOURCE = Path(__file__).resolve().parents[1]
LAUNCHER = 'Animal Well (Local).sh'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def regular(path):
    if path.is_symlink() or not path.is_file():
        raise ValueError(f'Required regular file: {path}')


def validate_binary(path):
    regular(path)
    data = path.read_bytes()
    if (len(data) < 64 or data[:7] != b'\x7fELF\x02\x01\x01'
            or struct.unpack_from('<H', data, 16)[0] not in (2, 3)
            or struct.unpack_from('<H', data, 18)[0] != 183):
        raise ValueError('The game must be a little-endian ELF64 AArch64 executable')
    if b'handheld-profile-v1' not in data:
        raise ValueError('Executable does not contain the handheld profile marker')
    # The public fixture deliberately embeds these runtime switches. Never ship it.
    if any(marker in data for marker in (b'AW_FIXTURE_TRACE', b'AW_FIXTURE_QUALITY',
                                         b'AW_VALIDATION_QUALITY')):
        raise ValueError('Fixture/validation executable cannot be packaged for play')
    return data


def validate_cache(path):
    expected = {f'{i}.bin' for i in range(676)}
    expected |= {f'{i}.{ext}' for i in (*range(543, 588), 628)
                 for ext in ('glsl', 'bindings')}
    recovered = path / 'recovered-cache.json'
    if recovered.exists():
        regular(recovered)
        metadata = json.loads(recovered.read_text())
        if (metadata.get('schema') != 'animalwell-recovered-shader-cache-v1'
                or metadata.get('executable_sha256') != EXE_SHA):
            raise ValueError('Recovered cache identity does not match the supported EXE')
        records = metadata.get('files', {})
        if set(records) != expected:
            raise ValueError('Incomplete recovered shader/asset cache')
        for name, checksum in records.items():
            regular(path / name)
            if digest(path / name) != checksum:
                raise ValueError(f'Cache integrity failure: {name}')
        files = expected | {'recovered-cache.json'}
    else:
        regular(path / 'manifest.txt')
        lines = (path / 'manifest.txt').read_text().splitlines()
        if not lines or lines[0] != 'animalwell-cache ' + CACHE_VERSION:
            raise ValueError('Expected the supported EXE canonical GLES 3.1 cache')
        expected |= {f'{i}.spv' for i in (*range(543, 588), 628)}
        seen = set()
        for line in lines[1:]:
            fields = line.split()
            if len(fields) != 3:
                raise ValueError('Malformed cache manifest entry')
            name, length, checksum = fields
            if name not in expected or name in seen:
                raise ValueError(f'Unexpected or duplicate cache entry: {name}')
            entry = path / name
            regular(entry)
            if entry.stat().st_size != int(length) or digest(entry) != checksum:
                raise ValueError(f'Cache integrity failure: {name}')
            seen.add(name)
        if seen != expected:
            raise ValueError('Incomplete canonical shader/asset cache')
        files = expected | {'manifest.txt'}
    if '#ifdef AW_FINITE_FIELD' not in (path / '544.glsl').read_text():
        raise ValueError('Cache must contain the readable finite-field shader')
    if 'aw_clip_y' not in (path / '628.glsl').read_text():
        raise ValueError('Cache lacks the native vertex origin convention')
    return sorted(files)


def validate_compact_shaders(path):
    if path.is_symlink() or not path.is_dir():
        raise ValueError('Compact shaders must be a regular directory')
    names = {entry.name for entry in path.iterdir()}
    if names != COMPACT_FILES:
        missing, extra = sorted(COMPACT_FILES - names), sorted(names - COMPACT_FILES)
        raise ValueError(f'Compact shader allowlist mismatch: missing={missing}, unexpected={extra}')
    for name in sorted(names):
        regular(path / name)
        text = (path / name).read_text()
        if not re.search(r'^\s*#version\s+310\s+es\b', text) or not re.search(r'\bvoid\s+main\s*\(', text):
            raise ValueError(f'Invalid compact GLSL source: {name}')
    return sorted(COMPACT_FILES)


def stage(binary, cache, output, exe=None, saves=None, upgrade=False, compact_shaders=None):
    binary, cache, output = map(Path, (binary, cache, output))
    data = validate_binary(binary)
    if GLOBAL_MARKER.encode() not in data:
        raise ValueError('Staging requires the handheld-global-v1 renderer marker')
    if COMPACT_MARKER.encode() not in data:
        raise ValueError('Game-wide renderer requires the compact renderer marker')
    if compact_shaders is None:
        raise ValueError('Compact renderer executable requires --compact-shaders')
    compact_shaders = Path(compact_shaders)
    material_files = validate_compact_shaders(compact_shaders)
    files = validate_cache(cache)
    destination = output.resolve()
    profile_destination = destination / 'animalwell-dev/handheld'
    for source in (cache, compact_shaders):
        source = source.resolve()
        if (destination == source or source in destination.parents or
                profile_destination == source or profile_destination in source.parents):
            raise ValueError('Staging must not modify or replace an input cache/material directory')
    if exe is not None:
        regular(Path(exe))
        if digest(Path(exe)) != EXE_SHA:
            raise ValueError('Unsupported Animal Well.exe SHA256')
    if saves is not None:
        saves = Path(saves)
        if not saves.is_dir() or saves.is_symlink():
            raise ValueError('Save seed must be a directory')
        if any(p.is_symlink() for p in saves.rglob('*')):
            raise ValueError('Save seed cannot contain symbolic links')
    output.mkdir(parents=True, exist_ok=True)
    base = output / 'animalwell-dev'
    if base.is_symlink() or output.is_symlink():
        raise ValueError('Staging destination cannot be a symbolic link')
    base.mkdir(exist_ok=True)
    target, launcher = base / 'handheld', output / LAUNCHER
    if (target.exists() or launcher.exists()) and not upgrade:
        raise ValueError('Profile already exists; use --upgrade-profile to back it up')
    if target.is_symlink() or launcher.is_symlink():
        raise ValueError('Existing profile cannot be a symbolic link')
    if (launcher.exists() and not launcher.is_file()):
        raise ValueError('Existing launcher is not a regular file')
    if target.exists() and not target.is_dir():
        raise ValueError('Existing profile is not a directory')
    # Build everything before moving an existing profile out of the way.
    with tempfile.TemporaryDirectory(prefix='.handheld-', dir=output) as temporary:
        prepared = Path(temporary) / 'handheld'
        prepared.mkdir()
        shutil.copyfile(binary, prepared / 'aw-boot')
        (prepared / 'aw-boot').chmod(0o755)
        materials_out = prepared / COMPACT_DIRECTORY
        materials_out.mkdir()
        records = []
        for name in material_files:
            shutil.copyfile(compact_shaders / name, materials_out / name)
            records.append(f'{digest(materials_out / name)}  {name}\n')
        (materials_out / 'SHA256SUMS').write_text(''.join(records))
        cache_out = prepared / ('cache-' + PROFILE)
        cache_out.mkdir()
        for name in files:
            shutil.copyfile(cache / name, cache_out / name)
        validate_cache(cache_out)
        # On upgrade, preserve this profile's saves unless an explicit seed was supplied.
        seed = saves if saves is not None else (target / 'saves-play' if target.exists() else None)
        if seed is not None and seed.exists():
            if seed.is_symlink() or any(p.is_symlink() for p in seed.rglob('*')):
                raise ValueError('Existing profile saves cannot contain symbolic links')
            shutil.copytree(seed, prepared / 'saves-play')
        else:
            (prepared / 'saves-play').mkdir()
        (prepared / 'logs').mkdir()
        inventory = {str(p.relative_to(prepared)): {'sha256': digest(p), 'size': p.stat().st_size}
                     for p in sorted(prepared.rglob('*')) if p.is_file()}
        manifest = {'profile': PROFILE, 'supported_exe_sha256': EXE_SHA,
                    'exe_included': False, 'files': inventory,
                    'renderer_marker': GLOBAL_MARKER,
                    'rendering_scope': 'normal-scenes-game-wide',
                    'universal_60_fps_claimed': False,
                    'compact_materials': {'profile': COMPACT_MARKER, 'directory': COMPACT_DIRECTORY,
                                          'sha256_manifest': 'SHA256SUMS'},
                    'launcher_sha256': digest(SOURCE / 'packaging' / LAUNCHER)}
        (prepared / 'package-manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
        staged_launcher = Path(temporary) / LAUNCHER
        shutil.copyfile(SOURCE / 'packaging' / LAUNCHER, staged_launcher)
        staged_launcher.chmod(0o755)
        backup = None
        if target.exists() or launcher.exists():
            stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S.%fZ')
            backup = base / ('handheld-backup-' + stamp)
            backup.mkdir()
        try:
            if backup is not None:
                if target.exists():
                    target.rename(backup / 'handheld')
                if launcher.exists():
                    launcher.rename(backup / LAUNCHER)
            prepared.rename(target)
            staged_launcher.rename(launcher)
        except OSError:
            # Recover the previous installation if either publication step fails.
            if target.exists() and not prepared.exists():
                shutil.rmtree(target)
            if backup is not None:
                if (backup / 'handheld').exists():
                    (backup / 'handheld').rename(target)
                saved_launcher = backup / LAUNCHER
                if saved_launcher.exists():
                    saved_launcher.rename(launcher)
            raise
    return target


def main(argv=None, *, prog=None):
    parser = argparse.ArgumentParser(prog=prog, description=__doc__)
    parser.add_argument('--binary', required=True, type=Path)
    parser.add_argument('--cache', required=True, type=Path,
                        help='Canonical readable cache with manifest.txt or recovered-cache.json')
    parser.add_argument('--output', required=True, type=Path, help='Private ports staging directory')
    parser.add_argument('--exe', type=Path, help='Validate this EXE; it is never copied')
    parser.add_argument('--seed-saves', type=Path, help='Explicitly copy these saves into the profile')
    parser.add_argument('--upgrade-profile', action='store_true')
    parser.add_argument('--compact-shaders', type=Path, required=True,
                        help='Compact material directory for the supplied binary')
    args = parser.parse_args(argv)
    try:
        print(stage(args.binary, args.cache, args.output, args.exe,
                    args.seed_saves, args.upgrade_profile, args.compact_shaders))
    except (OSError, ValueError) as error:
        parser.exit(1, f'Packaging failed: {error}\n')


if __name__ == '__main__':
    main()
