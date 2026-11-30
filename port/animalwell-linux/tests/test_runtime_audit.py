"""Synthetic regression cases for inventory extraction and strict audit failures."""
import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'prepare'))
from runtime_inventory import build_inventory
from audit_runtime import audit


def inventory():
    return dict(schema=2, translated_functions=['14010'], native_replacements=['14020'],
                linker_wrappers=['14030'], unimplemented_functions=[], unimplemented_imports=[],
                boundaries=[], native_dependency_errors=[], unresolved_indirect_edges=[], limits=[])


class AuditTests(unittest.TestCase):
    def test_import_gap_fails_even_without_direct_function_gap(self):
        value = inventory()
        value['unimplemented_imports'] = ['I_windows_Foo']
        value['boundaries'] = [dict(id='unresolved_import:I_windows_Foo',
                                   reachable_from_roots=False, callers=['14010'])]
        result = audit(value, {'boundaries': {}})
        self.assertFalse(result['passed'])
        self.assertEqual(len(result['unexplained_boundaries']), 1)

    def test_unexplained_instruction_trap_fails(self):
        value = inventory()
        value['boundaries'] = [dict(id='bad_insn:14010', reachable_from_roots=True)]
        result = audit(value, {'boundaries': {}})
        self.assertFalse(result['passed'])
        self.assertEqual(result['unexplained_boundaries'][0]['id'], 'bad_insn:14010')

    def test_documented_boundary_and_stale_or_changed_exemptions(self):
        value = inventory()
        value['boundaries'] = [dict(id='bad_jump:14010', reachable_from_roots=True, targets=['14011'])]
        exemption = dict(reason='Invalid target guard', evidence='Synthetic jump metadata',
                         targets=['14011'], allow_reachable=True)
        self.assertTrue(audit(value, {'boundaries': {'bad_jump:14010': exemption}})['passed'])
        for changed in ({**exemption, 'targets': []}, {**exemption, 'evidence': ''},
                        {**exemption, 'allow_reachable': False}):
            self.assertFalse(audit(value, {'boundaries': {'bad_jump:14010': changed}})['passed'])
        result = audit(inventory(), {'boundaries': {'bad_jump:14010': exemption}})
        self.assertEqual(result['stale_exemptions'], ['bad_jump:14010'])

    def test_missing_boundary_record_and_missing_native_symbol(self):
        value = inventory()
        value['unimplemented_functions'] = [dict(address='14040')]
        result = audit(value, {'boundaries': {}}, symbols={'F_14020'})
        self.assertFalse(result['passed'])
        self.assertEqual(result['missing_boundary_records'], ['missing_function:14040'])
        self.assertEqual(result['native_symbols_missing_from_binary'], ['__wrap_F_14030'])
        result = audit(inventory(), {'boundaries': {}}, symbols={'__wrap_F_14030'})
        self.assertEqual(result['native_symbols_missing_from_binary'], ['F_14020'])

    def test_callback_and_dependency_errors_fail(self):
        result = audit(inventory(), {'boundaries': {}}, published={0x40, 0x48}, handled={0x40})
        self.assertEqual(result['unhandled_published_callbacks'], ['0x48'])
        self.assertFalse(result['passed'])
        value = inventory()
        value['native_dependency_errors'] = ['Undeclared callback']
        self.assertFalse(audit(value, {'boundaries': {}})['passed'])

    def test_inventory_follows_native_arrays_callbacks_and_traps(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for directory in ('prepare/translation', 'patches', 'runtime', 'boot'):
                (root / directory).mkdir(parents=True)
            (root / 'prepare/translation/metadata.txt').write_text(
                'function 1400026b0\nfunction 14020\nfunction 14030\nfunction 14040\n'
                'jump 1400026b1 1400026b2,1400026b3\n')
            (root / 'runtime/native.c').write_text(
                'void F_14020(CPU *c) { gfn f[] = {F_14030}; f[0](c); I_windows_Native(c); }\n')
            dependencies = dict(native_sources={'runtime/native.c': dict(targets=['14040'],
                                 reason='Data-dependent native dependency')},
                                dispatch_sources={}, callbacks=[dict(function='1400026b0',
                                target='14040', kind='thread_entry', instruction='1400026b4',
                                registration='14020', evidence='Synthetic registration')])
            (root / 'runtime/wrapper.c').write_text(
                'void __wrap_F_1400026b0(CPU *c) { __real_F_1400026b0(c); }\n')
            dependencies['native_sources']['runtime/wrapper.c'] = dict(targets=[], reason='Translated fallback')
            manifest = root / 'patches/runtime_dependencies.json'
            manifest.write_text(json.dumps(dependencies))
            boot = root / 'boot'
            (boot / 'boot_1400026b0.c').write_text(
                'void F_1400026b0(CPU *c) {\n'
                'L_1400026b0: c->r8 = (uint64_t)((0x30ull + 0x14010ull));\n'
                'L_1400026b1: bad_jump(c, target, 0x1400026b1ull);\n'
                'L_1400026b4: F_14020(c); I_windows_Foo(c);\n'
                'L_1400026b5: call_ind(c, c->rax);\n'
                'L_1400026b6: bad_insn(c, 0x1400026b6ull, "int3");\n}\n')
            (boot / 'unresolved.c').write_text('void I_windows_Foo(CPU *c) {}\n')
            replacements = dict(always={'14020': 'runtime/native.c'}, recovered_renderer={},
                                recovered_frame_update={},
                                recovered_renderer_wrappers={'1400026b0':'runtime/wrapper.c'},
                                intentional_fatal_replacements=[])
            value = build_inventory(boot, replacements, {'14020'}, root)
            missing = {item['address']: item for item in value['unimplemented_functions']}
            self.assertTrue(missing['14030']['directly_reachable_from_game_roots'])
            self.assertTrue(missing['14040']['directly_reachable_from_game_roots'])
            self.assertEqual(value['native_dependency_errors'], [])
            self.assertEqual(value['import_callers']['I_windows_Foo'], ['1400026b0'])
            self.assertEqual(value['jump_destinations'][0]['targets'], ['1400026b2','1400026b3'])
            self.assertTrue(any(e['kind'] == 'address_taken_candidate' and e['target'] == '14040'
                                for e in value['callback_candidates']))
            self.assertTrue(any(e['kind'] == 'thread_entry' for e in value['callback_candidates']))
            self.assertEqual(len(value['unresolved_indirect_edges']), 1)
            ids = {b['id'] for b in value['boundaries']}
            self.assertIn('bad_insn:1400026b6', ids)
            self.assertIn('bad_jump:1400026b1', ids)
            self.assertIn('unresolved_import:I_windows_Foo', ids)
            self.assertIn('unresolved_import:I_windows_Native', ids)
            dependencies['native_sources'] = {}
            dependencies['callbacks'][0]['instruction'] = '1400026ff'
            manifest.write_text(json.dumps(dependencies))
            self.assertTrue(build_inventory(boot, replacements, {'14020'}, root)['native_dependency_errors'])


if __name__ == '__main__':
    unittest.main()
