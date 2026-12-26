#!/usr/bin/env python3
"""Lift your copy of Star Wars: Bounty Hunter (2024) to C, in one command.

    python tools/lift_game.py --exe "<game folder>/TangoPC.exe" --out ../scratch/new-lift

It checks which build of the exe you have, finds the functions with pcrecomp's
disasm64, lifts them with generate64 and writes everything under --out:

    catalog.json   every function found
    funcs.txt      the same, as generate64 reads it
    gen/           the lifted C. It is the game's code in another form: never commit it
    summary.json   the counts, and each instruction the lifter does not know
    lift-receipt.json   the identity of the input and its completed catalog

--check compares the counts with data/baseline.json and fails if they moved.
The exe is only read. Needs Python 3.10+ and capstone (requirements.txt).
"""

import argparse
import collections
import hashlib
import json
import os
import re
from pathlib import Path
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
    r = subprocess.run(['git', '--no-optional-locks', '-C', path, 'rev-parse', 'HEAD'],
                       capture_output=True, text=True, timeout=15)
    return r.stdout.strip() if r.returncode == 0 else None


def run(cmd):
    print('>', ' '.join(os.path.basename(c) if os.sep in c else c for c in cmd[1:4]), flush=True)
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
    if r.returncode:
        sys.exit(r.stdout[-2000:] + r.stderr[-4000:])


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


def create_output(path):
    out = Path(path).resolve()
    if any((p / '.git').exists() for p in (out, *out.parents)):
        raise ValueError('Use an external --out directory outside Git')
    if out.exists() and (not out.is_dir() or any(out.iterdir())):
        raise ValueError('Choose a new or empty --out directory. Existing translations are preserved.')
    out.mkdir(parents=True, exist_ok=True)
    return out


def verify_catalog(out, exe):
    out = Path(out)
    if not (out / 'lift-receipt.json').is_file():
        raise ValueError('No completed lift receipt. Make a fresh lift in a new directory.')
    receipt = json.loads((out / 'lift-receipt.json').read_text(encoding='utf-8'))
    if receipt.get('exe_sha256') != sha256(exe):
        raise ValueError('The executable differs from the input used for this lift')
    if receipt.get('catalog_sha256') != sha256(out / 'catalog.json'):
        raise ValueError('The function catalog has changed since the lift')


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--exe', required=True, help='your own TangoPC.exe')
    ap.add_argument('--pcrecomp', default=os.path.join(ROOT, '..', 'pcrecomp'))
    ap.add_argument('--out', required=True, help='new or empty directory outside Git')
    ap.add_argument('--standalone', action='store_true',
                    help='prepare a separate, input-bound build for a standalone Windows edition')
    ap.add_argument('--check', action='store_true', help='compare with data/baseline.json')
    ap.add_argument('--any-build', action='store_true', help='go on with an exe we have not seen')
    a = ap.parse_args(argv)

    digest = sha256(a.exe)
    build = load('known-builds.json').get(digest)
    print('build:', build['name'] if build else 'unverified', digest)
    if a.standalone and build and build.get('requires_steam'):
        sys.exit('This input is the known Steam build. Supply a standalone executable.')
    if a.check and not (build and build.get('baseline')):
        sys.exit('No reference baseline is registered for this executable hash')
    if not build and not (a.any_build or a.standalone):
        sys.exit('This exe is not in data/known-builds.json. Add --any-build to try it.')

    tools = os.path.join(os.path.abspath(a.pcrecomp), 'tools')
    if not os.path.isfile(os.path.join(tools, 'disasm', 'disasm64.py')):
        sys.exit('No pcrecomp in %s. data/toolkit.json says which one to clone.' % a.pcrecomp)
    want, have = load('toolkit.json')['commit'], toolkit_commit(a.pcrecomp)
    if have != want:
        print('note: pcrecomp is at %s, and data/toolkit.json names %s' % ((have or '?')[:7], want[:7]))

    try:
        out = create_output(a.out)
    except ValueError as e:
        sys.exit(str(e))
    catalog, funcs, gen = (os.path.join(a.out, n) for n in ('catalog.json', 'funcs.txt', 'gen'))
    run([sys.executable, os.path.join(tools, 'disasm', 'disasm64.py'), a.exe, '-o', catalog,
         '--funcs-txt', funcs])
    run([sys.executable, os.path.join(tools, 'lift', 'generate64.py'), a.exe, funcs, gen])

    with open(catalog, encoding='utf-8') as f, \
            open(os.path.join(gen, 'recomp_meta.json'), encoding='utf-8') as g:
        summary = summarize(json.load(f), json.load(g), scan_todo(gen))
    with open(os.path.join(a.out, 'summary.json'), 'w', encoding='utf-8') as f:
        json.dump(summary, f, indent=2)
    if sha256(a.exe) != digest:
        sys.exit('The input changed during translation')
    if a.standalone:
        imports = (out / 'gen/recomp_imports.c').read_text(encoding='utf-8')
        if re.search(r'"(?:steam_api|steamclient)(?:64)?\.dll"', imports, re.I):
            sys.exit('This translation imports Steam. Standalone build stopped.')
        if summary['lift_errors']:
            sys.exit('Standalone build stopped because the translation has errors')
    receipt = dict(exe_sha256=digest, catalog_sha256=sha256(catalog),
                   name=build['name'] if build else None, toolkit_head=have,
                   standalone=a.standalone)
    (out / 'lift-receipt.json').write_text(json.dumps(receipt, indent=2), encoding='utf-8')
    print(json.dumps(summary, indent=2))
    if a.check:
        base = load(build['baseline'])
        moved = [k for k in base if base[k] != summary.get(k)]
        for k in moved:
            print('moved: %s was %s, is %s' % (k, base[k], summary.get(k)))
        print('baseline:', 'moved' if moved else 'matches')
        return 1 if moved else 0
    return 0


if __name__ == '__main__':
    sys.exit(main())
