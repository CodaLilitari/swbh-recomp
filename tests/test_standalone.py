"""Build identity and stale output checks using invented inputs only."""
import hashlib
import json
from pathlib import Path
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import lift_game as lift  # noqa: E402


def test_steam_identity_and_baseline_are_bound_to_bytes(monkeypatch, tmp_path):
    old = b'known test program'
    digest = hashlib.sha256(old).hexdigest()
    known = {digest: dict(name='old', requires_steam=True, baseline='baseline.json')}
    monkeypatch.setattr(lift, 'load', lambda name: known)
    exe = tmp_path / 'renamed.exe'
    out = tmp_path / 'output'
    exe.write_bytes(old)
    args = ['--exe', str(exe), '--out', str(out)]
    with pytest.raises(SystemExit, match='known Steam build'):
        lift.main(args + ['--any-build', '--standalone'])
    exe.write_bytes(b'unrecognized')
    with pytest.raises(SystemExit, match='No reference baseline'):
        lift.main(args + ['--any-build', '--check'])
    known[lift.sha256(exe)] = dict(name='other edition')
    with pytest.raises(SystemExit, match='No reference baseline'):
        lift.main(args + ['--check'])
    assert not out.exists()


def test_receipt_and_catalog(tmp_path):
    exe = tmp_path / 'test.exe'
    exe.write_bytes(b'first')
    catalog = tmp_path / 'catalog.json'
    catalog.write_text('{}')
    with pytest.raises(ValueError, match='No completed'):
        lift.verify_catalog(tmp_path, exe)
    receipt = dict(exe_sha256=lift.sha256(exe), catalog_sha256=lift.sha256(catalog))
    (tmp_path / 'lift-receipt.json').write_text(json.dumps(receipt))
    lift.verify_catalog(tmp_path, exe)
    exe.write_bytes(b'second')
    with pytest.raises(ValueError, match='executable differs'):
        lift.verify_catalog(tmp_path, exe)
    exe.write_bytes(b'first')
    catalog.write_text('{"changed":true}')
    with pytest.raises(ValueError, match='catalog has changed'):
        lift.verify_catalog(tmp_path, exe)


def test_output_is_fresh_and_external(tmp_path):
    path = lift.create_output(tmp_path / 'fresh')
    previous = path / 'summary.json'
    previous.write_text('keep')
    with pytest.raises(ValueError, match='new or empty'):
        lift.create_output(path)
    assert previous.read_text() == 'keep'
    (tmp_path / '.git').touch()
    with pytest.raises(ValueError, match='outside Git'):
        lift.create_output(tmp_path / 'nested')
