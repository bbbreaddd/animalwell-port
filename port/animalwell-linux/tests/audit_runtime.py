"""Verify the generated runtime inventory against published callbacks and linked symbols."""
import argparse
import json
from pathlib import Path
import re
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('generated', type=Path)
parser.add_argument('--binary', type=Path)
parser.add_argument('--output', type=Path)
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
inventory = json.loads((args.generated / 'boot_inventory.json').read_text())
boot = (root / 'runtime/boot.cpp').read_text()
slots = boot.split('constexpr size_t callbacks[] = {', 1)[1].split('};', 1)[0]
published = {int(x, 16) for x in re.findall(r'0x([0-9a-f]+)', slots)}
platform = (root / 'runtime/game_platform.cpp').read_text().split('extern "C" int aw_platform_call', 1)[1]
renderer = (root / 'runtime/game_renderer.cpp').read_text().split('extern "C" int aw_render_call', 1)[1]
dispatcher = (root / 'runtime/boot_adapter.c').read_text().split('void call_ind_slow', 1)[1].split('void bad_insn', 1)[0]
handled = {int(x, 16) for x in re.findall(r'case 0x([0-9a-f]+):', platform + renderer + dispatcher)}
handled.update((0x38, 0x40, 0x2b0, 0x2b8, 0x2c0, 0x2c8))
result = {
    'schema': 1,
    'translated_function_count': len(inventory['translated_functions']),
    'native_replacement_count': len(inventory['native_replacements']),
    'unimplemented_function_count': len(inventory['unimplemented_functions']),
    'unimplemented_import_count': len(inventory['unimplemented_imports']),
    'direct_runtime_gaps': [item for item in inventory['unimplemented_functions']
                            if item['directly_reachable_from_game_roots']],
    'published_callback_count': len(published),
    'unhandled_published_callbacks': [hex(x) for x in sorted(published - handled)],
    'native_symbols_missing_from_binary': [],
    'limits': inventory['limits'],
}
if args.binary:
    symbols = subprocess.check_output(['nm', '--defined-only', str(args.binary)], text=True)
    names = {line.split()[-1] for line in symbols.splitlines() if line.split()}
    result['native_symbols_missing_from_binary'] = [
        address for address in inventory['native_replacements'] if 'F_' + address not in names]
output = json.dumps(result, indent=2) + '\n'
if args.output:
    args.output.write_text(output)
print(output, end='')
if result['direct_runtime_gaps'] or result['unhandled_published_callbacks'] or result['native_symbols_missing_from_binary']:
    raise SystemExit(1)
