# SPDX-License-Identifier: MIT
"""boxq run: wait for a lease, run the command pinned to the leased cores, always release."""

from __future__ import annotations

import os
import signal
import subprocess
import sys
from typing import List, Optional

from .config import EXIT_DISK, EXIT_QUEUE_TIMEOUT, EXIT_RUN_TIMEOUT, Config, format_cpulist
from .guard import disk_problems, refusal_message
from .lease import RUNNING, Lease
from .store import Store

_SIGNALS = [getattr(signal, n) for n in ("SIGINT", "SIGTERM", "SIGHUP") if hasattr(signal, n)]


class _Interrupted(Exception):
    def __init__(self, signum: int) -> None:
        super().__init__(signum)
        self.signum = signum


def _log(msg: str) -> None:
    sys.stderr.write(f"boxq: {msg}\n")
    sys.stderr.flush()


def child_env(cfg: Config, lease: Lease) -> dict:
    env = dict(os.environ)
    env.update(
        BOXQ_LEASE=lease.id,
        BOXQ_CORES=format_cpulist(lease.cores),
        BOXQ_JOBS=str(len(lease.cores)),
        BOXQ_TMP=lease.tmp_dir,
        BOXQ_EXCLUSIVE="1" if lease.exclusive else "0",
        BOXQ_SUDO_PERF="1" if lease.sudo_perf else "0",
        CMAKE_BUILD_PARALLEL_LEVEL=str(len(lease.cores)),
    )
    return env


def _kill_group(proc: subprocess.Popen, signum: int) -> None:
    try:
        if os.name == "posix":
            os.killpg(proc.pid, signum)
        else:
            proc.terminate()
    except (ProcessLookupError, PermissionError, OSError):
        pass


def _wait_for_grant(cfg: Config, system, store: Store, lease: Lease, wait: Optional[float]) -> Lease:
    start = system.now()
    last_report = 0.0
    while True:
        cur = store.poll(lease.id)
        if cur is None:
            raise RuntimeError("lease file vanished while queued")
        if cur.state == RUNNING:
            return cur
        now = system.now()
        if wait and now - start > wait:
            raise TimeoutError
        if now - last_report >= 30:
            last_report = now
            _log(f"queued as {cur.id} for {cur.name}, position {store.queue_position(cur.id)}")
        system.sleep(cfg.poll)


def _terminate(proc: subprocess.Popen, system) -> None:
    _kill_group(proc, signal.SIGTERM)
    try:
        proc.wait(timeout=10)
    except subprocess.TimeoutExpired:
        _kill_group(proc, getattr(signal, "SIGKILL", signal.SIGTERM))
        proc.wait()


def execute(cfg: Config, system, store: Store, lease: Lease, wait: Optional[float]) -> int:
    state = {"proc": None}

    def handler(signum, frame):
        proc = state["proc"]
        if proc is None:
            raise _Interrupted(signum)
        _kill_group(proc, signum)

    old = {s: signal.signal(s, handler) for s in _SIGNALS}
    try:
        lease = _wait_for_grant(cfg, system, store, lease, wait)
        problems = disk_problems(
            cfg, system, [l for l in store.read_all() if l.id != lease.id], lease.disk_gb
        )
        if problems:
            sys.stderr.write(refusal_message(cfg, problems) + "\n")
            return EXIT_DISK
        _log(
            f"lease {lease.id} {lease.name}: cores {format_cpulist(lease.cores)}"
            f"{' (exclusive)' if lease.exclusive else ''}, tmp {lease.tmp_dir}"
        )
        argv = system.wrap_command(lease.cores, not lease.exclusive, lease.command)
        try:
            proc = subprocess.Popen(
                argv,
                env=child_env(cfg, lease),
                start_new_session=os.name == "posix",
                preexec_fn=system.child_preexec() if os.name == "posix" else None,
            )
        except OSError as e:
            _log(f"cannot start {lease.command[0]!r}: {e}")
            return 127
        state["proc"] = proc
        while True:
            try:
                rc = proc.wait(timeout=0.25)
                break
            except subprocess.TimeoutExpired:
                if lease.expires is not None and system.now() > lease.expires:
                    _log(f"lease {lease.id} expired after {lease.duration}s, killing the command")
                    _terminate(proc, system)
                    return EXIT_RUN_TIMEOUT
        return 128 - rc if rc < 0 else rc
    except _Interrupted as e:
        return 128 + e.signum
    except TimeoutError:
        _log(f"gave up waiting after {wait:g}s")
        return EXIT_QUEUE_TIMEOUT
    finally:
        proc = state["proc"]
        if proc is not None and proc.poll() is None:
            _terminate(proc, system)
        for s, h in old.items():
            signal.signal(s, h)
        store.release(lease)
