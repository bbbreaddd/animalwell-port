"""Run the production boot-slice generator and write the desktop audit inventory."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile

REVISION = 'd519b5a748e94e620880a4de8efe5979ef7c7018'


def replacement_map():
    path = Path(__file__).resolve().parents[1] / 'patches/game_functions.json'
    return json.loads(path.read_text())


def production_native_functions(replacements):
    return set(replacements['always']) | set(replacements['recovered_renderer']) | set(
        replacements['recovered_frame_update'])


def write_inventory(boot, replacements, native):
    graph = {path.stem.removeprefix('boot_'): set(re.findall(r'F_([0-9a-f]+)\(c\)', path.read_text()))
             for path in boot.glob('boot_*.c') if path.name != 'boot_dispatch.c'}
    stubs = (boot / 'unresolved.c').read_text()
    missing = sorted(re.findall(r'^void F_([0-9a-f]+)\(', stubs, re.M))
    reachable = set()
    pending = ['14001bab0', '14001bbb0', '140055d10', '140060a00']
    while pending:
        address = pending.pop()
        if address in reachable:
            continue
        reachable.add(address)
        pending.extend(graph.get(address, set()) - reachable)
    inventory = {
        'schema': 1,
        'framework_revision': REVISION,
        'translated_functions': sorted(graph),
        'native_replacements': sorted(native),
        'intentional_fatal_replacements': replacements['intentional_fatal_replacements'],
        'linker_wrappers': sorted(replacements['recovered_renderer_wrappers']),
        'unimplemented_functions': [
            {'address': address,
             'callers': sorted(caller for caller, edges in graph.items() if address in edges),
             'directly_reachable_from_game_roots': address in reachable}
            for address in missing],
        'unimplemented_imports': sorted(re.findall(r'^void (I_\w+)\(', stubs, re.M)),
        'direct_call_closure_complete': not reachable.intersection(missing),
        'limits': 'Direct calls only; indirect dispatch and behavioral correctness are not proven.'
    }
    (boot / 'boot_inventory.json').write_text(json.dumps(inventory, indent=2) + '\n')
    print(f'Private boot slice: {len(graph)} translated functions, {len(missing)} explicit unresolved boundaries')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('compiler', 'framework', 'full', 'output'):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    revision = subprocess.check_output(['git', '-C', args.framework, 'rev-parse', 'HEAD'], text=True).strip()
    if revision != REVISION:
        raise RuntimeError('Wrong framework pin')
    replacements = replacement_map()
    native = production_native_functions(replacements)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.output.parent) as temporary:
        work = Path(temporary)
        native_list = work / 'native-functions.txt'
        native_list.write_text('\n'.join(sorted(native)) + '\n')
        boot = work / 'boot'
        subprocess.run([args.compiler.resolve(), '--slice', args.full, boot, native_list,
                        args.framework / 'runtime/cpu.h'], check=True)
        write_inventory(boot, replacements, native)
        args.output.mkdir(exist_ok=True)
        files = list(boot.iterdir())
        generated = {path.name for path in files}
        for path in files:
            target = args.output / path.name
            if not target.exists() or target.read_bytes() != path.read_bytes():
                path.replace(target)
        for stale in args.output.glob('boot_*.c'):
            if stale.name not in generated:
                stale.unlink()


if __name__ == '__main__':
    main()
