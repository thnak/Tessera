# SPDX-License-Identifier: MIT
"""Configuration: BOXQ_* environment variables over an optional JSON file next to the state dir."""

from __future__ import annotations

import json
import os
import tempfile
from dataclasses import dataclass, field
from typing import Dict, FrozenSet, List, Mapping, Optional, Tuple

DEFAULT_RESERVED = "0-1"
DEFAULT_TTL_S = 4 * 3600
DEFAULT_MIN_FREE_GB = 15.0
DEFAULT_MAX_SHARE = 0.75
DEFAULT_CORES = 4
EXIT_USAGE = 64
EXIT_DISK = 75
EXIT_QUEUE_TIMEOUT = 73
EXIT_RUN_TIMEOUT = 124


class ConfigError(ValueError):
    pass


def parse_cpulist(text: str) -> List[int]:
    """Parses "0-1,4,6-7" into a sorted, de-duplicated list of cpu numbers."""
    out = set()
    for part in text.replace(" ", "").split(","):
        if not part:
            continue
        try:
            if "-" in part:
                lo_s, hi_s = part.split("-", 1)
                lo, hi = int(lo_s), int(hi_s)
                if hi < lo:
                    raise ValueError
                out.update(range(lo, hi + 1))
            else:
                out.add(int(part))
        except ValueError:
            raise ConfigError(f"bad cpu list {text!r}") from None
    if any(c < 0 for c in out):
        raise ConfigError(f"bad cpu list {text!r}")
    return sorted(out)


def format_cpulist(cores) -> str:
    """Inverse of parse_cpulist, collapsing runs: [2,3,4,9] -> "2-4,9"."""
    cores = sorted(set(cores))
    parts = []
    i = 0
    while i < len(cores):
        j = i
        while j + 1 < len(cores) and cores[j + 1] == cores[j] + 1:
            j += 1
        parts.append(str(cores[i]) if i == j else f"{cores[i]}-{cores[j]}")
        i = j + 1
    return ",".join(parts)


@dataclass(frozen=True)
class Config:
    state_dir: str
    tmp_root: str
    total_cores: int
    reserved: FrozenSet[int] = frozenset()
    min_free_gb: float = DEFAULT_MIN_FREE_GB
    ttl: int = DEFAULT_TTL_S
    max_share: float = DEFAULT_MAX_SHARE
    poll: float = 2.0
    default_cores: int = DEFAULT_CORES
    grace: int = 30
    disk_paths: Tuple[str, ...] = ("/", "/tmp")

    @property
    def usable(self) -> List[int]:
        return [c for c in range(self.total_cores) if c not in self.reserved]

    @property
    def cap(self) -> int:
        """Most cores one non-exclusive lease may hold (the fairness cap)."""
        return max(1, int(len(self.usable) * self.max_share))


def _default_state_dir() -> str:
    if os.name == "nt":
        return os.path.join(tempfile.gettempdir(), "boxq")
    return "/var/tmp/boxq"


def _default_tmp_root() -> str:
    return os.path.join(tempfile.gettempdir() if os.name == "nt" else "/tmp", "boxq")


def _read_file(path: str) -> Dict[str, object]:
    try:
        with open(path, encoding="utf-8") as f:
            data = json.load(f)
    except FileNotFoundError:
        return {}
    except (OSError, ValueError) as e:
        raise ConfigError(f"cannot read config file {path}: {e}") from None
    if not isinstance(data, dict):
        raise ConfigError(f"config file {path} must hold a JSON object")
    return data


def load_config(env: Mapping[str, str], total_cores: int) -> Config:
    """Environment wins over the file. File keys are the env names without BOXQ_, lower case."""
    state_dir = env.get("BOXQ_DIR") or _default_state_dir()
    path = env.get("BOXQ_CONFIG") or state_dir.rstrip("/\\") + ".json"
    file_cfg = _read_file(path)

    def get(key: str, default):
        raw = env.get("BOXQ_" + key.upper())
        if raw is None:
            raw = file_cfg.get(key)
        if raw is None or raw == "":
            return default
        try:
            return type(default)(raw) if not isinstance(default, str) else str(raw)
        except (TypeError, ValueError):
            raise ConfigError(f"bad value for BOXQ_{key.upper()}: {raw!r}") from None

    total = int(get("total_cores", total_cores))
    raw_reserved = str(get("reserved", DEFAULT_RESERVED))
    reserved = frozenset(
        c for c in parse_cpulist("" if raw_reserved == "none" else raw_reserved) if c < total
    )
    tmp_root = str(get("tmp_root", _default_tmp_root()))
    share = float(get("max_share", DEFAULT_MAX_SHARE))
    if not 0.0 < share <= 1.0:
        raise ConfigError("BOXQ_MAX_SHARE must be in (0, 1]")
    default_paths = "/,/tmp" if os.name != "nt" else tempfile.gettempdir()
    disk_paths = tuple(p for p in str(get("disk_paths", default_paths)).split(",") if p)
    cfg = Config(
        state_dir=state_dir,
        tmp_root=tmp_root,
        total_cores=total,
        reserved=reserved,
        min_free_gb=float(get("min_free_gb", DEFAULT_MIN_FREE_GB)),
        ttl=int(get("ttl", DEFAULT_TTL_S)),
        max_share=share,
        poll=float(get("poll", 2.0)),
        default_cores=int(get("default_cores", DEFAULT_CORES)),
        disk_paths=disk_paths,
    )
    if not cfg.usable:
        raise ConfigError("no usable cores: BOXQ_RESERVED covers every core")
    return cfg
