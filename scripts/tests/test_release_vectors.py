#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The vectors the C++ updater also runs (issue #1862): one decision table, two clients."""

from __future__ import annotations

import copy
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

from release_client import plan_update  # noqa: E402

VECTORS = json.loads(
    (ROOT / "tests" / "unit" / "update" / "plan_vectors.json").read_text(encoding="utf-8")
)["vectors"]
CHANNELS = json.loads((ROOT / "release" / "channels.json").read_text(encoding="utf-8"))


class SharedPlanVectors(unittest.TestCase):
    def test_every_vector(self) -> None:
        for case in VECTORS:
            with self.subTest(case["name"]):
                channels = copy.deepcopy(CHANNELS)
                if case["signedDowngrades"]:
                    channels["downgrade"]["policy"] = "signed"
                releases = []
                release = case["release"]
                if release is not None:
                    artifacts = [{"platform": "linux-x86_64"}] if release["artifact"] else []
                    releases.append(
                        {
                            "channel": case["targetChannel"] or case["installedChannel"],
                            "version": release["version"],
                            "signature": "s" if release["signed"] else None,
                            "artifacts": artifacts,
                        }
                    )
                decision = plan_update(
                    channels,
                    {"releases": releases},
                    installed_channel=case["installedChannel"],
                    installed_version=case["installedVersion"],
                    platform="linux-x86_64",
                    target_channel=case["targetChannel"] or None,
                    consent=case["consent"],
                    signature_verified=case["signatureVerified"],
                    allow_downgrade=case["allowDowngrade"],
                )
                expected = case["expect"]
                self.assertEqual(
                    (decision.kind, decision.reason, decision.apply_mode),
                    (expected["kind"], expected["reason"], expected["applyMode"]),
                )


if __name__ == "__main__":
    unittest.main()
