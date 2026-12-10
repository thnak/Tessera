# SPDX-License-Identifier: MIT
"""One lease = one JSON file. Written atomically (temp file + rename)."""

from __future__ import annotations

import json
import os
import re
from dataclasses import asdict, dataclass, field, fields
from typing import List, Optional

QUEUED = "queued"
RUNNING = "running"


@dataclass
class Lease:
    id: str
    seq: int
    name: str
    pid: int
    command: List[str]
    want_cores: int
    exclusive: bool = False
    cpus: List[int] = field(default_factory=list)  # explicit --cpus request
    cores: List[int] = field(default_factory=list)  # assigned once running
    pid_token: Optional[str] = None
    disk_gb: float = 0.0
    sudo_perf: bool = False
    ttl: int = 0
    timeout: Optional[int] = None
    queued_at: float = 0.0
    started: Optional[float] = None
    expires: Optional[float] = None
    tmp_dir: str = ""
    keep: bool = False
    state: str = QUEUED

    @property
    def duration(self) -> int:
        """How long the lease may run: its --timeout, else its ttl."""
        return self.timeout if self.timeout else self.ttl

    def to_json(self) -> str:
        return json.dumps(asdict(self), indent=1, sort_keys=True)

    @classmethod
    def from_json(cls, text: str) -> "Lease":
        data = json.loads(text)
        known = {f.name for f in fields(cls)}
        return cls(**{k: v for k, v in data.items() if k in known})


def safe_name(name: str) -> str:
    return re.sub(r"[^A-Za-z0-9._-]", "_", name)[:40] or "anon"


def write_atomic(path: str, text: str) -> None:
    tmp = f"{path}.{os.getpid()}.tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(text)
    os.replace(tmp, path)
