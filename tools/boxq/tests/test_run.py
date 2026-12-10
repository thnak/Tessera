# SPDX-License-Identifier: MIT
"""Real-process tests: the runner, signals and the parallel stress. One second sleeps at most."""

import json
import os
import subprocess
import sys
import tempfile
import unittest

from fakes import BOXQ

POSIX = os.name == "posix"


def boxq(env_dir, *args, extra_env=None, timeout=60):
    env = dict(os.environ)
    env.pop("BOXQ_LEASE", None)
    env.update(
        BOXQ_DIR=os.path.join(env_dir, "state"), BOXQ_TMP_ROOT=os.path.join(env_dir, "tmp"),
        BOXQ_TOTAL_CORES=str(min(os.cpu_count() or 1, 4)), BOXQ_RESERVED="none",
        BOXQ_MIN_FREE_GB="0", BOXQ_POLL="0.05",
    )
    env.update(extra_env or {})
    return subprocess.run([sys.executable, BOXQ, *args], env=env, capture_output=True, text=True,
                          timeout=timeout)


class RunTests(unittest.TestCase):
    def setUp(self):
        self._d = tempfile.TemporaryDirectory()
        self.addCleanup(self._d.cleanup)
        self.dir = self._d.name

    def test_env_exit_code_and_tmp_cleanup(self):
        code = "import os,sys;print(os.environ['BOXQ_JOBS'],os.environ['BOXQ_CORES']);" \
               "open(os.path.join(os.environ['BOXQ_TMP'],'f'),'w');print(os.environ['BOXQ_TMP']);sys.exit(7)"
        r = boxq(self.dir, "run", "--name", "t", "--cores", "1", "--", sys.executable, "-c", code)
        self.assertEqual(r.returncode, 7, r.stderr)
        jobs, cores, tmp = r.stdout.split()
        self.assertEqual(jobs, "1")
        self.assertEqual(len(cores.split("-")) <= 2, True)
        self.assertFalse(os.path.exists(tmp))  # deleted on release
        self.assertEqual(os.listdir(os.path.join(self.dir, "state", "leases")), [])

    def test_keep_and_missing_command(self):
        r = boxq(self.dir, "run", "--name", "k", "--keep", "--cores", "1", "--", sys.executable,
                 "-c", "import os;print(os.environ['BOXQ_TMP'])")
        self.assertTrue(os.path.isdir(r.stdout.strip()))
        r = boxq(self.dir, "run", "--name", "m", "--cores", "1", "--", "no-such-command-xyz")
        self.assertIn(r.returncode, (127, 1))
        self.assertEqual(os.listdir(os.path.join(self.dir, "state", "leases")), [])

    @unittest.skipUnless(POSIX, "process groups")
    def test_timeout_kills_command(self):
        r = boxq(self.dir, "run", "--name", "t", "--cores", "1", "--timeout", "1", "--", "sleep", "30")
        self.assertEqual(r.returncode, 124, r.stderr)
        self.assertEqual(os.listdir(os.path.join(self.dir, "state", "leases")), [])

    def test_wait_gives_up_with_73(self):
        hold = subprocess.Popen(
            [sys.executable, BOXQ, "run", "--name", "hold", "--exclusive", "--", sys.executable,
             "-c", "import time;time.sleep(8)"],
            env=dict(os.environ, BOXQ_DIR=os.path.join(self.dir, "state"),
                     BOXQ_TMP_ROOT=os.path.join(self.dir, "tmp"), BOXQ_MIN_FREE_GB="0",
                     BOXQ_TOTAL_CORES=str(min(os.cpu_count() or 1, 4)), BOXQ_RESERVED="none"))
        self.addCleanup(hold.wait)
        for _ in range(100):  # wait until the exclusive lease is running
            st = json.loads(boxq(self.dir, "status", "--json").stdout)
            if st["exclusive_holder"]:
                break
            subprocess.run([sys.executable, "-c", "import time;time.sleep(0.05)"])
        self.assertTrue(st["exclusive_holder"])
        r = boxq(self.dir, "run", "--name", "w", "--cores", "1", "--wait", "0.3", "--", "echo", "x")
        self.assertEqual(r.returncode, 73, r.stderr)
        r = boxq(self.dir, "wait-for", "--cores", "1", "--timeout", "0.2")
        self.assertEqual(r.returncode, 73)
        hold.terminate() if POSIX else hold.kill()

    def test_parallel_acquire_stress_never_double_assigns(self):
        out = os.path.join(self.dir, "log")
        os.makedirs(out)
        code = (
            "import os,sys,time,json;t0=time.time();time.sleep(0.05);t1=time.time();"
            "json.dump([os.environ['BOXQ_CORES'],t0,t1],open(os.path.join(sys.argv[1],os.environ['BOXQ_LEASE']),'w'))"
        )
        procs = []
        for i in range(14):
            env = dict(os.environ, BOXQ_DIR=os.path.join(self.dir, "state"),
                       BOXQ_TMP_ROOT=os.path.join(self.dir, "tmp"), BOXQ_MIN_FREE_GB="0",
                       BOXQ_TOTAL_CORES=str(min(os.cpu_count() or 1, 4)), BOXQ_RESERVED="none",
                       BOXQ_POLL="0.02")
            procs.append(subprocess.Popen(
                [sys.executable, BOXQ, "run", "--name", f"p{i}", "--cores", "1", "--", sys.executable,
                 "-c", code, out], env=env, stderr=subprocess.DEVNULL))
        self.assertEqual([p.wait(timeout=120) for p in procs], [0] * 14)
        runs = []
        for name in os.listdir(out):
            with open(os.path.join(out, name)) as f:
                runs.append(json.load(f))
        self.assertEqual(len(runs), 14)
        for i, (c1, a1, b1) in enumerate(runs):
            for c2, a2, b2 in runs[i + 1 :]:
                if c1 == c2:
                    self.assertTrue(b1 <= a2 or b2 <= a1, f"core {c1} double-assigned")
        self.assertEqual(os.listdir(os.path.join(self.dir, "state", "leases")), [])


if __name__ == "__main__":
    unittest.main()
