"""Static coverage inventory for generated guest code and native adapters."""
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
ROOTS = ['1400026b0', '1400118a0', '1400178e0', '1400620e0',
         '14001bab0', '14001bbb0', '140055d10', '140060a00']


def closure(graph, roots):
    reached = set()
    pending = list(roots)
    while pending:
        address = pending.pop()
        if address not in reached:
            reached.add(address)
            pending.extend(graph.get(address, ()))
    return reached


def build_inventory(boot, replacements, native, root=ROOT):
    metadata = (root / 'prepare/translation/metadata.txt').read_text().splitlines()
    known = {line.split()[1] for line in metadata if line.startswith('function ')}
    jumps = {line.split()[1]: line.split()[2].split(',')
             for line in metadata if line.startswith('jump ') and not line.endswith(' -')}
    graph, direct, sources, callbacks, indirect, boundaries = {}, {}, {}, [], [], []
    import_references = {}
    for path in sorted(boot.glob('boot_*.c')):
        if path.name == 'boot_dispatch.c':
            continue
        address = path.stem.removeprefix('boot_')
        text = path.read_text()
        for name in set(re.findall(r'\b(I_\w+)\(', text)):
            import_references.setdefault(name, set()).add(address)
        graph[address] = set(re.findall(r'\bF_([0-9a-f]+)\(c\)', text))
        direct[address] = sorted(graph[address])
        sources[address] = path.name
        for number, line in enumerate(text.splitlines(), 1):
            location = {'source': path.name, 'line': number, 'function': address}
            label = re.search(r'L_([0-9a-f]+):', line)
            pc = label[1] if label else address
            for kind in ('bad_insn', 'bad_jump', 'missing_func'):
                if re.search(r'\b' + kind + r'\(', line):
                    boundaries.append({'id': f'{kind}:{pc}', 'kind': kind,
                                       'instruction': pc, **location})
            if re.search(r'\bcall_ind(?:_slow)?\(', line):
                indirect.append({'kind': 'guest_indirect_call', 'instruction': pc, **location})
            # Conservative candidates, not proof of a callback registration or execution.
            constants = set(re.findall(r'0x([0-9a-f]+)(?:ull|u|l)?\b', line))
            for left, right in re.findall(r'\(0x([0-9a-f]+)ull \+ 0x([0-9a-f]+)ull\)', line):
                constants.add(format((int(left, 16) + int(right, 16)) & ((1 << 64) - 1), 'x'))
            candidates = constants & known
            candidates.discard(address)
            for target in sorted(candidates):
                callbacks.append({'kind': 'address_taken_candidate', 'target': target, **location})

    native_imports = {}
    native_sources = {}
    for group in ('always', 'recovered_renderer', 'recovered_frame_update', 'recovered_renderer_wrappers'):
        native_sources.update(replacements[group])
    dependencies = json.loads((root / 'patches/runtime_dependencies.json').read_text())
    dependency_errors = []
    for address, source in sorted(native_sources.items()):
        text = (root / source).read_text()
        # A file-level overapproximation includes function-pointer arrays and helper calls.
        for name in set(re.findall(r'\b(I_\w+)\(', text)):
            native_imports.setdefault(name, set()).add(address)
        references = set(re.findall(r'\b(?:__real_)?F_([0-9a-f]+)\b', text)) - {address}
        declarations = dependencies['native_sources'].get(source)
        if declarations is None:
            dependency_errors.append(f'Undeclared native dependencies: {address}')
            declarations = {'targets': [], 'reason': ''}
        if not declarations.get('reason', '').strip():
            dependency_errors.append(f'Missing native dependency explanation: {address}')
        targets = set(declarations['targets'])
        references.update(targets)
        if address in native:
            graph[address] = references
        else:
            graph.setdefault(address, set()).update(references)
        sources[address] = source
        for target in targets:
            callbacks.append({'kind': 'declared_native_dependency', 'function': address,
                              'target': target, 'source': source})
    stale = set(dependencies['native_sources']) - set(native_sources.values())
    dependency_errors.extend(f'Stale native declaration: {address}' for address in sorted(stale))
    dispatch_sources = set()
    for source in sorted(set(native_sources.values())):
        for number, line in enumerate((root / source).read_text().splitlines(), 1):
            if re.search(r'\bcall_ind(?:_slow)?\(', line):
                dispatch_sources.add(source)
                if source not in dependencies['dispatch_sources']:
                    dependency_errors.append(f'Undeclared native dispatch: {source}:{number}')
                indirect.append({'kind': dependencies['dispatch_sources'].get(source, 'native_indirect_call'),
                                 'source': source, 'line': number})

    dependency_errors.extend(f'Stale native dispatch declaration: {source}'
        for source in sorted(set(dependencies['dispatch_sources']) - dispatch_sources))
    callback_edges = {}
    for entry in dependencies['callbacks']:
        source = boot / ('boot_' + entry['function'] + '.c')
        pattern = r'L_' + entry['instruction'] + r':.*\bF_' + entry['registration'] + r'\(c\)'
        if not source.exists() or not re.search(pattern, source.read_text()):
            dependency_errors.append(f"Stale callback registration: {entry['instruction']}")
        if not entry.get('evidence') or (entry.get('bypassed') and not entry.get('reason')):
            dependency_errors.append(f"Undocumented callback: {entry['instruction']}")
        callbacks.append(entry)
        if not entry.get('bypassed', False):
            graph.setdefault(entry['function'], set()).add(entry['target'])
            callback_edges.setdefault(entry['function'], []).append(entry['target'])
    reachable = closure(graph, ROOTS)
    potential = closure(graph, ROOTS + [entry['target'] for entry in callbacks])
    stubs = (boot / 'unresolved.c').read_text()
    missing = set(re.findall(r'^void F_([0-9a-f]+)\(', stubs, re.M))
    imports = set(re.findall(r'^void (I_\w+)\(', stubs, re.M)) | native_imports.keys()
    # Include native references even when no generated stub caused them to be linked.
    missing.update(target for edges in graph.values() for target in edges if target not in graph)
    missing.update(entry['target'] for entry in callbacks
                   if entry['target'] not in graph and not entry.get('bypassed', False))
    import_callers = {name: sorted(set(native_imports.get(name, ())) |
                                    import_references.get(name, set())) for name in imports}
    for number, line in enumerate(stubs.splitlines(), 1):
        match = re.match(r'void (F_([0-9a-f]+)|I_\w+)\(', line)
        if match:
            symbol = match[1]
            kind = 'missing_function' if match[2] else 'unresolved_import'
            target = match[2] or symbol
            boundaries.append({'id': f'{kind}:{target}', 'kind': kind,
                               'target': target, 'source': 'unresolved.c', 'line': number})
    recorded_imports = {b['target'] for b in boundaries if b['kind'] == 'unresolved_import'}
    for name in sorted(imports - recorded_imports):
        boundaries.append({'id': f'unresolved_import:{name}', 'kind': 'unresolved_import',
                           'target': name, 'source': 'patches/runtime_dependencies.json'})
    existing_missing = {b['target'] for b in boundaries if b['kind'] == 'missing_function'}
    for target in sorted(missing - existing_missing):
        boundaries.append({'id': f'missing_function:{target}', 'kind': 'missing_function',
                           'target': target, 'source': 'patches/runtime_dependencies.json'})
    for address in replacements['intentional_fatal_replacements']:
        source = sources[address]
        line = next(number for number, text in enumerate((root / source).read_text().splitlines(), 1)
                    if re.search(r'\bvoid F_' + address + r'\(', text))
        boundaries.append({'id': f'intentional_fatal:{address}', 'kind': 'intentional_fatal',
                           'target': address, 'source': source, 'line': line})
    for boundary in boundaries:
        callers = import_callers.get(boundary.get('target'), [])
        functions = set(callers) if boundary['kind'] == 'unresolved_import' else {
            boundary.get('function', boundary.get('target'))}
        boundary['reachable_from_roots'] = bool(functions & reachable)
        boundary['potentially_reachable'] = bool(functions & potential)
    for boundary in boundaries:
        if boundary['kind'] == 'missing_function':
            boundary['callers'] = sorted(c for c, edges in graph.items() if boundary['target'] in edges)
        elif boundary['kind'] == 'unresolved_import':
            boundary['callers'] = sorted(import_callers[boundary['target']])
        elif boundary['kind'] == 'bad_jump':
            boundary['targets'] = jumps.get(boundary['instruction'], [])
    jump_inventory = []
    for dispatch, targets in jumps.items():
        owner = next((b['function'] for b in boundaries
                      if b.get('instruction') == dispatch), None)
        jump_inventory.append({'instruction': dispatch, 'function': owner, 'targets': targets})
    published = []
    platform_source = root / 'runtime/boot.cpp'
    if platform_source.exists():
        slots = platform_source.read_text().split('constexpr size_t callbacks[] = {', 1)[1].split('};', 1)[0]
        published = sorted(set(re.findall(r'0x([0-9a-f]+)', slots)))
    return {
        'schema': 2, 'published_platform_callbacks': published, 'roots': ROOTS, 'translated_functions': sorted(direct),
        'native_replacements': sorted(native), 'direct_edges': direct,
        'unregistered_metadata_functions': sorted(known - graph.keys()),
        'native_edges': {address: sorted(graph[address]) for address in native_sources},
        'native_dependency_errors': dependency_errors, 'callback_edges': callback_edges,
        'intentional_fatal_replacements': replacements['intentional_fatal_replacements'],
        'linker_wrappers': sorted(replacements['recovered_renderer_wrappers']),
        'jump_destinations': jump_inventory, 'callback_candidates': callbacks,
        'unresolved_indirect_edges': indirect,
        'unimplemented_functions': [
            {'address': address, 'callers': sorted(c for c, edges in graph.items() if address in edges),
             'directly_reachable_from_game_roots': address in reachable}
            for address in sorted(missing)],
        'unimplemented_imports': sorted(imports), 'import_callers': import_callers,
        'boundaries': sorted(boundaries, key=lambda b: b['id']),
        'direct_call_closure_complete': not reachable.intersection(missing),
        'limits': ['Native edges conservatively include all guest symbols referenced in each adapter file.',
                   'Address-taken candidates include thread, sorting and exit callback candidates; registration is not proven.',
                   'Dynamic data-dependent targets remain unresolved; this inventory does not prove runtime completeness.'],
    }
