"""Compile and run the host on original test programs only, on Windows x64.

Run from a VS x64 developer prompt with Python and capstone installed.
Use an external --out directory. Each run gets its own new subdirectory.
No installed game, Steam client, account or game files are needed.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

HOST = Path(__file__).resolve().parents[1] / 'host'
# The file and sound fixtures build their own paired test libraries.
# Each runs in a separate working directory away from production programs.
CASES = {
    'message_loop': (['user32.lib'], ['message loop ok (steps=1024 nested=1024 failures=0 selected=4)']),
    'import_pointer': (['user32.lib'], ['import-pointer ok']),
    'com_object': (['ole32.lib', 'uuid.lib'], ['com-object heap ok', 'com-object static ok']),
    'initonce': ([], ['initonce ok (calls=1)']),
    'file_callbacks': (['bink2w64.lib'], ['file callbacks ok (mask=15 order=1234)']),
    'sound_callbacks': (['fmod.lib'], [
        'sound callbacks ok (result=2 mask=0 calls=0)',
        'sound callbacks ok (result=3 mask=0 calls=0)',
        'sound callbacks ok (result=4 mask=120 calls=4)',
        'sound callbacks ok (result=5 mask=511 calls=9)']),
}
MOCKS = {'file_callbacks': 'TEST_CALLBACK_DLL', 'sound_callbacks': 'TEST_SOUND_DLL'}


def external_root(out):
    path = Path(out).resolve()
    if any((d / '.git').exists() for d in (path, *path.parents)):
        raise ValueError('Choose --out outside all Git checkouts')
    path.mkdir(parents=True, exist_ok=True)
    return Path(tempfile.mkdtemp(dir=path, prefix='host-check-'))


def markers(text, expected):
    lines = [line.strip() for line in text.splitlines()
             if any(line.startswith(token) for token in expected)]
    if len(lines) != len(expected) or not all(
            line.startswith(token) for line, token in zip(lines, expected)):
        raise ValueError('Missing, repeated or out-of-order test results: ' + repr(lines))
    return lines


def check(root, pc):
    rt = pc / 'runtime' / 'recomp64_cpu'
    env = dict(os.environ, TMP=str(root), TEMP=str(root), PYTHONDONTWRITEBYTECODE='1')
    for var in ('SWBH_TEST_DOCUMENTS', 'SWBH_TRACE_HLE', 'SWBH_TRACE_EH',
                'SWBH_TRACE_PUMP', 'SWBH_CHECK_DELAY', 'CL', '_CL_', 'LINK'):
        env.pop(var, None)
    tools = {}
    for name in ('cl', 'link', 'ml64'):
        tools[name] = shutil.which(name + '.exe')
        if not tools[name]:
            raise RuntimeError('Use a Visual Studio x64 developer prompt')
    def run(d, stage, *argv, trace=False):
        child_env = dict(env, SWBH_TRACE_PUMP='1', SWBH_CHECK_DELAY='1') if trace else env
        proc = subprocess.run([str(a) for a in argv], env=child_env, cwd=d, timeout=120,
                              capture_output=True, text=True, errors='replace')
        output = proc.stdout + proc.stderr
        log = d / (stage + '.txt')
        log.write_text(output, encoding='utf-8')
        if proc.returncode:
            raise RuntimeError(f'{stage} exited {proc.returncode}, see {log}\n{output[-700:]}')
        return output

    def record(name, data):
        results[name] = data
        (root / 'results.json').write_text(json.dumps(results, indent=2), encoding='utf-8')
        print(name, 'ok', flush=True)

    results = {'host_sha256': hashlib.sha256((HOST / 'host.c').read_bytes()).hexdigest()}
    cl = [tools['cl'], '/nologo', '/std:c17', '/O2', '/W3']
    run(root, 'assemble', tools['ml64'], '/nologo', '/c', HOST / 'bridge.asm')
    run(root, 'bridge-build', *cl, HOST / 'check_bridge.c', 'bridge.obj', '/Fe:bridge.exe')
    bridge = run(root, 'bridge', root / 'bridge.exe')
    if 'stack_pop=8 pass=1' not in bridge:
        raise ValueError('Unexpected bridge result')
    record('bridge', bridge.strip())

    for name, (libs, expected) in CASES.items():
        d = root / name
        d.mkdir()
        cpp = name == 'sound_callbacks'
        source = HOST / ('check_' + name + ('.cpp' if cpp else '.c'))
        fixture = [tools['cl'], '/nologo', '/std:c++17' if cpp else '/std:c17', '/Od', '/W4']
        if name in MOCKS:
            dll = Path(libs[0]).with_suffix('.dll')
            run(d, 'mock', *fixture, '/LD', '/D' + MOCKS[name], '/Fo:mock.obj',
                source, '/Fe:' + dll.name)
            if not (d / dll).is_file():
                raise RuntimeError('Missing fixture DLL')
        run(d, 'compile', *fixture, source, *libs, '/Fe:fixture.exe')
        sample = d / 'fixture.exe'
        native = markers(run(d, 'native', sample), expected)
        py = [sys.executable, '-s', '-B']
        run(d, 'catalog', *py, pc / 'tools/disasm/disasm64.py', sample, '-o', 'catalog.json',
            '--funcs-txt', 'funcs.txt')
        run(d, 'translate', *py, pc / 'tools/lift/generate64.py', sample, 'funcs.txt', 'gen')
        units = sorted((d / 'gen').glob('recomp_funcs_*.c'))
        if not units:
            raise RuntimeError('Empty fixture lift')
        units.extend([d / 'gen/recomp_dispatch.c', d / 'gen/recomp_imports.c'])
        flags = ['/DES3_GUEST_TLS_VECTOR', '/I' + str(HOST), '/I' + str(rt), '/Igen', '/c']
        run(d, 'compile-translation', tools['cl'], '/nologo', '/std:c17', '/Od', '/w',
            *flags, '/FI' + str(HOST / 'host_todo.h'), *units)
        run(d, 'compile-runtime', *cl, *flags, rt / 'eh64.c')
        common = [root / 'bridge.obj', 'eh64.obj', *[f.stem + '.obj' for f in units]]

        def build(target):
            run(d, target + '-compile', *cl, *flags, HOST / (target + '.c'))
            run(d, target + '-link', tools['link'], '/nologo', '/BASE:0x180000000',
                '/DYNAMICBASE:NO', '/STACK:67108864', '/OUT:' + target + '.exe',
                target + '.obj', *common)
            return d / (target + '.exe')

        host = build('host')
        lifted = run(d, 'lifted', host, sample)
        if '[host] entering lifted entry' not in lifted or 'using binary search' in lifted:
            raise ValueError(f'{name} did not enter the indexed host')
        translated = markers(lifted, expected)
        if native != translated:
            raise ValueError(f'{name} differs: {native} vs {translated}')
        record(name, {'native': native, 'lifted': translated})
        if name == 'message_loop':
            if '[pump]' in lifted:
                raise ValueError('Unexpected message trace in default run')
            traced = run(d, 'traced', host, sample, trace=True)
            events = [line for line in traced.splitlines() if line.startswith('[pump]')]
            if markers(traced, expected) != native or not all(
                    any('entering=' + api + ' ' in line for line in events)
                    for api in ('PeekMessageW', 'GetMessageW', 'DispatchMessageW')):
                raise ValueError('Incomplete message trace or changed output')
            gaps = re.findall(r'entering=PeekMessageW gap_ms=(\d+) peek=2 get=1 dispatch=2\b', traced)
            if len(gaps) != 1 or int(gaps[0]) < 2000:
                raise ValueError('Missing pause after the second dispatch')
            record('pump', events)
        if name == 'initonce':
            lookup = run(d, 'lookup', build('check_lookup'))
            record('lookup', markers(lookup, ['lookup ok entries=']))
            pool = build('check_thunk_pool')
            for i in range(10):
                result = run(d, f'pool-{i}', pool)
                markers(result, ['pool ok (distinct=2816 serial=1536 workers=4 shared=256)'])
            record('pool', {'runs': 10, 'distinct': 2816})
    record('complete', True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--pcrecomp', type=Path, default=HOST.parents[1] / 'pcrecomp')
    args = parser.parse_args()
    root = external_root(args.out)
    print(root, flush=True)
    check(root, args.pcrecomp.resolve())


if __name__ == '__main__':
    main()
