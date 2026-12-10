# SPDX-License-Identifier: MIT
import json
import os
import unittest
from unittest import mock

from fakes import BOXQ, BoxqTestCase, FakeSystem
from boxqlib import cli
from boxqlib.config import EXIT_DISK, load_config
from boxqlib.store import KEEP_MARKER, clean_orphans

SCHEMA_KEYS = {
    "schema", "usable_count", "host", "time", "total_cores", "reserved", "usable", "free_cores", "free_count",
    "max_lease_cores", "exclusive_holder", "running", "queue", "grantable_now", "load_avg",
    "memory", "disk", "disk_guard", "estimated_wait_s",
}


class StoreTests(BoxqTestCase):
    def test_dead_pid_and_ttl_cleanup(self):
        dead = self.lease("dead", cores=2, alive=False)
        slow = self.lease("slow", cores=2, timeout=100)
        ok = self.lease("ok", cores=2)
        self.store.poll(ok.id)
        # the dead owner never got cores; the others run
        self.assertEqual(sorted(self.states()), ["ok", "slow"])
        self.sys.t += 100 + self.cfg.grace - 1
        self.store.poll(ok.id)
        self.assertIn("slow", self.states())
        self.sys.t += 2
        self.store.poll(ok.id)
        self.assertEqual(sorted(self.states()), ["ok"])  # slow expired past the grace window
        self.assertFalse(os.path.exists(slow.tmp_dir))
        self.assertIsNone(self.store.get(dead.id))

    def test_cores_freed_when_owner_dies(self):
        a = self.lease("a", cores=4)
        b = self.lease("b", cores=4)
        self.store.poll(a.id)
        self.assertEqual(self.states()["b"][0], "queued")
        self.sys.alive.discard(a.pid)
        self.store.poll(b.id)
        self.assertEqual(self.states(), {"b": ("running", [2, 3, 4, 5])})

    def test_release_removes_tmp_unless_kept(self):
        a = self.lease("a")
        k = self.lease("k")
        k.keep = True
        self.store.poll(a.id)
        a, k = self.store.get(a.id), self.store.get(k.id)
        k.keep = True
        self.assertTrue(os.path.isdir(a.tmp_dir))
        self.store.release(a)
        self.store.release(k)
        self.assertFalse(os.path.exists(a.tmp_dir))
        self.assertTrue(os.path.exists(os.path.join(k.tmp_dir, KEEP_MARKER)))

    def test_clean_only_orphans_under_tmp_root(self):
        a = self.lease("a")
        self.store.poll(a.id)
        orphan = os.path.join(self.cfg.tmp_root, "gone-000999")
        kept = os.path.join(self.cfg.tmp_root, "kept-000998")
        os.makedirs(orphan)
        os.makedirs(kept)
        open(os.path.join(kept, KEEP_MARKER), "w").close()
        outside = os.path.join(self._dir.name, "outside")
        os.makedirs(outside)
        removed = clean_orphans(self.store)
        self.assertEqual(removed, [orphan])
        self.assertTrue(os.path.isdir(kept) and os.path.isdir(outside))
        self.assertTrue(os.path.isdir(self.store.get(a.id).tmp_dir))
        self.assertEqual(clean_orphans(self.store, include_kept=True), [kept])

    def test_lease_file_fields(self):
        a = self.lease("who/what", cores=3)
        self.store.poll(a.id)
        with open(os.path.join(self.store.leases_dir, a.id + ".json"), encoding="utf-8") as f:
            data = json.load(f)
        for key in ("id", "name", "pid", "command", "cores", "exclusive", "started", "expires",
                    "tmp_dir", "state"):
            self.assertIn(key, data)
        self.assertEqual(data["state"], "running")
        self.assertIn("who_what-" + a.id, data["tmp_dir"])


class CliTests(BoxqTestCase):
    def setUp(self):
        super().setUp()
        self.sys.alive.add(os.getpid())  # the in-process runner is the lease owner

    def run_cli(self, argv, system=None):
        env = {"BOXQ_DISK_PATHS": "/,/tmp", "BOXQ_DIR": self.cfg.state_dir, "BOXQ_TMP_ROOT": self.cfg.tmp_root,
               "BOXQ_TOTAL_CORES": "8", "BOXQ_POLL": "0.01"}
        with mock.patch.dict(os.environ, env, clear=False):
            return cli.main(argv, system or self.sys)

    def test_disk_guard_refuses_with_75(self):
        self.sys.disk["/tmp"] = (14.0, 31.0)
        os.makedirs(os.path.join(self.cfg.tmp_root, "big-000001"))
        with mock.patch("sys.stderr") as err:
            rc = self.run_cli(["run", "--name", "x", "--cores", "1", "--", "true"])
        self.assertEqual(rc, EXIT_DISK)
        text = "".join(c.args[0] for c in err.write.call_args_list)
        self.assertIn("/tmp: 14.0 GB free", text)
        self.assertIn("big-000001", text)
        self.assertEqual(self.store.read_all(), [])  # nothing was enqueued

    def test_disk_guard_counts_declared_disk(self):
        self.sys.disk["/"] = (40.0, 100.0)
        with mock.patch("sys.stderr"):
            self.assertEqual(
                self.run_cli(["run", "--name", "x", "--disk-gb", "30", "--", "true"]), EXIT_DISK)

    def test_usage_errors(self):
        with mock.patch("sys.stderr"):
            self.assertEqual(self.run_cli(["run", "--name", "x", "--cores", "5", "--", "true"]), 64)
            self.assertEqual(self.run_cli(["run", "--name", "x"]), 64)

    def test_status_json_schema_and_exit_zero(self):
        a = self.lease("a", cores=2)
        self.lease("b", cores=4)
        self.lease("c", cores=4)
        self.store.poll(a.id)
        with mock.patch("sys.stdout") as out:
            rc = self.run_cli(["status", "--json"])
        self.assertEqual(rc, 0)
        data = json.loads("".join(c.args[0] for c in out.write.call_args_list))
        self.assertEqual(set(data), SCHEMA_KEYS)
        self.assertEqual(data["usable"], "2-7")
        self.assertEqual([r["name"] for r in data["running"]], ["a", "b"])
        self.assertEqual([q["position"] for q in data["queue"]], [1])
        self.assertEqual(data["queue"][0]["name"], "c")
        self.assertIn("exclusive", data["estimated_wait_s"])

    def test_status_survives_broken_state(self):
        os.makedirs(self.store.leases_dir)
        with open(os.path.join(self.store.leases_dir, "x.json"), "w") as f:
            f.write("{not json")
        with mock.patch("sys.stdout"):
            self.assertEqual(self.run_cli(["status"]), 0)
        with mock.patch("sys.stdout"), mock.patch("sys.stderr"):
            with mock.patch.dict(os.environ, {"BOXQ_RESERVED": "x"}):
                self.assertEqual(cli.main(["status"], self.sys), 0)

    def test_config_env_over_file(self):
        with open(self.cfg.state_dir + ".json", "w") as f:
            json.dump({"reserved": "0-3", "min_free_gb": 5}, f)
        base = {"BOXQ_DIR": self.cfg.state_dir}
        cfg = load_config(base, 28)
        self.assertEqual((sorted(cfg.reserved), cfg.min_free_gb), ([0, 1, 2, 3], 5.0))
        cfg = load_config(dict(base, BOXQ_RESERVED="none", BOXQ_MIN_FREE_GB="20"), 28)
        self.assertEqual((len(cfg.usable), cfg.min_free_gb), (28, 20.0))


if __name__ == "__main__":
    unittest.main()
