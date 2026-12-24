#!/usr/bin/env python3
"""Lift your copy of Star Wars: Bounty Hunter (2024) to C, in one command.

    python tools/lift_game.py --exe "<game folder>/TangoPC.exe" --pcrecomp ../pcrecomp

It checks which build of the exe you have, finds the functions with pcrecomp's
disasm64, lifts them with generate64 and writes everything to build/:

    catalog.json   every function found
    funcs.txt      the same, as generate64 reads it
    gen/           the lifted C. It is the game's code in another form: never commit it
    summary.json   the counts, and each instruction the lifter does not know

--check compares the counts with data/baseline.json and fails if they moved.
The exe is only read. Needs Python 3.10+ and capstone (requirements.txt).
"""

import argparse
import collections
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TODO = re.compile(r'RECOMP_TODO\(0x([0-9A-Fa-f]+), "([^"]*)"')
# Port I/O, interrupt control and the like cannot run in a Windows program, so
# where the lifter meets one it is reading data as code.
NOT_CODE = {'in', 'out', 'insb', 'insd', 'insw', 'outsb', 'outsd', 'outsw', 'sti', 'cli',
            'hlt', 'int', 'int1', 'iretd', 'iretq', 'lsl', 'frstor', 'fsubr'}


def load(name):
    with open(os.path.join(ROOT, 'data', name), encoding='utf-8') as f:
        return json.load(f)


def identify(data, builds):
    """The known build these bytes are, or None."""
    return builds.get(hashlib.sha256(data).hexdigest())


def classify(text):
    """What one RECOMP_TODO is about: ('guard' | 'data' | 'missing', mnemonic)."""
    word = text.split()[0].rstrip(':')
    if 'true 128-bit' in text:
        return 'guard', word
    return ('data' if word in NOT_CODE else 'missing'), word


def scan_todo(gen):
    """{address: text} for every instruction the lifter left out."""
    out = {}
    for name in sorted(os.listdir(gen)):
        if name.startswith('recomp_funcs_') and name.endswith('.c'):
            with open(os.path.join(gen, name), encoding='utf-8') as f:
                for line in f:
                    for m in TODO.finditer(line):
                        out[int(m.group(1), 16)] = m.group(2)
    return out


def summarize(catalog, meta, todo):
    kinds = collections.defaultdict(collections.Counter)
    for text in todo.values():
        kind, word = classify(text)
        kinds[kind][word] += 1
    return {
        'functions_found': len(catalog['functions']),
        'of_them_jump_slots': sum(f['is_thunk'] for f in catalog['functions']),
        'functions_lifted': meta['functions'],
        'lift_errors': meta['lift_errors'],
        'imports': meta['imports'],
        'files': meta['translation_units'],
        'addresses_left_out': len(todo),
        'guards': dict(kinds['guard'].most_common()),
        'data_read_as_code': sum(kinds['data'].values()),
        'missing_instructions': dict(sorted(kinds['missing'].items(), key=lambda x: (-x[1], x[0]))),
    }


def toolkit_commit(path):
    r = subprocess.run(['git', '-C', path, 'rev-parse', 'HEAD'], capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else None


def run(cmd):
    print('>', ' '.join(os.path.basename(c) if os.sep in c else c for c in cmd[1:4]), flush=True)
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        sys.exit(r.stdout[-2000:] + r.stderr[-4000:])


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--exe', required=True, help='your own TangoPC.exe')
    ap.add_argument('--pcrecomp', default=os.path.join(ROOT, '..', 'pcrecomp'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'build'))
    ap.add_argument('--check', action='store_true', help='compare with data/baseline.json')
    ap.add_argument('--any-build', action='store_true', help='go on with an exe we have not seen')
    a = ap.parse_args(argv)

    with open(a.exe, 'rb') as f:
        build = identify(f.read(), load('known-builds.json'))
    print('build:', build['name'] if build else 'not one we know')
    if not build and not a.any_build:
        sys.exit('This exe is not in data/known-builds.json. Add --any-build to try it.')

    tools = os.path.join(os.path.abspath(a.pcrecomp), 'tools')
    if not os.path.isfile(os.path.join(tools, 'disasm', 'disasm64.py')):
        sys.exit('No pcrecomp in %s. data/toolkit.json says which one to clone.' % a.pcrecomp)
    want, have = load('toolkit.json')['commit'], toolkit_commit(a.pcrecomp)
    if have != want:
        print('note: pcrecomp is at %s, and data/toolkit.json names %s' % ((have or '?')[:7], want[:7]))

    os.makedirs(a.out, exist_ok=True)
    catalog, funcs, gen = (os.path.join(a.out, n) for n in ('catalog.json', 'funcs.txt', 'gen'))
    run([sys.executable, os.path.join(tools, 'disasm', 'disasm64.py'), a.exe, '-o', catalog,
         '--funcs-txt', funcs])
    shutil.rmtree(gen, ignore_errors=True)
    run([sys.executable, os.path.join(tools, 'lift', 'generate64.py'), a.exe, funcs, gen])

    with open(catalog, encoding='utf-8') as f, \
            open(os.path.join(gen, 'recomp_meta.json'), encoding='utf-8') as g:
        summary = summarize(json.load(f), json.load(g), scan_todo(gen))
    with open(os.path.join(a.out, 'summary.json'), 'w', encoding='utf-8') as f:
        json.dump(summary, f, indent=2)
    print(json.dumps(summary, indent=2))
    if a.check:
        base = load('baseline.json')
        moved = [k for k in base if base[k] != summary.get(k)]
        for k in moved:
            print('moved: %s was %s, is %s' % (k, base[k], summary.get(k)))
        print('baseline:', 'moved' if moved else 'matches')
        return 1 if moved else 0
    return 0


if __name__ == '__main__':
    sys.exit(main())
