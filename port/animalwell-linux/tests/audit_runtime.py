"""Reject unexplained fatal boundaries and missing native/callback implementations."""
import argparse
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def audit(inventory, exemptions, published=(), handled=(), symbols=None):
    if inventory.get('schema') != 2:
        raise ValueError('Regenerate boot inventory with the current generator (schema 2 required)')
    entries = exemptions['boundaries']
    boundaries = {entry['id']: entry for entry in inventory['boundaries']}
    unexplained, invalid, reachable = [], [], []
    for key, boundary in boundaries.items():
        exemption = entries.get(key)
        if exemption is None:
            unexplained.append(boundary)
            continue
        if not exemption.get('reason', '').strip() or not exemption.get('evidence', '').strip():
            invalid.append(key)
        for field in ('callers', 'targets'):
            if field in boundary and exemption.get(field) != boundary[field]:
                invalid.append(key + ':' + field)
        if boundary['reachable_from_roots'] and not exemption.get('allow_reachable', False):
            reachable.append(boundary)
    # An import/function gap must also be represented as a boundary, even for fixture inputs.
    expected = {f'unresolved_import:{name}' for name in inventory['unimplemented_imports']}
    expected.update(f"missing_function:{item['address']}" for item in inventory['unimplemented_functions'])
    missing_records = sorted(expected - boundaries.keys())
    native = inventory['native_replacements']
    wrappers = inventory['linker_wrappers']
    missing_symbols = []
    if symbols is not None:
        missing_symbols = ['F_' + address for address in native if 'F_' + address not in symbols]
        missing_symbols += ['__wrap_F_' + address for address in wrappers
                            if '__wrap_F_' + address not in symbols]
    result = {
        'schema': 2,
        'translated_function_count': len(inventory['translated_functions']),
        'native_replacement_count': len(native),
        'unimplemented_function_count': len(inventory['unimplemented_functions']),
        'unimplemented_import_count': len(inventory['unimplemented_imports']),
        'fatal_boundary_count': len(boundaries),
        'documented_reachable_boundaries': [key for key, boundary in boundaries.items()
            if boundary['reachable_from_roots'] and entries.get(key, {}).get('allow_reachable', False)],
        'unexplained_boundaries': unexplained,
        'invalid_exemptions': invalid,
        'stale_exemptions': sorted(entries.keys() - boundaries.keys()),
        'reachable_unsupported_boundaries': reachable,
        'missing_boundary_records': missing_records,
        'native_dependency_errors': inventory['native_dependency_errors'],
        'unhandled_published_callbacks': [hex(x) for x in sorted(set(published) - set(handled))],
        'native_symbols_missing_from_binary': missing_symbols,
        'unresolved_indirect_edge_count': len(inventory['unresolved_indirect_edges']),
        'limits': inventory['limits'],
    }
    failure_keys = ('unexplained_boundaries', 'invalid_exemptions', 'stale_exemptions',
                    'reachable_unsupported_boundaries', 'missing_boundary_records',
                    'native_dependency_errors', 'unhandled_published_callbacks',
                    'native_symbols_missing_from_binary')
    result['passed'] = not any(result[key] for key in failure_keys)
    return result


def callback_slots(root=ROOT):
    boot = (root / 'runtime/boot.cpp').read_text()
    slots = boot.split('constexpr size_t callbacks[] = {', 1)[1].split('};', 1)[0]
    published = {int(x, 16) for x in re.findall(r'0x([0-9a-f]+)', slots)}
    platform = (root / 'runtime/game_platform.cpp').read_text().split('extern "C" int aw_platform_call', 1)[1]
    renderer = (root / 'runtime/game_renderer.cpp').read_text().split('extern "C" int aw_render_call', 1)[1]
    dispatcher = (root / 'runtime/boot_adapter.c').read_text().split('void call_ind_slow', 1)[1].split('void bad_insn', 1)[0]
    handled = {int(x, 16) for x in re.findall(r'case 0x([0-9a-f]+):', platform + renderer + dispatcher)}
    handled.update((0x38, 0x40, 0x2b0, 0x2b8, 0x2c0, 0x2c8))
    return published, handled


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('generated', type=Path)
    parser.add_argument('--binary', type=Path)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--exemptions', type=Path, default=ROOT / 'patches/runtime_exemptions.json')
    args = parser.parse_args()
    inventory = json.loads((args.generated / 'boot_inventory.json').read_text())
    exemptions = json.loads(args.exemptions.read_text())
    symbols = None
    if args.binary:
        output = subprocess.check_output(['nm', '--defined-only', str(args.binary)], text=True)
        symbols = {line.split()[-1] for line in output.splitlines() if line.split()}
    result = audit(inventory, exemptions, *callback_slots(), symbols)
    output = json.dumps(result, indent=2) + '\n'
    if args.output:
        args.output.write_text(output)
    print(output, end='')
    return 0 if result['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
