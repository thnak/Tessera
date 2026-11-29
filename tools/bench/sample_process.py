#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Spawn a command and sample its process every 100 ms, without admin rights (slice 1).

Per sample: working set (RSS), private bytes, peak working set, CPU seconds. Windows reads these
with ctypes (GetProcessMemoryInfo, GetProcessTimes); Linux reads /proc. GPU memory per process is
best effort and is a separate, slower series (see the VRAM notes below). The JSON result holds the
time series, a summary (peak/median RSS, CPU seconds, time to first output line) and the last
stdout line that parses as JSON (so a reference app's own report travels with the sample).

Only the spawned pid is sampled, not its children; wrap launchers accordingly.

VRAM (Windows), in order of preference, recorded in vram.source:
  1. "pdh": the "GPU Process Memory" performance counters (Dedicated/Shared Usage per pid and
     adapter). Readable by an unprivileged user on Windows 10 1709+ with WDDM 2.x drivers.
  2. "nvidia-smi": --query-compute-apps. Under WDDM this lists compute processes only, and
     graphics processes usually report [N/A] or are absent, so null is common.
  3. null, with vram.source "unavailable".
DXGI IDXGIAdapter3::QueryVideoMemoryInfo reports the *calling* process, not another pid, so it
cannot measure a child from outside and is not used. Values are device-wide per-process
accounting, include driver overhead and shared (system) GPU memory only under "shared_bytes".

Usage:
  python tools/bench/sample_process.py --out run.json -- app.exe --frames 300
  python tools/bench/sample_process.py --interval-ms 100 --timeout 60 --no-vram -- cmd args
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import statistics
import subprocess
import sys
import threading
import time
from pathlib import Path
from typing import Dict, List, Optional

IS_WIN = sys.platform == "win32"


# --------------------------------------------------------------------------- Windows probes
if IS_WIN:
    import ctypes
    from ctypes import wintypes

    _k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    _psapi = ctypes.WinDLL("psapi", use_last_error=True)
    _k32.OpenProcess.restype = wintypes.HANDLE
    _k32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    _k32.CloseHandle.argtypes = [wintypes.HANDLE]
    _k32.GetProcessTimes.argtypes = [wintypes.HANDLE] + [ctypes.POINTER(wintypes.FILETIME)] * 4
    _k32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
    _k32.GetSystemTimePreciseAsFileTime.argtypes = [ctypes.POINTER(wintypes.FILETIME)]

    class _PMC(ctypes.Structure):
        _fields_ = [
            ("cb", wintypes.DWORD),
            ("PageFaultCount", wintypes.DWORD),
            ("PeakWorkingSetSize", ctypes.c_size_t),
            ("WorkingSetSize", ctypes.c_size_t),
            ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
            ("QuotaPagedPoolUsage", ctypes.c_size_t),
            ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
            ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
            ("PagefileUsage", ctypes.c_size_t),
            ("PeakPagefileUsage", ctypes.c_size_t),
            ("PrivateUsage", ctypes.c_size_t),
        ]

    _psapi.GetProcessMemoryInfo.argtypes = [wintypes.HANDLE, ctypes.POINTER(_PMC), wintypes.DWORD]

    def _ft(ft) -> int:
        return (ft.dwHighDateTime << 32) | ft.dwLowDateTime

    class Probe:
        """Keeps one handle open so the final CPU/peak values survive process exit."""

        def __init__(self, pid: int) -> None:
            self.h = _k32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
            if not self.h:
                raise OSError(ctypes.get_last_error(), "OpenProcess failed")

        def read(self) -> Optional[dict]:
            pmc = _PMC()
            pmc.cb = ctypes.sizeof(pmc)
            if not _psapi.GetProcessMemoryInfo(self.h, ctypes.byref(pmc), pmc.cb):
                return None
            c, e, k, u = (wintypes.FILETIME() for _ in range(4))
            _k32.GetProcessTimes(self.h, c, e, k, u)
            return {
                "rss": pmc.WorkingSetSize,
                "private": pmc.PrivateUsage,
                "peak_rss": pmc.PeakWorkingSetSize,
                "cpu_s": (_ft(k) + _ft(u)) / 1e7,
            }

        def close(self) -> None:
            _k32.CloseHandle(self.h)

    # ---- PDH: "\GPU Process Memory(*)\Dedicated Usage" ----
    class _PdhValue(ctypes.Structure):
        _fields_ = [("CStatus", wintypes.DWORD), ("pad", wintypes.DWORD), ("value", ctypes.c_longlong)]

    class _PdhItem(ctypes.Structure):
        _fields_ = [("name", wintypes.LPWSTR), ("v", _PdhValue)]

    class PdhGpu:
        PATHS = {"dedicated_bytes": r"\GPU Process Memory(*)\Dedicated Usage",
                 "shared_bytes": r"\GPU Process Memory(*)\Shared Usage"}

        def __init__(self) -> None:
            self.pdh = ctypes.WinDLL("pdh")
            self.q = ctypes.c_void_p()
            if self.pdh.PdhOpenQueryW(None, 0, ctypes.byref(self.q)):
                raise OSError("PdhOpenQuery failed")
            self.counters = {}
            for key, path in self.PATHS.items():
                h = ctypes.c_void_p()
                if self.pdh.PdhAddEnglishCounterW(self.q, path, 0, ctypes.byref(h)):
                    raise OSError("GPU Process Memory counters not available")
                self.counters[key] = h

        def read(self, pid: int) -> Optional[dict]:
            if self.pdh.PdhCollectQueryData(self.q):
                return None
            out: Dict[str, int] = {}
            tag = f"pid_{pid}_"
            for key, h in self.counters.items():
                size, count = wintypes.DWORD(0), wintypes.DWORD(0)
                self.pdh.PdhGetFormattedCounterArrayW(h, 0x400, ctypes.byref(size), ctypes.byref(count), None)
                if not size.value:
                    out[key] = 0
                    continue
                buf = ctypes.create_string_buffer(size.value)
                if self.pdh.PdhGetFormattedCounterArrayW(
                        h, 0x400, ctypes.byref(size), ctypes.byref(count), buf):
                    return None
                items = ctypes.cast(buf, ctypes.POINTER(_PdhItem))
                out[key] = sum(items[i].v.value for i in range(count.value) if tag in (items[i].name or ""))
            return out

        def close(self) -> None:
            self.pdh.PdhCloseQuery(self.q)

else:
    _TICKS = os.sysconf("SC_CLK_TCK")

    class Probe:  # type: ignore[no-redef]
        def __init__(self, pid: int) -> None:
            self.pid = pid

        def read(self) -> Optional[dict]:
            try:
                st = Path(f"/proc/{self.pid}/status").read_text()
                fields = {k: v.split() for k, v in (l.split(":", 1) for l in st.splitlines() if ":" in l)}
                rss = int(fields["VmRSS"][0]) * 1024
                peak = int(fields.get("VmHWM", fields["VmRSS"])[0]) * 1024
                private = rss
                try:
                    sm = Path(f"/proc/{self.pid}/smaps_rollup").read_text()
                    private = sum(int(l.split()[1]) for l in sm.splitlines()
                                  if l.startswith(("Private_Clean", "Private_Dirty"))) * 1024
                except OSError:
                    pass
                stat = Path(f"/proc/{self.pid}/stat").read_text()
                rest = stat[stat.rindex(")") + 2:].split()
                cpu = (int(rest[11]) + int(rest[12])) / _TICKS
                return {"rss": rss, "private": private, "peak_rss": peak, "cpu_s": cpu}
            except (OSError, KeyError, ValueError):
                return None

        def close(self) -> None:
            pass

    class PdhGpu:  # type: ignore[no-redef]
        def __init__(self) -> None:
            raise OSError("PDH is Windows only")

        def read(self, pid: int):
            return None

        def close(self) -> None:
            pass


def nvidia_smi_vram(pid: int) -> Optional[int]:
    exe = shutil.which("nvidia-smi")
    if not exe:
        return None
    try:
        out = subprocess.run([exe, "--query-compute-apps=pid,used_memory", "--format=csv,noheader,nounits"],
                             capture_output=True, text=True, timeout=5).stdout
    except (OSError, subprocess.TimeoutExpired):
        return None
    for line in out.splitlines():
        parts = [p.strip() for p in line.split(",")]
        if len(parts) == 2 and parts[0] == str(pid) and parts[1].isdigit():
            return int(parts[1]) * 1024 * 1024
    return None


class VramSampler(threading.Thread):
    """Slower side series (about 4 Hz); PDH collection and nvidia-smi are too costly for 10 Hz."""

    def __init__(self, pid: int, t0: float, period_s: float = 0.25) -> None:
        super().__init__(daemon=True)
        self.pid, self.t0, self.period = pid, t0, period_s
        self.stop = threading.Event()
        self.series: List[dict] = []
        self.source = "unavailable"
        self.pdh = None
        try:
            self.pdh = PdhGpu()
            self.source = "pdh"
        except OSError:
            if shutil.which("nvidia-smi"):
                self.source = "nvidia-smi"

    def run(self) -> None:
        while not self.stop.is_set():
            t = (time.perf_counter() - self.t0) * 1000
            if self.pdh is not None:
                v = self.pdh.read(self.pid)
                if v is not None:
                    self.series.append({"t_ms": round(t, 1), **v})
            elif self.source == "nvidia-smi":
                v = nvidia_smi_vram(self.pid)
                self.series.append({"t_ms": round(t, 1), "dedicated_bytes": v, "shared_bytes": None})
            self.stop.wait(self.period)
        if self.pdh is not None:
            self.pdh.close()

    def summary(self) -> dict:
        ded = [s["dedicated_bytes"] for s in self.series if s.get("dedicated_bytes") is not None]
        sh = [s["shared_bytes"] for s in self.series if s.get("shared_bytes") is not None]
        nonzero = [d for d in ded if d]
        return {
            "source": self.source if (nonzero or self.source == "pdh") else "unavailable",
            "samples": len(self.series),
            "peak_dedicated_bytes": max(ded) if ded else None,
            "peak_shared_bytes": max(sh) if sh else None,
            "note": ("null means the driver exposed no per-process figure; see the module docstring"
                     if not ded else ""),
        }


def pump(stream, sink: List[tuple], t0: float, lock: threading.Lock) -> None:
    for raw in iter(stream.readline, b""):
        with lock:
            sink.append(((time.perf_counter() - t0) * 1000, raw.decode("utf-8", "replace").rstrip("\r\n")))


def last_json_line(lines: List[tuple]) -> Optional[dict]:
    for _t, text in reversed(lines):
        s = text.strip()
        if s.startswith("{") and s.endswith("}"):
            try:
                return json.loads(s)
            except ValueError:
                continue
    return None


def run(cmd: List[str], interval_ms: int, timeout_s: float, want_vram: bool, cwd: Optional[str]) -> dict:
    if cwd and Path(cmd[0]).exists():
        cmd = [str(Path(cmd[0]).resolve())] + cmd[1:]  # relative paths are meant from the caller's cwd
    t0 = time.perf_counter()
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, cwd=cwd)
    probe = Probe(proc.pid)
    out_lines: List[tuple] = []
    err_lines: List[tuple] = []
    lock = threading.Lock()
    readers = [threading.Thread(target=pump, args=(proc.stdout, out_lines, t0, lock), daemon=True),
               threading.Thread(target=pump, args=(proc.stderr, err_lines, t0, lock), daemon=True)]
    for r in readers:
        r.start()
    vram = VramSampler(proc.pid, t0) if want_vram else None
    if vram:
        vram.start()

    series: List[dict] = []
    last: Optional[dict] = None
    timed_out = False
    period = interval_ms / 1000.0
    nxt = t0
    while True:
        s = probe.read()
        if s:
            last = s
            series.append({"t_ms": round((time.perf_counter() - t0) * 1000, 1), **s})
        if proc.poll() is not None:
            break
        if time.perf_counter() - t0 > timeout_s:
            timed_out = True
            proc.kill()
            break
        nxt += period
        time.sleep(max(0.0, nxt - time.perf_counter()))
    proc.wait()
    wall_ms = (time.perf_counter() - t0) * 1000
    final = probe.read() or last  # works after exit on Windows because the handle stays open
    probe.close()
    for r in readers:
        r.join(timeout=2)
    if vram:
        vram.stop.set()
        vram.join(timeout=2)

    rss = [s["rss"] for s in series]
    return {
        "schema": "tessera-bench-sample/1",
        "command": cmd,
        "platform": sys.platform,
        "interval_ms": interval_ms,
        "exit_code": proc.returncode,
        "timed_out": timed_out,
        "summary": {
            "wall_ms": round(wall_ms, 1),
            "samples": len(series),
            "peak_rss_bytes": max([final["peak_rss"]] + rss) if final else (max(rss) if rss else None),
            "median_rss_bytes": int(statistics.median(rss)) if rss else None,
            "peak_private_bytes": max((s["private"] for s in series), default=None),
            "cpu_seconds": round(final["cpu_s"], 3) if final else None,
            "time_to_first_output_ms": round(out_lines[0][0], 1) if out_lines else None,
            "vram": vram.summary() if vram else {"source": "disabled"},
        },
        "app_json": last_json_line(out_lines),
        "stdout_lines": len(out_lines),
        "stderr_tail": [t for _x, t in err_lines[-5:]],
        "series": series,
        "vram_series": vram.series if vram else [],
    }


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--interval-ms", type=int, default=100)
    ap.add_argument("--timeout", type=float, default=120.0, help="kill after this many seconds")
    ap.add_argument("--no-vram", action="store_true")
    ap.add_argument("--cwd")
    ap.add_argument("--out", help="write JSON here instead of stdout")
    ap.add_argument("cmd", nargs=argparse.REMAINDER, help="-- command [args...]")
    args = ap.parse_args(argv)
    cmd = args.cmd[1:] if args.cmd[:1] == ["--"] else args.cmd
    if not cmd:
        ap.error("no command given (use: ... -- command args)")
    result = run(cmd, args.interval_ms, args.timeout, not args.no_vram, args.cwd)
    text = json.dumps(result, indent=1)
    if args.out:
        Path(args.out).write_text(text + "\n", encoding="utf-8")
        print(json.dumps(result["summary"]))
    else:
        print(text)
    return 0 if result["exit_code"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
