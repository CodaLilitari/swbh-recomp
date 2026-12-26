"""Offline tests for the Windows runner's comparison and output rules."""
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from check_host import external_root, markers  # noqa: E402


def test_run_isolation(tmp_path):
    external = tmp_path / 'external'
    a, b = external_root(external), external_root(external)
    assert a != b and a.parent == b.parent == external.resolve()
    repo = tmp_path / 'fake'
    repo.mkdir()
    (repo / '.git').touch()  # Includes worktrees where .git is a file.
    with pytest.raises(ValueError):
        external_root(repo / 'nested' / 'outputs')
    assert not (repo / 'nested').exists()


def test_runs_must_have_the_same_evidence():
    keys = ['heap ok', 'static ok']
    assert markers('[host] log\nheap ok 1\nstatic ok 1\n', keys) == ['heap ok 1', 'static ok 1']
    for text in ('', 'heap ok', 'heap ok\nheap ok', 'static ok\nheap ok',
                 'heap ok\nstatic ok\nheap ok', '[log] heap ok\nstatic ok'):
        with pytest.raises(ValueError):
            markers(text, keys)
