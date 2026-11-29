#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Binary and deployment size report (benchmark harness slice 1; docs/design/benchmark-vs-qt.md).

Given an executable, a deployed directory, or both, plus an optional Wasm file, print one JSON
document with:

  * raw bytes and a "stripped-equivalent" byte count per binary (PE: minus debug-directory data
    and the Authenticode blob; ELF: minus .debug*/.symtab/.strtab; Wasm: minus custom sections),
  * the DLLs each PE binary imports (static and delay-load), resolved against the deployed folder,
  * the sum of every file in the deployed folder with a per-extension breakdown,
  * the gzip -9 size of the file, or of a deterministic tar stream of the folder.

Stdlib only. The PE import table is parsed in pure Python, so it needs no dumpbin; with
--dumpbin the list is cross-checked against `dumpbin /dependents` when that tool is on PATH.

Usage:
  python tools/bench/size.py build/vs2026/.../app.exe
  python tools/bench/size.py --dir dist/qt_hello --exe hello.exe --out size.json
  python tools/bench/size.py --wasm build/web/app.wasm
"""

from __future__ import annotations

import argparse
import gzip
import io
import json
import os
import shutil
import struct
import subprocess
import sys
import tarfile
from pathlib import Path
from typing import Dict, List, Optional


class _CountingSink(io.RawIOBase):
    """Write sink that only counts bytes, so gzip of a large tree is not held in memory."""

    def __init__(self) -> None:
        self.count = 0

    def writable(self) -> bool:
        return True

    def write(self, data) -> int:
        self.count += len(data)
        return len(data)


def gzip9_file(path: Path) -> int:
    sink = _CountingSink()
    with gzip.GzipFile(fileobj=sink, mode="wb", compresslevel=9, mtime=0) as gz:
        with path.open("rb") as src:
            shutil.copyfileobj(src, gz, 1 << 20)
    return sink.count


def gzip9_tree(root: Path) -> int:
    """gzip -9 of a tar stream with sorted entries and zeroed metadata (deterministic)."""
    sink = _CountingSink()
    with gzip.GzipFile(fileobj=sink, mode="wb", compresslevel=9, mtime=0) as gz:
        with tarfile.open(fileobj=gz, mode="w|") as tar:
            for p in sorted(x for x in root.rglob("*") if x.is_file()):
                info = tarfile.TarInfo(p.relative_to(root).as_posix())
                info.size = p.stat().st_size
                with p.open("rb") as f:
                    tar.addfile(info, f)
    return sink.count


# ---------------------------------------------------------------------------------------------
# PE


class PE:
    def __init__(self, data: bytes) -> None:
        self.data = data
        if data[:2] != b"MZ":
            raise ValueError("not a PE file")
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        if data[pe : pe + 4] != b"PE\0\0":
            raise ValueError("bad PE signature")
        coff = pe + 4
        self.nsec, = struct.unpack_from("<H", data, coff + 2)
        opt_size, = struct.unpack_from("<H", data, coff + 16)
        opt = coff + 20
        magic, = struct.unpack_from("<H", data, opt)
        self.is64 = magic == 0x20B
        dd = opt + (112 if self.is64 else 96)
        count, = struct.unpack_from("<I", data, dd - 4)
        self.dirs = [struct.unpack_from("<II", data, dd + 8 * i) for i in range(min(count, 16))]
        sec = opt + opt_size
        self.sections = []
        for i in range(self.nsec):
            name, vsize, vaddr, rsize, rptr = struct.unpack_from("<8sIIII", data, sec + 40 * i)
            self.sections.append((name.rstrip(b"\0").decode("latin1"), vsize, vaddr, rsize, rptr))

    def rva_to_off(self, rva: int) -> Optional[int]:
        for _n, vsize, vaddr, rsize, rptr in self.sections:
            if vaddr <= rva < vaddr + max(vsize, rsize):
                return rptr + (rva - vaddr)
        return None

    def _cstr(self, off: int) -> str:
        end = self.data.index(b"\0", off)
        return self.data[off:end].decode("latin1")

    def imports(self) -> Dict[str, List[str]]:
        """Return {"static": [...], "delay": [...]} DLL names in table order."""
        out: Dict[str, List[str]] = {"static": [], "delay": []}
        rva, _size = self.dirs[1] if len(self.dirs) > 1 else (0, 0)
        off = self.rva_to_off(rva) if rva else None
        while off is not None:
            _oft, _ts, _fwd, name_rva, _ft = struct.unpack_from("<IIIII", self.data, off)
            if name_rva == 0:
                break
            n_off = self.rva_to_off(name_rva)
            if n_off is not None:
                out["static"].append(self._cstr(n_off))
            off += 20
        rva, _size = self.dirs[13] if len(self.dirs) > 13 else (0, 0)
        off = self.rva_to_off(rva) if rva else None
        while off is not None:
            attrs, name_rva = struct.unpack_from("<II", self.data, off)
            if name_rva == 0:
                break
            n_off = self.rva_to_off(name_rva)
            if n_off is not None:
                out["delay"].append(self._cstr(n_off))
            off += 32
        return out

    def strippable_bytes(self) -> int:
        """Debug-directory payloads plus the Authenticode blob (file-offset based)."""
        total = 0
        rva, size = self.dirs[6] if len(self.dirs) > 6 else (0, 0)
        off = self.rva_to_off(rva) if rva else None
        if off is not None:
            for i in range(size // 28):
                dsize, _addr, ptr = struct.unpack_from("<III", self.data, off + 28 * i + 16)
                if ptr:
                    total += dsize
        sec_off, sec_size = self.dirs[4] if len(self.dirs) > 4 else (0, 0)
        if sec_off:
            total += sec_size
        return total


# ---------------------------------------------------------------------------------------------
# ELF and Wasm


def elf_strippable(data: bytes) -> int:
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
        return 0  # only ELF64 little-endian is handled
    shoff, = struct.unpack_from("<Q", data, 0x28)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x3A)
    if shoff == 0 or shnum == 0:
        return 0
    hdrs = [struct.unpack_from("<IIQQQQIIQQ", data, shoff + shentsize * i) for i in range(shnum)]
    stroff = hdrs[shstrndx][4]
    total = 0
    for name_idx, stype, _f, _a, _off, size, *_rest in hdrs:
        end = data.index(b"\0", stroff + name_idx)
        name = data[stroff + name_idx : end].decode("latin1")
        if stype != 8 and (name.startswith((".debug", ".zdebug")) or name in (".symtab", ".strtab")):
            total += size
    return total


def _leb(data: bytes, pos: int):
    result = shift = 0
    while True:
        b = data[pos]
        pos += 1
        result |= (b & 0x7F) << shift
        if not b & 0x80:
            return result, pos
        shift += 7


def wasm_report(path: Path) -> dict:
    data = path.read_bytes()
    if data[:4] != b"\0asm":
        raise ValueError("not a Wasm module")
    pos, custom, sections = 8, 0, []
    while pos < len(data):
        sid = data[pos]
        size, body = _leb(data, pos + 1)
        total = body + size - pos
        name = "custom"
        if sid == 0:
            nlen, p2 = _leb(data, body)
            name = data[p2 : p2 + nlen].decode("utf8", "replace")
            custom += total
        sections.append({"id": sid, "name": name, "bytes": total})
        pos = body + size
    return {
        "path": str(path),
        "raw_bytes": len(data),
        "stripped_bytes": len(data) - custom,
        "custom_section_bytes": custom,
        "gzip9_bytes": gzip9_file(path),
        "sections": sections,
    }


# ---------------------------------------------------------------------------------------------


def dumpbin_dependents(path: Path) -> Optional[List[str]]:
    exe = shutil.which("dumpbin")
    if not exe:
        return None
    out = subprocess.run([exe, "/nologo", "/dependents", str(path)], capture_output=True, text=True)
    names, active = [], False
    for line in out.stdout.splitlines():
        s = line.strip()
        if s.startswith("Image has the following dependencies"):
            active = True
        elif s.startswith("Summary"):
            break
        elif active and s.lower().endswith(".dll"):
            names.append(s)
    return names


def _system_dll(name: str) -> bool:
    n = name.lower()
    if n.startswith(("api-ms-win-", "ext-ms-win-")):
        return True
    root = os.environ.get("SystemRoot")
    return bool(root) and (Path(root) / "System32" / name).exists()


def binary_report(path: Path, deployed: Optional[Path], use_dumpbin: bool) -> dict:
    data = path.read_bytes()
    rep: dict = {"path": str(path), "raw_bytes": len(data)}
    if data[:2] == b"MZ":
        pe = PE(data)
        strip = pe.strippable_bytes()
        imps = pe.imports()
        local = {p.name.lower() for p in (deployed or path.parent).iterdir() if p.is_file()}
        deps = []
        for kind in ("static", "delay"):
            for dll in imps[kind]:
                where = "bundled" if dll.lower() in local else ("system" if _system_dll(dll) else "missing")
                deps.append({"name": dll, "kind": kind, "resolved": where})
        rep.update(format="PE64" if pe.is64 else "PE32", stripped_bytes=len(data) - strip, dependents=deps)
        if use_dumpbin:
            rep["dumpbin_dependents"] = dumpbin_dependents(path)
    elif data[:4] == b"\x7fELF":
        rep.update(format="ELF", stripped_bytes=len(data) - elf_strippable(data))
    else:
        rep.update(format="unknown", stripped_bytes=len(data))
    rep["gzip9_bytes"] = gzip9_file(path)
    return rep


def directory_report(root: Path) -> dict:
    files = [p for p in root.rglob("*") if p.is_file()]
    by_ext: Dict[str, dict] = {}
    for p in files:
        e = by_ext.setdefault(p.suffix.lower() or "(none)", {"files": 0, "bytes": 0})
        e["files"] += 1
        e["bytes"] += p.stat().st_size
    return {
        "path": str(root),
        "file_count": len(files),
        "total_bytes": sum(p.stat().st_size for p in files),
        "by_extension": dict(sorted(by_ext.items(), key=lambda kv: -kv[1]["bytes"])),
        "gzip9_tar_bytes": gzip9_tree(root),
    }


def build_report(args: argparse.Namespace) -> dict:
    rep: dict = {"schema": "tessera-bench-size/1"}
    target = Path(args.target) if args.target else None
    root = Path(args.dir) if args.dir else (target if target and target.is_dir() else None)
    exes: List[Path] = []
    if target and target.is_file():
        exes.append(target)
    for e in args.exe or []:
        exes.append(root / e if root and not Path(e).is_absolute() else Path(e))
    exes = list(dict.fromkeys(p.resolve() for p in exes))
    if root and not exes:
        exes = sorted(p for p in root.iterdir() if p.suffix.lower() == ".exe")
    if root:
        rep["deployed"] = directory_report(root)
    rep["binaries"] = [binary_report(p, root, args.dumpbin) for p in exes]
    if args.wasm:
        rep["wasm"] = wasm_report(Path(args.wasm))
    return rep


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("target", nargs="?", help="an executable, or a directory (same as --dir)")
    ap.add_argument("--dir", help="deployed folder to sum")
    ap.add_argument("--exe", action="append", help="executable inside --dir (repeatable)")
    ap.add_argument("--wasm", help="a .wasm file to size")
    ap.add_argument("--dumpbin", action="store_true", help="also run dumpbin /dependents if on PATH")
    ap.add_argument("--out", help="write JSON here instead of stdout")
    args = ap.parse_args(argv)
    if not (args.target or args.dir or args.wasm):
        ap.error("give a target, --dir or --wasm")
    text = json.dumps(build_report(args), indent=2)
    if args.out:
        Path(args.out).write_text(text + "\n", encoding="utf-8")
    else:
        print(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
