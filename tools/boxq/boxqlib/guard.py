# SPDX-License-Identifier: MIT
"""Disk guard: refuse to start work when the box is nearly out of space."""

from __future__ import annotations

import os
from typing import List, Tuple

from .config import Config
from .lease import RUNNING, Lease


def disk_problems(cfg: Config, system, leases: List[Lease], extra_gb: float = 0.0) -> List[str]:
    """One line per guarded path with less free space than min_free_gb plus declared needs."""
    declared = sum(l.disk_gb for l in leases if l.state == RUNNING)
    need = cfg.min_free_gb + declared + extra_gb
    out = []
    for path in cfg.disk_paths:
        usage = system.disk_free_gb(path)
        if usage is not None and usage[0] < need:
            out.append(f"{path}: {usage[0]:.1f} GB free, need {need:.1f} GB")
    return out


def dir_size(path: str) -> int:
    total = 0
    for root, dirs, files in os.walk(path, onerror=lambda e: None):
        for f in files:
            try:
                total += os.lstat(os.path.join(root, f)).st_size
            except OSError:
                pass
    return total


def largest_tmp_dirs(cfg: Config, top: int = 5) -> List[Tuple[int, str]]:
    sizes = []
    try:
        names = os.listdir(cfg.tmp_root)
    except OSError:
        return []
    for name in names:
        path = os.path.join(cfg.tmp_root, name)
        if os.path.isdir(path) and not os.path.islink(path):
            sizes.append((dir_size(path), path))
    return sorted(sizes, reverse=True)[:top]


def refusal_message(cfg: Config, problems: List[str]) -> str:
    lines = [f"boxq: refusing to start, not enough free disk (guard: {cfg.min_free_gb:g} GB):"]
    lines += [f"  {p}" for p in problems]
    big = largest_tmp_dirs(cfg)
    if big:
        lines.append(f"largest boxq tmp dirs under {cfg.tmp_root}:")
        lines += [f"  {size / 2**30:7.2f} GB  {path}" for size, path in big]
    lines.append("free space (boxq clean removes dirs of finished leases), or lower BOXQ_MIN_FREE_GB.")
    return "\n".join(lines)
