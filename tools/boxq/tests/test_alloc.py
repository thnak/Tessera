# SPDX-License-Identifier: MIT
import unittest

from fakes import BoxqTestCase  # noqa: F401  (adds the package to sys.path)
from boxqlib.alloc import estimate_wait, pick_cores, plan_grants, validate_request
from boxqlib.config import ConfigError, format_cpulist, parse_cpulist


class CpuListTests(unittest.TestCase):
    def test_round_trip(self):
        self.assertEqual(parse_cpulist("0-1,4,6-7"), [0, 1, 4, 6, 7])
        self.assertEqual(format_cpulist([2, 3, 4, 9]), "2-4,9")
        self.assertEqual(format_cpulist([]), "")

    def test_bad_list(self):
        with self.assertRaises(ConfigError):
            parse_cpulist("3-1")
        with self.assertRaises(ConfigError):
            parse_cpulist("a")

    def test_pick_prefers_contiguous_run(self):
        self.assertEqual(pick_cores([2, 3, 5, 6, 7], 3), [5, 6, 7])
        self.assertEqual(pick_cores([2, 4, 6], 2), [2, 4])
        self.assertIsNone(pick_cores([2], 2))


class AllocTests(BoxqTestCase):
    def poll_all(self):
        self.store.poll("")  # schedules everything that fits
        return self.states()

    def test_fifo_and_no_overlap(self):
        for n in "abc":
            self.lease(n, cores=2)
        st = self.poll_all()
        self.assertTrue(all(s == "running" for s, _ in st.values()))
        used = [c for _, cores in st.values() for c in cores]
        self.assertEqual(len(used), len(set(used)))
        self.assertTrue(set(used) <= set(range(2, 8)))
        self.assertEqual(sorted(used), [2, 3, 4, 5, 6, 7])

    def test_head_of_line_blocks_later_small_request(self):
        self.lease("big1", cores=4)
        self.lease("big2", cores=4)  # does not fit (2 free), waits
        self.lease("small", cores=1)  # would fit but is behind big2: strict FIFO
        st = self.poll_all()
        self.assertEqual(st["big1"][0], "running")
        self.assertEqual(st["big2"][0], "queued")
        self.assertEqual(st["small"][0], "queued")

    def test_exclusive_waits_for_running_and_blocks_newer(self):
        self.lease("a", cores=2)
        self.poll_all()
        self.lease("ex", exclusive=True, cores=0)
        self.lease("late", cores=1)
        st = self.poll_all()
        self.assertEqual((st["ex"][0], st["late"][0]), ("queued", "queued"))
        # a finishes; exclusive gets every leasable core, late still waits
        self.store.release(self.store.read_all()[0])
        st = self.poll_all()
        self.assertEqual(st["ex"], ("running", [2, 3, 4, 5, 6, 7]))
        self.assertEqual(st["late"][0], "queued")
        self.store.release(next(l for l in self.store.read_all() if l.name == "ex"))
        self.assertEqual(self.poll_all()["late"][0], "running")

    def test_fairness_cap_and_reserved(self):
        self.assertEqual(self.cfg.cap, 4)
        with self.assertRaises(ConfigError):
            validate_request(self.cfg, 5, [], False)
        self.assertEqual(validate_request(self.cfg, 5, [], True), 5)
        with self.assertRaises(ConfigError):
            validate_request(self.cfg, None, [0, 2], False)  # core 0 is reserved
        with self.assertRaises(ConfigError):
            validate_request(self.cfg, 9, [], True)

    def test_explicit_cpus_wait_until_free(self):
        self.lease("a", cpus=[4, 5])
        self.lease("b", cpus=[5, 6])
        st = self.poll_all()
        self.assertEqual(st["a"], ("running", [4, 5]))
        self.assertEqual(st["b"][0], "queued")

    def test_default_cores_clamped_to_cap(self):
        self.assertEqual(validate_request(self.cfg, None, [], False), 4)

    def test_estimate_wait_uses_expiry(self):
        self.lease("a", cores=4, timeout=600)
        self.lease("b", cores=2, timeout=100)
        self.poll_all()
        leases = self.store.read_all()
        now = self.sys.now()
        self.assertEqual(estimate_wait(self.cfg, leases, now, 2), 100)  # b ends first
        self.assertEqual(estimate_wait(self.cfg, leases, now, 4), 600)  # needs a's cores too
        self.assertEqual(estimate_wait(self.cfg, leases, now, 0, exclusive=True), 600)
        self.assertEqual(estimate_wait(self.cfg, [], now, 4), 0)


if __name__ == "__main__":
    unittest.main()
