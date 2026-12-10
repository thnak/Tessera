# SPDX-License-Identifier: MIT
"""A fake System (clock, process table, nproc, disk) and helpers shared by the tests."""

import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from boxqlib.config import Config  # noqa: E402
from boxqlib.lease import Lease  # noqa: E402
from boxqlib.store import Store  # noqa: E402
from boxqlib.system import System  # noqa: E402

BOXQ = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "boxq")


class FakeSystem(System):
    def __init__(self, cores=8):
        self.t = 1000.0
        self.cores = cores
        self.alive = set()
        self.disk = {}
        self.slept = 0.0

    def now(self):
        return self.t

    def sleep(self, seconds):
        self.t += seconds
        self.slept += seconds

    def total_cores(self):
        return self.cores

    def pid_token(self, pid):
        return None

    def pid_alive(self, pid, token=None):
        return pid in self.alive

    def disk_free_gb(self, path):
        return self.disk.get(path, (500.0, 1000.0))

    def loadavg(self):
        return [1.0, 2.0, 3.0]

    def meminfo_mb(self):
        return {"total_mb": 64000.0, "available_mb": 32000.0}

    def wrap_command(self, cores, nice, cmd):
        return list(cmd)


class BoxqTestCase(unittest.TestCase):
    """8 fake cores, cores 0-1 reserved: 6 leasable, fairness cap 4."""

    def setUp(self):
        self._dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._dir.cleanup)
        root = self._dir.name
        self.cfg = Config(
            state_dir=os.path.join(root, "state"),
            tmp_root=os.path.join(root, "tmp"),
            total_cores=8,
            reserved=frozenset({0, 1}),
            disk_paths=("/", "/tmp"),
        )
        self.sys = FakeSystem(8)
        self.store = Store(self.cfg, self.sys)
        self._pid = 100

    def lease(self, name="a", cores=2, exclusive=False, cpus=(), timeout=None, ttl=3600, alive=True):
        self._pid += 1
        if alive:
            self.sys.alive.add(self._pid)
        want = cores if not exclusive or cores else len(self.cfg.usable)
        return self.store.enqueue(
            Lease(id="", seq=0, name=name, pid=self._pid, command=["true"], want_cores=want,
                  exclusive=exclusive, cpus=list(cpus), ttl=ttl, timeout=timeout)
        )

    def states(self):
        return {l.name: (l.state, l.cores) for l in self.store.read_all()}
