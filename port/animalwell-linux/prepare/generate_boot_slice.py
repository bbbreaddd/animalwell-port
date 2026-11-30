"""Run the production boot-slice generator and write the desktop audit inventory."""
import argparse
import json
from pathlib import Path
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
    from runtime_inventory import build_inventory
    inventory = build_inventory(boot, replacements, native)
    inventory['framework_revision'] = REVISION
    (boot / 'boot_inventory.json').write_text(json.dumps(inventory, indent=2) + '\n')
    print(f"Private boot slice: {len(inventory['translated_functions'])} translated functions, "
          f"{len(inventory['boundaries'])} fatal boundaries")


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
