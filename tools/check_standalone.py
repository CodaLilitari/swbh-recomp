"""Exercise the standalone build from a VS x64 prompt with CMake and Ninja.

Use only the project's message-loop fixture. No game data or client needed.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

from check_host import CASES, HOST, external_root, markers


def check(root, pc):
    env = dict(os.environ, TEMP=str(root), TMP=str(root), PYTHONDONTWRITEBYTECODE='1')
    for var in ('CL', '_CL_', 'LINK', 'SWBH_TEST_DOCUMENTS', 'SWBH_TRACE_PUMP',
                'SWBH_TRACE_HLE', 'SWBH_TRACE_EH', 'SWBH_CHECK_DELAY'):
        env.pop(var, None)

    def run(label, *argv, reject=None):
        proc = subprocess.run([str(x) for x in argv], cwd=root, env=env, timeout=120,
                              capture_output=True, text=True, errors='replace')
        text = proc.stdout + proc.stderr
        (root / (label + '.log')).write_text(text, encoding='utf-8')
        if reject:
            if proc.returncode == 0 or reject not in text or 'entering lifted entry' in text:
                raise RuntimeError(f'Unexpected rejection result in {label}: {text[-600:]}')
        elif proc.returncode:
            raise RuntimeError(f'{label} failed: {text[-900:]}')
        return text

    tools = HOST.parent / 'tools'
    exe = root / 'fixture.exe'
    out = root / 'lift'
    build = root / 'bin'
    args = ['--exe', exe, '--out', out, '--pcrecomp', pc]
    py = [sys.executable, '-B', '-s']
    run('native-build', 'cl', '/nologo', '/std:c17', '/Od', '/W4',
        HOST / 'check_message_loop.c', 'user32.lib', '/Fe:fixture.exe')
    expected = CASES['message_loop'][1]
    native = markers(run('native', exe), expected)
    run('lift', *py, tools / 'lift_game.py', '--standalone', *args)
    run('map', *py, tools / 'code_map.py', *args)
    run('configure', 'cmake', '-S', HOST, '-B', build, '-G', 'Ninja',
        '-DSWBH_STANDALONE=ON', '-DCMAKE_BUILD_TYPE=Release', '-DPCRECOMP=' + str(pc),
        '-DGEN_DIR=' + str(out / 'gen'))
    run('compile', 'cmake', '--build', build, '--target', 'swbh-host', '-j', '2')
    host = build / 'swbh-host.exe'
    run('missing-input', host, reject='requires an explicit absolute executable path')
    wrong = root / 'other' / exe.name
    wrong.parent.mkdir()
    wrong.write_bytes(b'Wrong file with the same name')
    run('wrong-input', host, wrong, reject='differs from the translated executable')
    run('wrong-map', *py, tools / 'code_map.py', '--exe', wrong, '--out', out,
        '--pcrecomp', pc, reject='differs from the input used for this lift')
    translated = run('translated', host, exe)
    if '[host] standalone input verified' not in translated or \
            '[host] entering lifted entry' not in translated or markers(translated, expected) != native:
        raise RuntimeError('Standalone results did not match the native fixture')
    result = dict(fixture='message_loop', native=native, translated=markers(translated, expected),
                  missing_input_rejected=True, wrong_input_rejected=True, wrong_map_rejected=True,
                  receipt=json.loads((out / 'lift-receipt.json').read_text(encoding='utf-8')))
    (root / 'results.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--pcrecomp', type=Path, default=HOST.parents[1] / 'pcrecomp')
    args = parser.parse_args()
    root = external_root(args.out)
    print(root, flush=True)
    check(root, args.pcrecomp.resolve())
