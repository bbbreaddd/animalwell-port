#!/usr/bin/env python3
"""Prepare a separate native renderer cache using all 46 shader sources."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import tempfile

SUPPORTED_SHA256 = '783ce715d09ada0faf116c5130bf768dcb3777624206d42c5ae3e6d115c84346'

SHADER_ROOT = Path(__file__).resolve().parents[1] / 'patches' / 'shaders' / 'recovered'
EXPECTED = set(range(543, 588)) | {628}


def catalog():
    data = json.loads((SHADER_ROOT / 'catalog.json').read_text())
    entries = data['shaders']
    ids = [entry['asset'] for entry in entries]
    if set(ids) != EXPECTED or len(ids) != len(EXPECTED):
        raise ValueError('Catalog must cover each of the 46 embedded shaders exactly once')
    sources = [entry['source'] for entry in entries]
    actual = {str(Path('shaders') / path.relative_to(SHADER_ROOT))
              for path in SHADER_ROOT.rglob('*.glsl')}
    if len(set(sources)) != 46 or set(sources) != actual:
        raise ValueError('Missing, duplicate, or uncatalogued shader source')
    for entry in entries:
        path = Path(entry['source'])
        stage = 'vertex' if entry['asset'] == 628 else 'fragment'
        if (entry['stage'] != stage or int(path.name.split('.')[0]) != entry['asset']
                or path.suffix != '.glsl' or path.parts[0] != 'shaders'
                or ('vert' if stage == 'vertex' else 'frag') != path.name.split('.')[1]):
            raise ValueError(f'Invalid shader identity: {entry}')
        if entry['suite'] not in data['suites']:
            raise ValueError(f'Missing GPU suite: {entry}')
    return data

TEXTURES = dict(background_tiles=0, background_normals=8, visibility=4, lighting_mask=1,
    foreground_lights=7, separated_lights=9, source_texture=0, atlas_texture=0,
    foreground=2, scene_texture=0, velocity_texture=0, dye_texture=1,
    boundary_texture=6, sprite_texture=0, pressure_texture=1, divergence_texture=2,
    source_dimensions=0, midground=5, inversion_mask=1, environment_texture=0,
    shadow_mask=1, uv_mask=3, uv_light=0, map_texture=0, map_overlay=1)
OVERRIDES = {(554, 'background_tiles'): 3, (553, 'separated_lights'): 0,
             (561, 'dye_texture'): 0, (573, 'scene_texture'): 2, (583, 'scene_texture'): 2}
SAMPLERS = {(569, 'source_dimensions'): 0, (569, 'source_texture'): 1,
            (571, 'source_dimensions'): 0, (571, 'source_texture'): 1,
            (577, 'scene_texture'): 0, (577, 'environment_texture'): 1}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def adapt(asset, source, metadata):
    rows = metadata.splitlines()
    if not rows or rows[0] != 'aw-bindings-v1':
        raise ValueError('Invalid reference bindings')
    ubos, samplers = [], set()
    for row in rows[1:]:
        fields = row.split()
        if fields[0] == 'ubo' and len(fields) == 4:
            ubos.append(tuple(map(int, fields[1:])))
        elif fields[0] == 'sampler' and len(fields) == 4:
            samplers.add(tuple(map(int, fields[1:3])))
        else:
            raise ValueError('Invalid reference binding row')
    declarations = re.findall(r'layout\([^)]*binding\s*=\s*(\d+)[^)]*\)\s*uniform\s*\w+\s*\{([^}]+)\}', source)
    actual = {}
    for binding, body in declarations:
        member = re.fullmatch(r'\s*(?:i?vec4)\s+\w+(?:\[(\d+)\])?;\s*', body)
        if not member or int(binding) in actual:
            raise ValueError(f'Unsupported or duplicate UBO declaration for shader {asset}')
        actual[int(binding)] = 16 * int(member[1] or 1)
    expected = {(1 if asset == 587 else binding): (register, size)
                for register, binding, size in ubos}
    if set(actual) != set(expected) or any(actual[b] != expected[b][1] for b in actual):
        raise ValueError(f'Shader {asset} recovered UBO layout differs from original metadata')
    output = ['aw-bindings-v1']
    for binding in sorted(actual):
        output.append(f'ubo {expected[binding][0]} {binding} {actual[binding]}')
    mapped = set()
    for declaration in re.findall(r'uniform\s+(?:highp\s+)?sampler2D\s+([^;]+);', source):
        for name in map(str.strip, declaration.split(',')):
            texture = OVERRIDES.get((asset, name), TEXTURES.get(name))
            candidates = {sampler for slot, sampler in samplers if slot == texture}
            sampler = SAMPLERS.get((asset, name))
            if sampler is None and len(candidates) == 1:
                sampler = next(iter(candidates))
            if texture is None or sampler not in candidates:
                raise ValueError(f'Unresolved shader {asset} sampler {name}')
            mapped.add((texture, sampler))
            output.append(f'sampler {texture} {sampler} {name}')
    if mapped != samplers:
        raise ValueError(f'Shader {asset} sampler coverage differs from original metadata')
    source = re.sub(r'\bclip_y\b', 'aw_clip_y', source)
    source = re.sub(r'\bfragment_y\b', 'aw_fragment_y', source)
    return source, '\n'.join(output) + '\n'


def reference_files(directory, executable_hash, asset_ids=range(676)):
    manifest = (directory / 'manifest.txt').read_text().splitlines()
    expected_header = f'animalwell-cache {executable_hash}-v5-gles310'
    if not manifest or manifest[0] != expected_header:
        raise ValueError('Reference cache identity does not match supported executable and version')
    keep = {f'{i}.bin' for i in asset_ids} | {f'{i}.bindings' for i in EXPECTED}
    records = {}
    seen = set()
    for row in manifest[1:]:
        name, size, sha256 = row.split()
        if Path(name).name != name or name in seen:
            raise ValueError('Invalid reference cache manifest path')
        data = (directory / name).read_bytes()
        if len(data) != int(size) or digest(data) != sha256:
            raise ValueError(f'Reference cache integrity failed: {name}')
        seen.add(name)
        if name in keep:
            records[name] = data
    expected = {f'{i}.bin' for i in range(676)}
    for i in set(range(543, 588)) | {628}:
        expected.update(f'{i}.{suffix}' for suffix in ('glsl', 'spv', 'bindings'))
    if seen != expected:
        raise ValueError('Reference cache manifest does not cover the complete asset/shader corpus')
    return records


def write_shader_pairs(stage, bindings):
    stage.mkdir()
    sources = {}
    files = {}
    for entry in catalog()['shaders']:
        asset = entry['asset']
        source = (SHADER_ROOT / Path(entry['source']).relative_to('shaders')).read_bytes()
        glsl, metadata = adapt(asset, source.decode(), bindings[asset])
        sources[str(asset)] = dict(path=entry['source'], sha256=digest(source))
        for suffix, text in (('glsl', glsl), ('bindings', metadata)):
            name = f'{asset}.{suffix}'
            data = text.encode()
            (stage / name).write_bytes(data)
            files[name] = digest(data)
    return sources, files


def write_recovered_cache(output, executable_hash, manifest, bindings, assets):
    if output.exists() or output.is_symlink():
        raise ValueError('Choose a new output directory; caches are immutable verification inputs')
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=output.name + '-', dir=output.parent) as temporary:
        stage = Path(temporary) / 'cache'
        sources, files = write_shader_pairs(stage, bindings)
        for name, data in assets:
            (stage / name).write_bytes(data)
            files[name] = digest(data)
        report = dict(schema='animalwell-recovered-shader-cache-v1', executable_sha256=executable_hash,
            reference_manifest_sha256=digest(manifest), sources=sources, files=files,
            adaptations=['clip_y/fragment_y controls renamed for native renderer',
                         'sampler metadata maps descriptive names to original texture/sampler registers',
                         'shader587 logical b2 uses recovered binding1'])
        (stage / 'recovered-cache.json').write_text(json.dumps(report, indent=2) + '\n')
        stage.rename(output)
    print(f'Prepared 676 decoded assets and 46 recovered shaders: {output}')


def prepare(exe, reference, output):
    with exe.open('rb') as source:
        executable_hash = hashlib.file_digest(source, 'sha256').hexdigest()
    if executable_hash != SUPPORTED_SHA256:
        raise ValueError('Unsupported executable SHA-256')
    reference, output = reference.resolve(), output.resolve()
    if output == reference or reference in output.parents or output in reference.parents:
        raise ValueError('Recovered output must be separate from the reference cache')
    records = reference_files(reference, executable_hash)
    bindings = {asset: records[f'{asset}.bindings'].decode() for asset in EXPECTED}
    assets = ((name, data) for name, data in records.items() if name.endswith('.bin'))
    write_recovered_cache(output, executable_hash, (reference / 'manifest.txt').read_bytes(),
                          bindings, assets)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--reference-cache', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    prepare(args.exe, args.reference_cache, args.output)


if __name__ == '__main__':
    main()
