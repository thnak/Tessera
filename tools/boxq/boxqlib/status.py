# SPDX-License-Identifier: MIT
"""boxq status and wait-for: read-only views of the state directory."""

from __future__ import annotations

import socket
from typing import Any, Dict, List, Optional

from .alloc import estimate_wait, is_stale, plan_grants
from .config import Config, format_cpulist
from .guard import disk_problems
from .lease import QUEUED, RUNNING, Lease
from .store import Store

SCHEMA = 1


def live_leases(cfg: Config, system, store: Store) -> List[Lease]:
    """Leases as the allocator would see them after cleanup, without deleting anything."""
    now = system.now()
    return [l for l in store.read_all() if not is_stale(l, system, now, cfg.grace)]


def _view(l: Lease, now: float) -> Dict[str, Any]:
    return {
        "id": l.id,
        "name": l.name,
        "pid": l.pid,
        "command": " ".join(l.command)[:200],
        "state": l.state,
        "cores": format_cpulist(l.cores),
        "ncores": len(l.cores),
        "want_cores": l.want_cores,
        "exclusive": l.exclusive,
        "sudo_perf": l.sudo_perf,
        "disk_gb": l.disk_gb,
        "queued_at": l.queued_at,
        "started": l.started,
        "expires": l.expires,
        "remaining_s": None if l.expires is None else max(0, round(l.expires - now)),
        "tmp_dir": l.tmp_dir,
    }


def gather(cfg: Config, system, store: Store, want: Optional[int] = None) -> Dict[str, Any]:
    now = system.now()
    leases = live_leases(cfg, system, store)
    running = [l for l in leases if l.state == RUNNING]
    queued = sorted((l for l in leases if l.state == QUEUED), key=lambda l: l.seq)
    used = {c for l in running for c in l.cores}
    free = [c for c in cfg.usable if c not in used]
    holder = next((l for l in running if l.exclusive), None)
    sizes = {"1": 1, "4": 4, "8": 8, str(cfg.cap): cfg.cap}
    if want:
        sizes[str(want)] = want
    est = {k: round(estimate_wait(cfg, leases, now, n)) for k, n in sizes.items()}
    est["exclusive"] = round(estimate_wait(cfg, leases, now, 0, exclusive=True))
    disk = {}
    for path in cfg.disk_paths:
        usage = system.disk_free_gb(path)
        if usage:
            disk[path] = {"free_gb": round(usage[0], 1), "total_gb": round(usage[1], 1)}
    problems = disk_problems(cfg, system, leases)
    pending = plan_grants(cfg, leases)
    return {
        "schema": SCHEMA,
        "host": socket.gethostname(),
        "time": now,
        "total_cores": cfg.total_cores,
        "reserved": format_cpulist(cfg.reserved),
        "usable": format_cpulist(cfg.usable),
        "usable_count": len(cfg.usable),
        "free_cores": format_cpulist(free),
        "free_count": len(free),
        "max_lease_cores": cfg.cap,
        "exclusive_holder": None if holder is None else {"id": holder.id, "name": holder.name},
        "running": [_view(l, now) for l in running],
        "queue": [dict(_view(l, now), position=i + 1, waiting_s=round(now - l.queued_at))
                  for i, l in enumerate(queued)],
        "grantable_now": sorted(pending),
        "load_avg": system.loadavg(),
        "memory": system.meminfo_mb(),
        "disk": disk,
        "disk_guard": {"min_free_gb": cfg.min_free_gb, "ok": not problems, "problems": problems},
        "estimated_wait_s": est,
    }


def _dur(s: Optional[float]) -> str:
    if s is None:
        return "-"
    s = int(s)
    return f"{s // 3600}h{s % 3600 // 60:02d}m" if s >= 3600 else f"{s // 60}m{s % 60:02d}s"


def render(d: Dict[str, Any]) -> str:
    out = [
        f"boxq on {d['host']}: {d['total_cores']} cores, reserved {d['reserved'] or 'none'}, "
        f"free {d['free_cores'] or 'none'} ({d['free_count']} of {d['usable_count']} leasable; "
        f"one lease max {d['max_lease_cores']} unless --exclusive)"
    ]
    if d["exclusive_holder"]:
        h = d["exclusive_holder"]
        out.append(f"EXCLUSIVE held by {h['name']} (lease {h['id']}): nothing else can start")
    out.append("running:" if d["running"] else "running: none")
    for l in d["running"]:
        out.append(
            f"  {l['id']} {l['name']} cores {l['cores']}{' EXCL' if l['exclusive'] else ''} "
            f"left {_dur(l['remaining_s'])} pid {l['pid']}: {l['command'][:70]}"
        )
    out.append("queue:" if d["queue"] else "queue: empty")
    for l in d["queue"]:
        out.append(
            f"  #{l['position']} {l['id']} {l['name']} wants "
            f"{'ALL (exclusive)' if l['exclusive'] else l['want_cores']} waiting {_dur(l['waiting_s'])}"
        )
    la, mem = d["load_avg"], d["memory"]
    out.append(
        "load " + (" ".join(str(x) for x in la) if la else "?")
        + (f"; memory {mem['available_mb'] / 1024:.1f} of {mem['total_mb'] / 1024:.1f} GB available" if mem else "")
    )
    if la:
        leased = sum(l["ncores"] for l in d["running"])
        if la[0] - leased >= 2:
            out.append(f"note: load {la[0]} is about {la[0] - leased:.0f} above leased cores: "
                       "unleased work is running (ask the owner or lease fewer cores)")
    out.append("disk free: " + ", ".join(f"{p} {v['free_gb']} GB" for p, v in d["disk"].items()))
    g = d["disk_guard"]
    if not g["ok"]:
        out.append(f"DISK GUARD WOULD REFUSE (min {g['min_free_gb']:g} GB): " + "; ".join(g["problems"]))
    est = d["estimated_wait_s"]
    out.append(
        "est. wait (upper bound): "
        + ", ".join(f"{k} cores {_dur(v)}" if k != "exclusive" else f"exclusive {_dur(v)}" for k, v in est.items())
    )
    return "\n".join(out)


def would_start_now(cfg: Config, system, store: Store, n: int, exclusive: bool) -> bool:
    return estimate_wait(cfg, live_leases(cfg, system, store), system.now(), n, exclusive) == 0
