# SPDX-License-Identifier: MIT
"""The state directory: one JSON file per lease under an flock-protected critical section."""

from __future__ import annotations

import os
import shutil
import time
from contextlib import contextmanager
from typing import Iterator, List, Optional

from .alloc import is_stale, plan_grants
from .config import Config
from .lease import QUEUED, RUNNING, Lease, safe_name, write_atomic

KEEP_MARKER = ".boxq-keep"


@contextmanager
def _file_lock(path: str) -> Iterator[None]:
    fd = os.open(path, os.O_RDWR | os.O_CREAT, 0o666)
    try:
        if os.name == "nt":
            import msvcrt

            while True:
                try:
                    msvcrt.locking(fd, msvcrt.LK_NBLCK, 1)
                    break
                except OSError:
                    time.sleep(0.01)
        else:
            import fcntl

            fcntl.flock(fd, fcntl.LOCK_EX)
        try:
            yield
        finally:
            if os.name == "nt":
                msvcrt.locking(fd, msvcrt.LK_UNLCK, 1)
    finally:
        os.close(fd)  # closing drops the flock too


class Store:
    def __init__(self, cfg: Config, system) -> None:
        self.cfg = cfg
        self.system = system
        self.leases_dir = os.path.join(cfg.state_dir, "leases")

    def ensure_dirs(self) -> None:
        for path in (self.cfg.state_dir, self.leases_dir):
            if not os.path.isdir(path):
                os.makedirs(path, exist_ok=True)
                try:
                    os.chmod(path, 0o1777)  # shared box: any agent account may add leases
                except OSError:
                    pass

    @contextmanager
    def lock(self) -> Iterator[None]:
        self.ensure_dirs()
        with _file_lock(os.path.join(self.cfg.state_dir, "lock")):
            yield

    def _path(self, lease_id: str) -> str:
        return os.path.join(self.leases_dir, lease_id + ".json")

    def read_all(self) -> List[Lease]:
        """Lock-free read (writes are atomic renames). Corrupt files are skipped."""
        out = []
        try:
            names = os.listdir(self.leases_dir)
        except OSError:
            return out
        for name in names:
            if not name.endswith(".json"):
                continue
            try:
                with open(os.path.join(self.leases_dir, name), encoding="utf-8") as f:
                    out.append(Lease.from_json(f.read()))
            except (OSError, ValueError, TypeError):
                continue
        return sorted(out, key=lambda l: l.seq)

    def get(self, lease_id: str) -> Optional[Lease]:
        for l in self.read_all():
            if l.id == lease_id:
                return l
        return None

    def write(self, lease: Lease) -> None:
        write_atomic(self._path(lease.id), lease.to_json())
        try:
            os.chmod(self._path(lease.id), 0o666)
        except OSError:
            pass

    def _next_seq(self) -> int:
        path = os.path.join(self.cfg.state_dir, "seq")
        try:
            with open(path, encoding="utf-8") as f:
                seq = int(f.read().strip() or 0) + 1
        except (OSError, ValueError):
            seq = max([l.seq for l in self.read_all()] + [0]) + 1
        write_atomic(path, str(seq))
        return seq

    def enqueue(self, lease: Lease) -> Lease:
        """Assigns id and seq (FIFO position) and files the lease as queued."""
        with self.lock():
            lease.seq = self._next_seq()
            lease.id = f"{lease.seq:06d}"
            lease.queued_at = self.system.now()
            lease.state = QUEUED
            lease.tmp_dir = os.path.join(self.cfg.tmp_root, f"{safe_name(lease.name)}-{lease.id}")
            self.write(lease)
        return lease

    def cleanup(self) -> List[Lease]:
        """Drops leases whose owner died or whose ttl passed. Caller holds the lock."""
        dropped = []
        now = self.system.now()
        for l in self.read_all():
            if is_stale(l, self.system, now, self.cfg.grace):
                self._drop(l)
                dropped.append(l)
        return dropped

    def _drop(self, lease: Lease) -> None:
        try:
            os.unlink(self._path(lease.id))
        except OSError:
            pass
        if not lease.keep:
            remove_tmp_dir(self.cfg, lease.tmp_dir)

    def poll(self, lease_id: str) -> Optional[Lease]:
        """One scheduling step: clean up stale leases, grant what fits, return this lease."""
        with self.lock():
            self.cleanup()
            leases = self.read_all()
            now = self.system.now()
            for lease_id_g, cores in plan_grants(self.cfg, leases).items():
                l = next(x for x in leases if x.id == lease_id_g)
                l.cores, l.state, l.started = cores, RUNNING, now
                l.expires = now + l.duration
                os.makedirs(l.tmp_dir, mode=0o700, exist_ok=True)
                self.write(l)
            return next((l for l in leases if l.id == lease_id), None)

    def queue_position(self, lease_id: str) -> int:
        queued = [l for l in self.read_all() if l.state == QUEUED]
        return next((i + 1 for i, l in enumerate(queued) if l.id == lease_id), 0)

    def release(self, lease: Lease) -> None:
        with self.lock():
            try:
                os.unlink(self._path(lease.id))
            except OSError:
                pass
        if lease.keep:
            if os.path.isdir(lease.tmp_dir):
                open(os.path.join(lease.tmp_dir, KEEP_MARKER), "a").close()
        else:
            remove_tmp_dir(self.cfg, lease.tmp_dir)


def _inside(root: str, path: str) -> bool:
    root, path = os.path.realpath(root), os.path.realpath(path)
    return os.path.dirname(path) == root


def remove_tmp_dir(cfg: Config, path: str) -> bool:
    """Deletes a per-lease dir, and only a direct child of tmp_root (never follows symlinks out)."""
    if not path or os.path.islink(path) or not os.path.isdir(path) or not _inside(cfg.tmp_root, path):
        return False
    shutil.rmtree(path, ignore_errors=True)
    return True


def clean_orphans(store: Store, include_kept: bool = False, dry_run: bool = False) -> List[str]:
    """Removes tmp dirs under tmp_root that no live lease owns, plus stale lease files."""
    with store.lock():
        store.cleanup()
        live = {l.tmp_dir for l in store.read_all()}
    removed = []
    try:
        entries = sorted(os.listdir(store.cfg.tmp_root))
    except OSError:
        return removed
    for name in entries:
        path = os.path.join(store.cfg.tmp_root, name)
        if path in live or os.path.islink(path) or not os.path.isdir(path):
            continue
        if os.path.exists(os.path.join(path, KEEP_MARKER)) and not include_kept:
            continue
        if dry_run or remove_tmp_dir(store.cfg, path):
            removed.append(path)
    return removed
