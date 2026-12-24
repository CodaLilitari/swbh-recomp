"""The tools' own logic, on data made up here. No copy of the game is needed."""

import hashlib
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))

import code_map  # noqa: E402
import lift_game  # noqa: E402


def test_identify_goes_by_hash():
    known = {hashlib.sha256(b'a').hexdigest(): {'name': 'a'}}
    assert lift_game.identify(b'a', known) == {'name': 'a'}
    assert lift_game.identify(b'b', known) is None


def test_todo_is_read_and_sorted(tmp_path):
    (tmp_path / 'recomp_funcs_0000.c').write_text(
        '    RECOMP_TODO(0x1400010A0, "bswap eax");\n'
        '  if (c->rdx != 0) RECOMP_TODO(0x1400010B0, "div: true 128-bit numerator");\n'
        '    RECOMP_TODO(0x1400010C0, "in al, dx");\n')
    # The same code can be lifted twice, under two entries: count it once.
    (tmp_path / 'recomp_funcs_0001.c').write_text('    RECOMP_TODO(0x1400010A0, "bswap eax");\n')
    (tmp_path / 'recomp_dispatch.c').write_text('RECOMP_TODO(0x1, "not a function file")\n')
    todo = lift_game.scan_todo(str(tmp_path))
    assert sorted(todo) == [0x1400010A0, 0x1400010B0, 0x1400010C0]
    assert [lift_game.classify(todo[k])[0] for k in sorted(todo)] == ['missing', 'guard', 'data']
    s = lift_game.summarize({'functions': [{'is_thunk': True}, {'is_thunk': False}]},
                            {'functions': 3, 'lift_errors': 0, 'imports': 1, 'translation_units': 2}, todo)
    assert (s['functions_found'], s['of_them_jump_slots'], s['data_read_as_code']) == (2, 1, 1)
    assert s['missing_instructions'] == {'bswap': 1} and s['guards'] == {'div': 1}
    # The baseline holds exactly what a run reports.
    assert set(lift_game.load('baseline.json')) == set(s)


def test_layout_and_places():
    pins = [(10, 'Engine\\A\\a.cpp'), (20, 'Engine\\B\\b.cpp'), (30, 'LibExt\\SDL2\\src\\x.c'),
            (40, 'LibExt\\SDL2\\src\\y.c'), (50, 'Engine\\C\\c.cpp')]
    layout = code_map.runs(pins)
    assert layout == [['Engine', 10, 20], ['LibExt\\SDL2', 30, 40], ['Engine', 50, 50]]
    assert code_map.place(15, layout) == 'Engine'
    assert code_map.place(25, layout) == 'between Engine and LibExt\\SDL2'
    assert code_map.place(5, layout) == 'between the start and Engine'
    assert code_map.place(60, layout) == 'between Engine and the end'


def test_data_files():
    for digest, b in lift_game.load('known-builds.json').items():
        assert re.fullmatch('[0-9a-f]{64}', digest) and b['name']
    assert re.fullmatch('[0-9a-f]{40}', lift_game.load('toolkit.json')['commit'])
    assert json.dumps(lift_game.load('baseline.json'))
