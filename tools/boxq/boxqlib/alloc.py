# SPDX-License-Identifier: MIT
"""Pure allocation and wait estimation. No I/O: easy to test with a fake clock."""

from __future__ import annotations

from typing import Dict, Iterable, List, Optional, Sequence, Set

from .config import Config, ConfigError, format_cpulist
from .lease import QUEUED, RUNNING, Lease


def pick_cores(free: Iterable[int], n: int) -> Optional[List[int]]:
    """n cores from free: the first contiguous run if there is one, else the lowest n."""
    free = sorted(free)
    if n <= 0 or len(free) < n:
        return None
    for i in range(len(free) - n + 1):
        if free[i + n - 1] - free[i] == n - 1:
            return free[i : i + n]
    return free[:n]


def validate_request(cfg: Config, cores: Optional[int], cpus: Sequence[int], exclusive: bool) -> int:
    """Returns the core count to lease or raises ConfigError with a message for the user."""
    usable = set(cfg.usable)
    if cpus:
        bad = sorted(set(cpus) - usable)
        if bad:
            raise ConfigError(
                f"cpus {format_cpulist(bad)} are not leasable "
                f"(usable: {format_cpulist(usable)}; reserved: {format_cpulist(cfg.reserved) or 'none'})"
            )
        n = len(set(cpus))
    elif exclusive and cores is None:
        n = len(usable)
    else:
        n = cores if cores is not None else min(cfg.default_cores, cfg.cap)
    if n < 1:
        raise ConfigError("a lease needs at least 1 core")
    if n > len(usable):
        raise ConfigError(f"{n} cores requested but only {len(usable)} are leasable")
    if n > cfg.cap and not exclusive:
        raise ConfigError(
            f"{n} cores is above the fairness cap of {cfg.cap} "
            f"({int(cfg.max_share * 100)} percent of {len(usable)}); use --exclusive for the whole box"
        )
    return n


def plan_grants(cfg: Config, leases: Sequence[Lease]) -> Dict[str, List[int]]:
    """Strict FIFO: queued leases get cores in seq order and the first one that cannot start
    stops the scan, so an exclusive request is never starved by smaller newer ones."""
    usable = set(cfg.usable)
    running = [l for l in leases if l.state == RUNNING]
    used: Set[int] = set()
    for l in running:
        used.update(l.cores)
    n_running = len(running)
    exclusive_running = any(l.exclusive for l in running)
    grants: Dict[str, List[int]] = {}
    for l in sorted((l for l in leases if l.state == QUEUED), key=lambda x: x.seq):
        if exclusive_running:
            break
        if l.exclusive:
            if n_running:
                break
            cores = list(l.cpus) or pick_cores(usable, l.want_cores)
        else:
            free = usable - used
            if l.cpus:
                cores = list(l.cpus) if set(l.cpus) <= free else None
            else:
                cores = pick_cores(free, l.want_cores)
        if not cores:
            break
        grants[l.id] = cores
        used.update(cores)
        n_running += 1
        exclusive_running = l.exclusive
    return grants


def estimate_wait(
    cfg: Config, leases: Sequence[Lease], now: float, n: int, exclusive: bool = False
) -> float:
    """Seconds until a new request of n cores would start, assuming every lease runs to its
    expiry (an upper bound: most jobs end earlier). 0 means it would start now."""
    usable = len(cfg.usable)
    runs = []  # (end, cores, exclusive)
    for l in leases:
        if l.state == RUNNING:
            runs.append((max(now, l.expires or now + l.duration), len(l.cores), l.exclusive))
    queue = [
        (len(l.cpus) or l.want_cores, l.exclusive, l.duration)
        for l in sorted((l for l in leases if l.state == QUEUED), key=lambda x: x.seq)
    ]
    queue.append((usable if exclusive and n <= 0 else n, exclusive, 0))
    t = now
    for i, (need, excl, duration) in enumerate(queue):
        need = min(need, usable)
        while True:
            free = usable - sum(r[1] for r in runs)
            blocked = any(r[2] for r in runs)
            fits = not blocked and ((excl and not runs) or (not excl and free >= need))
            if fits or not runs:
                break
            runs.sort()
            end, _, _ = runs.pop(0)
            t = max(t, end)
        if i == len(queue) - 1:
            return max(0.0, t - now)
        runs.append((t + duration, need, excl))
    return 0.0


def is_stale(lease: Lease, system, now: float, grace: int) -> Optional[str]:
    """Reason a lease must be dropped, or None. Dead owner, or expired past the grace window."""
    if not system.pid_alive(lease.pid, lease.pid_token):
        return "owner process is gone"
    if lease.state == RUNNING and lease.expires is not None and now > lease.expires + grace:
        return "ttl expired"
    return None
