"""Packaging boundaries: no device or game assets are needed."""
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest import mock

SPEC = importlib.util.spec_from_file_location('package_handheld',
    Path(__file__).resolve().parents[1] / 'packaging/package_handheld.py')
PACKAGE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PACKAGE)


class PackageTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.binary = self.root / 'game'
        elf = bytearray(64)
        elf[:7] = b'\x7fELF\x02\x01\x01'
        struct.pack_into('<HH', elf, 16, 2, 183)
        self.binary.write_bytes(elf + b'handheld-profile-v1' +
                                PACKAGE.GLOBAL_MARKER.encode() +
                                PACKAGE.COMPACT_MARKER.encode())
        self.cache = self.root / 'canonical'
        self.cache.mkdir()
        names = {f'{i}.bin' for i in range(676)}
        names |= {f'{i}.{ext}' for i in (*range(543, 588), 628)
                  for ext in ('glsl', 'bindings')}
        for name in names:
            (self.cache / name).write_text(name)
        (self.cache / '544.glsl').write_text('#ifdef AW_FINITE_FIELD\n#endif\n')
        (self.cache / '628.glsl').write_text('uniform float aw_clip_y;\n')
        self.refresh_cache()
        self.output = self.root / 'ports'
        self.materials = self.root / 'materials'
        self.materials.mkdir()
        for name in PACKAGE.COMPACT_FILES:
            (self.materials / name).write_text('#version 310 es\nvoid main() {}\n')

    def refresh_cache(self):
        records = {p.name: PACKAGE.digest(p) for p in self.cache.iterdir()
                   if p.name != 'recovered-cache.json'}
        (self.cache / 'recovered-cache.json').write_text(json.dumps({
            'schema': 'animalwell-recovered-shader-cache-v1',
            'executable_sha256': PACKAGE.EXE_SHA, 'files': records}))

    def stage(self, **kwargs):
        kwargs.setdefault('compact_shaders', self.materials)
        return PACKAGE.stage(self.binary, self.cache, self.output, **kwargs)

    def test_rejects_first_room_only_binary(self):
        data = self.binary.read_bytes()
        self.binary.write_bytes(data.replace(PACKAGE.GLOBAL_MARKER.encode(), b''))
        with self.assertRaisesRegex(ValueError, 'handheld-global-v1'):
            self.stage()
        self.assertFalse(self.output.exists())

    def test_gamewide_upgrade_keeps_prior_release_backup_and_saves(self):
        target = self.stage()
        (target / 'saves-play/slot').write_bytes(b'v4-progress')
        previous = self.binary.read_bytes().replace(PACKAGE.GLOBAL_MARKER.encode(), b'')
        (target / 'aw-boot').write_bytes(previous)
        current_launcher = self.output / PACKAGE.LAUNCHER
        launcher_contents = current_launcher.read_bytes()
        self.stage(upgrade=True)
        self.assertTrue(current_launcher.is_file())
        backups = list(target.parent.glob('handheld-backup-*'))
        self.assertEqual(len(backups), 1)
        self.assertEqual((backups[0] / PACKAGE.LAUNCHER).read_bytes(), launcher_contents)
        self.assertEqual((backups[0] / 'handheld/aw-boot').read_bytes(), previous)
        self.assertEqual((target / 'saves-play/slot').read_bytes(), b'v4-progress')
        self.assertEqual((backups[0] / 'handheld/saves-play/slot').read_bytes(), b'v4-progress')

    def test_isolated_profile_and_explicit_save_seed(self):
        existing = self.output / 'animalwell-dev/canonical'
        existing.mkdir(parents=True)
        (existing / 'save.bin').write_bytes(b'original')
        target = self.stage()
        self.assertEqual(list((target / 'saves-play').iterdir()), [])
        self.assertEqual((existing / 'save.bin').read_bytes(), b'original')
        self.assertFalse((target / 'Animal Well.exe').exists())
        self.assertEqual((target / 'cache-handheld-v1/544.glsl').read_bytes(),
                         (self.cache / '544.glsl').read_bytes())
        manifest = json.loads((target / 'package-manifest.json').read_text())
        self.assertEqual(manifest['supported_exe_sha256'], PACKAGE.EXE_SHA)
        self.assertEqual(manifest['files']['aw-boot']['sha256'], PACKAGE.digest(self.binary))

    def test_upgrade_requires_flag_and_preserves_profile_saves(self):
        target = self.stage()
        (target / 'saves-play/slot').write_text('progress')
        with self.assertRaises(ValueError):
            self.stage()
        self.stage(upgrade=True)
        self.assertEqual((target / 'saves-play/slot').read_text(), 'progress')
        backups = list(target.parent.glob('handheld-backup-*'))
        self.assertEqual(len(backups), 1)
        self.assertEqual((backups[0] / 'handheld/saves-play/slot').read_text(), 'progress')

    def test_corrupt_cache_leaves_existing_install_untouched(self):
        target = self.stage()
        before = (target / 'package-manifest.json').read_bytes()
        (self.cache / '3.bin').write_bytes(b'bad')
        with self.assertRaisesRegex(ValueError, 'integrity'):
            self.stage(upgrade=True)
        self.assertEqual((target / 'package-manifest.json').read_bytes(), before)
        self.assertEqual(list(target.parent.glob('handheld-backup-*')), [])

    def test_rejects_wrong_architecture(self):
        self.binary.write_bytes(b'not an ELF')
        with self.assertRaisesRegex(ValueError, 'AArch64'):
            self.stage()

    def test_rejects_binary_without_profile(self):
        self.binary.write_bytes(self.binary.read_bytes().replace(b'handheld-profile-v1', b''))
        with self.assertRaisesRegex(ValueError, 'profile marker'):
            self.stage()
        self.assertFalse(self.output.exists())

    def test_rejects_fixture_binary(self):
        with self.binary.open('ab') as stream:
            stream.write(b'AW_FIXTURE_TRACE')
        with self.assertRaisesRegex(ValueError, 'Fixture'):
            self.stage()

    def test_rejects_cache_traversal_and_symlinks(self):
        metadata_path = self.cache / 'recovered-cache.json'
        metadata = json.loads(metadata_path.read_text())
        metadata['files']['../escape'] = '0' * 64
        metadata_path.write_text(json.dumps(metadata))
        with self.assertRaises(ValueError):
            self.stage()
        self.refresh_cache()
        (self.cache / '0.bin').unlink()
        (self.cache / '0.bin').symlink_to(self.binary)
        with self.assertRaisesRegex(ValueError, 'regular'):
            self.stage()

    def test_prepared_manifest_and_unsupported_exe(self):
        (self.cache / 'recovered-cache.json').unlink()
        for shader in (*range(543, 588), 628):
            (self.cache / f'{shader}.spv').write_bytes(b'SPIRV')
        rows = ['animalwell-cache ' + PACKAGE.CACHE_VERSION]
        for path in sorted(self.cache.iterdir()):
            rows.append(f'{path.name} {path.stat().st_size} {PACKAGE.digest(path)}')
        (self.cache / 'manifest.txt').write_text('\n'.join(rows) + '\n')
        PACKAGE.validate_cache(self.cache)
        wrong_exe = self.root / 'wrong.exe'
        wrong_exe.write_bytes(b'unsupported')
        with self.assertRaisesRegex(ValueError, 'Unsupported'):
            self.stage(exe=wrong_exe)
        self.assertFalse(self.output.exists())

    def test_explicit_seed_copies_without_changing_source(self):
        seed = self.root / 'seed'
        seed.mkdir()
        (seed / 'slot').write_text('old progress')
        target = self.stage(saves=seed)
        self.assertEqual((target / 'saves-play/slot').read_text(), 'old progress')
        self.assertEqual((seed / 'slot').read_text(), 'old progress')

    def test_compact_materials_are_separate_and_hash_manifest_matches(self):
        materials = self.materials
        cache_hashes = {p.name: PACKAGE.digest(p) for p in self.cache.iterdir()}
        target = self.stage(compact_shaders=materials)
        bundled = target / PACKAGE.COMPACT_DIRECTORY
        self.assertEqual({p.name for p in bundled.iterdir()}, PACKAGE.COMPACT_FILES | {'SHA256SUMS'})
        records = dict(line.split('  ', 1)[::-1]
                       for line in (bundled / 'SHA256SUMS').read_text().splitlines())
        self.assertEqual(set(records), PACKAGE.COMPACT_FILES)
        for name in PACKAGE.COMPACT_FILES:
            self.assertEqual(records[name], PACKAGE.digest(materials / name))
            self.assertEqual((bundled / name).read_bytes(), (materials / name).read_bytes())
        self.assertEqual(cache_hashes, {p.name: PACKAGE.digest(p) for p in self.cache.iterdir()})
        manifest = json.loads((target / 'package-manifest.json').read_text())
        self.assertEqual(manifest['renderer_marker'], PACKAGE.GLOBAL_MARKER)
        self.assertEqual(manifest['rendering_scope'], 'normal-scenes-game-wide')
        self.assertFalse(manifest['universal_60_fps_claimed'])
        self.assertEqual(manifest['compact_materials']['directory'], PACKAGE.COMPACT_DIRECTORY)

    def test_compact_marker_and_material_argument_must_match(self):
        materials = self.materials
        with self.assertRaisesRegex(ValueError, 'requires --compact-shaders'):
            self.stage(compact_shaders=None)
        self.binary.write_bytes(self.binary.read_bytes().replace(PACKAGE.COMPACT_MARKER.encode(), b''))
        with self.assertRaisesRegex(ValueError, 'renderer marker'):
            self.stage(compact_shaders=materials)
        self.assertFalse(self.output.exists())

    def test_material_missing_file_upgrade_preserves_existing_profile_and_saves(self):
        target = self.stage()
        (target / 'saves-play/slot').write_text('progress')
        old_manifest = (target / 'package-manifest.json').read_bytes()
        materials = self.materials
        (materials / '585.frag.glsl').unlink()
        with self.assertRaisesRegex(ValueError, 'allowlist'):
            self.stage(compact_shaders=materials, upgrade=True)
        self.assertEqual((target / 'saves-play/slot').read_text(), 'progress')
        self.assertEqual((target / 'package-manifest.json').read_bytes(), old_manifest)
        self.assertEqual(list(target.parent.glob('handheld-backup-*')), [])

    def test_material_extra_file_symlink_and_invalid_source_are_rejected(self):
        materials = self.materials
        extra = materials / '584.frag.glsl'
        extra.write_text('unexpected')
        with self.assertRaisesRegex(ValueError, 'allowlist'):
            self.stage(compact_shaders=materials)
        extra.unlink()
        shader = materials / '585.frag.glsl'
        shader.unlink()
        shader.symlink_to(materials / '543.frag.glsl')
        with self.assertRaisesRegex(ValueError, 'regular'):
            self.stage(compact_shaders=materials)
        shader.unlink()
        shader.write_text('not GLSL')
        with self.assertRaisesRegex(ValueError, 'GLSL'):
            self.stage(compact_shaders=materials)
        self.assertFalse(self.output.exists())

    def test_compact_upgrade_backs_up_materials_and_keeps_profile_saves(self):
        materials = self.materials
        target = self.stage(compact_shaders=materials)
        (target / 'saves-play/slot').write_text('profile progress')
        old_shader = (target / PACKAGE.COMPACT_DIRECTORY / '585.frag.glsl').read_bytes()
        (materials / '585.frag.glsl').write_text('#version 310 es\nvoid main() {} // next material\n')
        self.stage(compact_shaders=materials, upgrade=True)
        self.assertEqual((target / 'saves-play/slot').read_text(), 'profile progress')
        backup = next(target.parent.glob('handheld-backup-*'))
        self.assertEqual((backup / 'handheld' / PACKAGE.COMPACT_DIRECTORY / '585.frag.glsl').read_bytes(), old_shader)
        self.assertNotEqual((target / PACKAGE.COMPACT_DIRECTORY / '585.frag.glsl').read_bytes(), old_shader)

    def test_corrupt_staged_copy_is_not_published(self):
        target = self.stage()
        original_manifest = (target / 'package-manifest.json').read_bytes()
        copyfile = PACKAGE.shutil.copyfile

        def corrupt_one_file(source, destination, *args, **kwargs):
            result = copyfile(source, destination, *args, **kwargs)
            if Path(destination).name == '0.bin':
                Path(destination).write_bytes(b'corrupt staged bytes')
            return result

        with mock.patch.object(PACKAGE.shutil, 'copyfile', side_effect=corrupt_one_file):
            with self.assertRaisesRegex(ValueError, 'integrity'):
                self.stage(upgrade=True)
        self.assertEqual((target / 'package-manifest.json').read_bytes(), original_manifest)
        self.assertEqual(list(target.parent.glob('handheld-backup-*')), [])
        self.assertEqual((self.cache / '0.bin').read_text(), '0.bin')

    def test_staging_cannot_write_into_canonical_cache(self):
        with self.assertRaisesRegex(ValueError, 'input cache/material'):
            PACKAGE.stage(self.binary, self.cache, self.cache, compact_shaders=self.materials)
        self.assertFalse((self.cache / 'animalwell-dev').exists())


if __name__ == '__main__':
    unittest.main()
