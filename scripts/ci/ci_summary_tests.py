# SPDX-License-Identifier: MIT
"""Unit tests of ci_summary.py: the shared layout and the ccache statistics parser."""
import os
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ci_summary  # noqa: E402


class RenderTests(unittest.TestCase):
    def test_title_status_facts_notes(self):
        text = ci_summary.render({"title": "T", "status": "ok", "facts": [["a", 1]], "notes": ["n"]})
        self.assertTrue(text.startswith("### T\n"))
        self.assertIn("Status: **ok**", text)
        self.assertIn("| a | 1 |", text)
        self.assertIn("- n", text)

    def test_table_escapes_pipes_and_newlines(self):
        text = ci_summary.render({"title": "T", "tables": [{"headers": ["k"], "rows": [["a|b\nc"]]}]})
        self.assertIn("| a\\|b c |", text)

    def test_bad_status_is_rejected(self):
        with self.assertRaises(ValueError):
            ci_summary.render({"title": "T", "status": "great"})

    def test_raw_block_is_collapsed(self):
        text = ci_summary.render({"title": "T", "raw": "x\n"})
        self.assertIn("<details>", text)
        self.assertIn("x", text)


class CcacheTests(unittest.TestCase):
    def _run(self, stdout, code=0):
        proc = mock.Mock(returncode=code, stdout=stdout, stderr="")
        with mock.patch.object(ci_summary.subprocess, "run", return_value=proc):
            return ci_summary.ccache_spec("linux")

    def test_hit_rate_and_ok(self):
        spec = self._run("direct_cache_hit\t60\npreprocessed_cache_hit\t20\ncache_miss\t20\n"
                         "cache_size_kibibyte\t102400\nmax_cache_size_kibibyte\t1048576\n")
        self.assertEqual(spec["status"], "ok")
        self.assertEqual(spec["facts"][0], ["hit rate", "80.0 %"])
        self.assertEqual(spec["facts"][3], ["cache size", "100 MB"])

    def test_cold_build_warns(self):
        spec = self._run("cache_miss\t100\nmax_cache_size_kibibyte\t1048576\n")
        self.assertEqual(spec["status"], "warn")

    def test_full_cache_is_noted(self):
        spec = self._run("direct_cache_hit\t90\ncache_miss\t10\ncache_size_kibibyte\t1000000\n"
                         "max_cache_size_kibibyte\t1048576\n")
        self.assertTrue(spec["notes"])

    def test_missing_print_stats_falls_back_to_raw(self):
        spec = self._run("", code=2)
        self.assertEqual(spec["status"], "warn")
        self.assertIn("raw", spec)


class EmitTests(unittest.TestCase):
    def test_writes_to_the_step_summary_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "summary.md")
            with mock.patch.dict(os.environ, {"GITHUB_STEP_SUMMARY": path}):
                ci_summary.main(["--title", "T", "--fact", "k=v"])
            with open(path, encoding="utf-8") as handle:
                self.assertIn("| k | v |", handle.read())


if __name__ == "__main__":
    unittest.main()
