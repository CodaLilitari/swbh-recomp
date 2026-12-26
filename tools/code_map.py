#!/usr/bin/env python3
"""Which source file each stretch of TangoPC.exe was compiled from.

    python tools/code_map.py --exe "<game folder>/TangoPC.exe" --out ../scratch/new-lift

The remaster kept its error checks, and each one carries the path of its source
file. A function that uses such a path came from that file, or from a header it
includes. The linker laid the files out one after another, so the functions
between two that name the same .cpp very likely belong to it as well.

Run tools/lift_game.py first. Writes code-map.json under the same --out path and
prints the layout and where the missing instructions fall in it.
"""

import argparse
import bisect
import collections
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MARK = re.compile(r'bh-remastered\\code\\(.+)$')
UNIT = re.compile(r'\.(c|cc|cpp)$', re.I)


def module(path):
    """'Engine' for the game's own code, 'LibExt\\\\SDL2' and so on for a library."""
    parts = path.split('\\')
    return parts[0] if parts[0] == 'Engine' else '\\'.join(parts[:2])


def runs(pins):
    """[(address, path)] in address order -> [[module, first, last]]."""
    out = []
    for at, path in pins:
        m = module(path)
        if out and out[-1][0] == m:
            out[-1][2] = at
        else:
            out.append([m, at, at])
    return out


def place(at, layout):
    """Where an address falls: inside a run, or between which two."""
    before = after = None
    for m, first, last in layout:
        if first <= at <= last:
            return m
        if last < at:
            before = m
        elif after is None:
            after = m
    return 'between %s and %s' % (before or 'the start', after or 'the end')


def source_paths(exe, pcrecomp, functions):
    """{function: path} from the strings each function takes the address of."""
    for d in ('disasm', 'lift'):
        sys.path.insert(0, os.path.join(os.path.abspath(pcrecomp), 'tools', d))
    from capstone.x86 import X86_OP_MEM, X86_REG_RIP
    from disasm64 import Disassembler64
    from generate64 import rva_to_off
    with open(exe, 'rb') as f:
        dis = Disassembler64(f.read())
    dis.seeds()
    data, pe = dis.pe.data, dis.pe
    starts, out = {f['address'] for f in functions}, {}
    for f in functions:
        if f['is_thunk']:
            continue
        for ins in dis.walk(f['address'], starts)[0].values():
            if ins.mnemonic != 'lea' or ins.operands[1].type != X86_OP_MEM or \
                    ins.operands[1].mem.base != X86_REG_RIP:
                continue
            o = rva_to_off(pe.secs, ins.address + ins.size + ins.operands[1].mem.disp - pe.base)
            if o is None or o >= len(data):
                continue
            m = MARK.search(data[o:data.find(b'\0', o, o + 300)].decode('latin-1'))
            if m:
                out.setdefault(f['address'], m.group(1))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--exe', required=True)
    ap.add_argument('--pcrecomp', default=os.path.join(ROOT, '..', 'pcrecomp'))
    ap.add_argument('--out', required=True)
    a = ap.parse_args(argv)
    from lift_game import verify_catalog
    try:
        verify_catalog(a.out, a.exe)
    except ValueError as e:
        sys.exit(str(e))
    with open(os.path.join(a.out, 'catalog.json'), encoding='utf-8') as f:
        functions = json.load(f)['functions']
    paths = source_paths(a.exe, a.pcrecomp, functions)
    with open(os.path.join(a.out, 'code-map.json'), 'w', encoding='utf-8') as f:
        json.dump({'0x%X' % k: v for k, v in sorted(paths.items())}, f, indent=1)

    # Headers are compiled into whoever includes them, so only .c and .cpp pin a place.
    pins = sorted((k, v) for k, v in paths.items() if UNIT.search(v))
    layout = runs(pins)
    own = sorted(f['address'] for f in functions if not f['is_thunk'])
    print('%d functions name a source file, %d of them a .c or .cpp (%d files)'
          % (len(paths), len(pins), len({v for _, v in pins})))
    for m, first, last in layout:
        n = bisect.bisect_right(own, last) - bisect.bisect_left(own, first)
        print('  %#x-%#x  %-24s %5d functions' % (first, last, m, n))

    sys.path.insert(0, os.path.join(ROOT, 'tools'))
    from lift_game import classify, scan_todo
    spots = collections.Counter(place(at, layout) for at, text in
                                scan_todo(os.path.join(a.out, 'gen')).items()
                                if classify(text)[0] == 'missing')
    print('missing instructions, by place:')
    for where, n in spots.most_common():
        print('  %4d  %s' % (n, where))
    return 0


if __name__ == '__main__':
    sys.exit(main())
