# SPDX-License-Identifier: MIT
"""The only module that touches the OS. Tests substitute a fake; Windows skips the Linux calls."""

from __future__ import annotations

import os
import shutil
import sys
import time
from typing import Dict, List, Optional, Sequence, Tuple

from .config import format_cpulist


class System:
    is_posix = os.name == "posix"

    def now(self) -> float:
        return time.time()

    def sleep(self, seconds: float) -> None:
        time.sleep(seconds)

    def total_cores(self) -> int:
        # cpu_count, not sched_getaffinity: a process inside a lease is pinned, the box is not.
        return os.cpu_count() or 1

    def pid_token(self, pid: int) -> Optional[str]:
        """Process start time from /proc, so a recycled pid is not mistaken for the lease owner."""
        try:
            with open(f"/proc/{pid}/stat", encoding="utf-8") as f:
                stat = f.read()
            return stat[stat.rindex(")") + 2 :].split()[19]
        except (OSError, ValueError, IndexError):
            return None

    def pid_alive(self, pid: int, token: Optional[str] = None) -> bool:
        if pid <= 0:
            return False
        if sys.platform == "win32":
            return _win_alive(pid)
        try:
            os.kill(pid, 0)
        except ProcessLookupError:
            return False
        except PermissionError:
            pass
        if token is not None:
            current = self.pid_token(pid)
            if current is not None and current != token:
                return False
        return True

    def disk_free_gb(self, path: str) -> Optional[Tuple[float, float]]:
        try:
            u = shutil.disk_usage(path)
        except OSError:
            return None
        return u.free / 2**30, u.total / 2**30

    def meminfo_mb(self) -> Optional[Dict[str, float]]:
        try:
            with open("/proc/meminfo", encoding="utf-8") as f:
                kb = {k: int(v.split()[0]) for k, v in (l.split(":", 1) for l in f)}
            return {"total_mb": kb["MemTotal"] / 1024, "available_mb": kb["MemAvailable"] / 1024}
        except (OSError, KeyError, ValueError):
            return None

    def loadavg(self) -> Optional[List[float]]:
        try:
            return [round(x, 2) for x in os.getloadavg()]
        except (OSError, AttributeError):
            return None

    def wrap_command(self, cores: Sequence[int], nice: bool, cmd: Sequence[str]) -> List[str]:
        """taskset (and nice) in front of the command; plain command where they do not exist."""
        argv = list(cmd)
        if not sys.platform.startswith("linux"):
            return argv
        if shutil.which("taskset"):
            argv = ["taskset", "-c", format_cpulist(cores)] + argv
        if nice and shutil.which("nice"):
            argv = ["nice", "-n", "19"] + argv
        return argv

    def child_preexec(self):
        """Kills the command if the runner is SIGKILLed (the lease is then reaped as dead)."""
        if not sys.platform.startswith("linux"):
            return None

        def hook() -> None:
            import ctypes

            ctypes.CDLL(None).prctl(1, 9)  # PR_SET_PDEATHSIG, SIGKILL

        return hook


def _win_alive(pid: int) -> bool:
    import ctypes

    handle = ctypes.windll.kernel32.OpenProcess(0x1000, False, pid)  # QUERY_LIMITED_INFORMATION
    if not handle:
        return False
    code = ctypes.c_ulong()
    ok = ctypes.windll.kernel32.GetExitCodeProcess(handle, ctypes.byref(code))
    ctypes.windll.kernel32.CloseHandle(handle)
    return bool(ok) and code.value == 259  # STILL_ACTIVE
