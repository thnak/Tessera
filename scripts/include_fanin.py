#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Include fan-in report: where the header parse volume of the build comes from.

    python scripts/include_fanin.py                      # markdown report on stdout
    python scripts/include_fanin.py --json out.json      # machine-readable result too
    python scripts/include_fanin.py --top 40 --root .

Stdlib only and deterministic (sorted everywhere, no timestamps, no absolute paths in the output).

What it does
------------
Parses the #include "..." and #include <...> directives of every tracked-style source under src/,
include/, tests/ and tools/ (.cpp .cc .cxx are translation units, .hpp .h .inl .ipp are headers) and
builds the include graph. Resolution of a quoted include is: the including file's directory, then
the include roots (include/, every <dir>/include that holds headers, src/, the repo root, tests/ and
tools/), then an unambiguous path-suffix match anywhere in the scanned tree (stands in for the
per-target include directories of CMake, which are not parsed; two candidates stay unresolved). An angle include is resolved against the same roots when it starts
with "tessera/" or matches a project header; names without a dot are the standard library, the rest
are external (Vulkan, FreeType, ...) and are kept as leaf nodes. The transitive closure is computed
on the strongly-connected-component condensation, so include cycles are safe.

What it misses (read the numbers as an upper bound on parse volume, not as a measurement)
-----------------------------------------------------------------------------------------
* Conditional compilation: every #include is counted, whatever its #if. Platform headers of other
  platforms and disabled backends are over-counted, so Windows/Linux specific fan-in is inflated.
* Macro includes (#include MACRO), __has_include, and includes written inside comments or raw
  strings (block comments are stripped, raw strings are not).
* Include directories added by individual CMake targets are approximated by the root list and the
  unique-suffix rule above; an ambiguous or missing include is listed under "unresolved".
* Generated headers (build tree: codegen output, embedded resources) do not exist in the source
  tree; includes of them show up as unresolved.
* Third-party sources under third_party/ are not scanned; their headers are leaf "external" nodes.
* #pragma once / include guards are assumed everywhere, so a header counts once per TU.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

TU_EXTS = (".cpp", ".cc", ".cxx")
HEADER_EXTS = (".hpp", ".h", ".inl", ".ipp", ".hh")
SCAN_DIRS = ("src", "include", "tests", "tools")
SKIP_PARTS = {"build", "third_party", ".git", "node_modules", ".claude"}

INCLUDE_RE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*([<"])([^>"\n]+)[>"]', re.MULTILINE)
BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)

# Headers whose appearance in a header (not a .cpp) is worth flagging: heavy, or pulled in widely.
HEAVY_STD = (
    "iostream",
    "regex",
    "sstream",
    "format",
    "chrono",
    "filesystem",
    "map",
    "unordered_map",
    "functional",
)


def is_std(name: str) -> bool:
    """C++ standard (and C) headers have no extension, or are the c* / *.h C compatibility set."""
    return "." not in name and "/" not in name


def scan_files(root: Path, scan_dirs: tuple[str, ...] = SCAN_DIRS) -> list[Path]:
    out: list[Path] = []
    for d in scan_dirs:
        base = root / d
        if not base.is_dir():
            continue
        for p in base.rglob("*"):
            if not p.is_file():
                continue
            rel_parts = p.relative_to(root).parts
            if any(part in SKIP_PARTS or part.startswith("build-") for part in rel_parts):
                continue
            if p.suffix in TU_EXTS or p.suffix in HEADER_EXTS:
                out.append(p)
    return sorted(out, key=lambda q: q.relative_to(root).as_posix())


def read_includes(path: Path) -> tuple[list[tuple[str, str]], int]:
    text = path.read_text(encoding="utf-8", errors="replace")
    lines = text.count("\n") + (0 if text.endswith("\n") or not text else 1)
    if "/*" in text:
        text = BLOCK_COMMENT_RE.sub(lambda m: "\n" * m.group(0).count("\n"), text)
    return [(m.group(1), m.group(2).strip()) for m in INCLUDE_RE.finditer(text)], lines


def include_roots(root: Path, headers: list[str]) -> list[str]:
    """Repo-relative include roots: include/, every <dir>/include holding headers, src/, repo root."""
    roots = {"include", "src", ""}
    for h in headers:
        parts = h.split("/")
        for i, part in enumerate(parts[:-1]):
            if part == "include":
                roots.add("/".join(parts[: i + 1]))
    roots.add("tests")
    roots.add("tools")
    roots.add("samples")
    # Longest first is irrelevant for correctness (first hit wins) but keeps results stable.
    return sorted(roots, key=lambda r: (r.count("/"), r))


class Graph:
    def __init__(self) -> None:
        self.nodes: list[str] = []
        self.index: dict[str, int] = {}
        self.edges: list[list[int]] = []
        self.kind: list[str] = []  # tu | header | std | external | unresolved
        self.lines: list[int] = []
        self.unresolved: dict[str, int] = {}

    def node(self, name: str, kind: str, lines: int = 0) -> int:
        i = self.index.get(name)
        if i is None:
            i = len(self.nodes)
            self.index[name] = i
            self.nodes.append(name)
            self.edges.append([])
            self.kind.append(kind)
            self.lines.append(lines)
        return i


def build_graph(root: Path, scan_dirs: tuple[str, ...] = SCAN_DIRS) -> Graph:
    files = scan_files(root, scan_dirs)
    rels = [p.relative_to(root).as_posix() for p in files]
    header_set = {r for r in rels if r.endswith(HEADER_EXTS)}
    roots = include_roots(root, sorted(header_set))
    g = Graph()
    parsed: dict[str, list[tuple[str, str]]] = {}
    for p, r in zip(files, rels):
        incs, lines = read_includes(p)
        parsed[r] = incs
        g.node(r, "header" if r in header_set else "tu", lines)

    by_suffix: dict[str, list[str]] = {}
    for h in sorted(header_set):
        by_suffix.setdefault(h.rsplit("/", 1)[-1], []).append(h)

    def resolve(from_rel: str, quote: str, name: str) -> str | None:
        cands: list[str] = []
        if quote == '"':
            base = from_rel.rsplit("/", 1)[0] if "/" in from_rel else ""
            cands.append(f"{base}/{name}" if base else name)
        for rt in roots:
            cands.append(f"{rt}/{name}" if rt else name)
        for c in cands:
            c = normalize(c)
            if c in header_set:
                return c
        # Target-specific include directories are not modelled: accept an unambiguous path-suffix
        # match anywhere in the tree (never a guess between two candidates).
        hits = [h for h in by_suffix.get(name.rsplit("/", 1)[-1], []) if h == name or h.endswith("/" + name)]
        return hits[0] if len(hits) == 1 else None

    for r in rels:
        src = g.index[r]
        seen: set[int] = set()
        for quote, name in parsed[r]:
            target = resolve(r, quote, name)
            if target is not None:
                t = g.index[target]
            elif quote == "<" and is_std(name):
                t = g.node("<" + name + ">", "std")
            elif quote == "<" and not name.startswith("tessera/"):
                t = g.node("<" + name + ">", "external")
            else:
                t = g.node("?" + name, "unresolved")
                g.unresolved[name] = g.unresolved.get(name, 0) + 1
            if t not in seen and t != src:
                seen.add(t)
                g.edges[src].append(t)
    return g


def normalize(path: str) -> str:
    out: list[str] = []
    for part in path.split("/"):
        if part in ("", "."):
            continue
        if part == ".." and out:
            out.pop()
        else:
            out.append(part)
    return "/".join(out)


def condensation_closure(g: Graph) -> list[int]:
    """Per node: bitmask of every node reachable from it (itself included), cycle safe (Tarjan)."""
    n = len(g.nodes)
    index = [-1] * n
    low = [0] * n
    on_stack = [False] * n
    comp = [-1] * n
    stack: list[int] = []
    comps: list[list[int]] = []
    counter = 0
    for s in range(n):
        if index[s] != -1:
            continue
        work: list[tuple[int, int]] = [(s, 0)]
        while work:
            v, i = work.pop()
            if i == 0:
                index[v] = low[v] = counter
                counter += 1
                stack.append(v)
                on_stack[v] = True
            recurse = False
            while i < len(g.edges[v]):
                w = g.edges[v][i]
                i += 1
                if index[w] == -1:
                    work.append((v, i))
                    work.append((w, 0))
                    recurse = True
                    break
                if on_stack[w]:
                    low[v] = min(low[v], index[w])
            if recurse:
                continue
            if low[v] == index[v]:
                members: list[int] = []
                while True:
                    w = stack.pop()
                    on_stack[w] = False
                    comp[w] = len(comps)
                    members.append(w)
                    if w == v:
                        break
                comps.append(members)
            if work:
                parent = work[-1][0]
                low[parent] = min(low[parent], low[v])
    # Tarjan emits components dependencies-first, so one forward pass sees finished successors.
    comp_mask = [0] * len(comps)
    for ci, members in enumerate(comps):
        mask = 0
        for m in members:
            mask |= 1 << m
        for m in members:
            for w in g.edges[m]:
                if comp[w] != ci:
                    mask |= comp_mask[comp[w]]
        comp_mask[ci] = mask
    return [comp_mask[comp[v]] for v in range(n)]


def bits(mask: int):
    while mask:
        low_bit = mask & -mask
        yield low_bit.bit_length() - 1
        mask ^= low_bit


def analyse(root: Path, top: int = 40) -> dict:
    g = build_graph(root)
    closure = condensation_closure(g)
    tus = [i for i, k in enumerate(g.kind) if k == "tu"]
    fan = [0] * len(g.nodes)
    direct = [0] * len(g.nodes)
    volume: dict[int, int] = {}
    for t in tus:
        vol = 0
        for b in bits(closure[t]):
            if b != t:
                fan[b] += 1
                vol += g.lines[b]
        volume[t] = vol
        for w in g.edges[t]:
            direct[w] += 1
    n_tu = len(tus)
    headers = [i for i, k in enumerate(g.kind) if k == "header"]

    def row(i: int) -> dict:
        return {
            "name": g.nodes[i],
            "fan_in": fan[i],
            "percent_of_tus": round(100.0 * fan[i] / n_tu, 1) if n_tu else 0.0,
            "lines": g.lines[i],
            "fan_in_x_lines": fan[i] * g.lines[i],
            "direct_includers": direct[i],
        }

    by_fan = sorted(headers, key=lambda i: (-fan[i], g.nodes[i]))
    by_cost = sorted(headers, key=lambda i: (-fan[i] * g.lines[i], g.nodes[i]))
    wide = [i for i in by_fan if n_tu and fan[i] * 4 > n_tu]
    stdn = sorted(
        (i for i, k in enumerate(g.kind) if k == "std"), key=lambda i: (-fan[i], g.nodes[i])
    )
    header_includers: dict[str, list[str]] = {}
    for h in HEAVY_STD:
        name = f"<{h}>"
        i = g.index.get(name)
        if i is None:
            header_includers[h] = []
            continue
        header_includers[h] = sorted(
            g.nodes[s] for s in headers if i in g.edges[s]
        )
    iostream_i = g.index.get("<iostream>")
    iostream_files = (
        sorted(g.nodes[s] for s in range(len(g.nodes)) if g.kind[s] in ("tu", "header") and iostream_i in g.edges[s])
        if iostream_i is not None
        else []
    )
    heavy_tus = sorted(tus, key=lambda t: (-volume[t], g.nodes[t]))
    mean_vol = sum(volume.values()) / n_tu if n_tu else 0.0
    return {
        "tus": n_tu,
        "headers": len(headers),
        "edges": sum(len(e) for e in g.edges),
        "mean_parsed_lines_per_tu": round(mean_vol),
        "top_by_fan_in": [row(i) for i in by_fan[:top]],
        "top_by_fan_in_x_lines": [row(i) for i in by_cost[:top]],
        "wide_headers_over_25_percent": [row(i) for i in wide],
        "std_headers": [
            {"name": g.nodes[i], "tus_transitive": fan[i], "direct_includers": direct[i]}
            for i in stdn
        ],
        "heavy_std_in_headers": header_includers,
        "iostream_files": iostream_files,
        "heaviest_tus": [
            {"name": g.nodes[t], "parsed_lines": volume[t], "headers": bin(closure[t]).count("1") - 1}
            for t in heavy_tus[:top]
        ],
        "unresolved": dict(sorted(g.unresolved.items(), key=lambda kv: (-kv[1], kv[0]))[:top]),
    }


def table(rows: list[dict], cols: list[tuple[str, str]]) -> list[str]:
    out = ["| " + " | ".join(h for h, _ in cols) + " |", "|" + "|".join("---" for _ in cols) + "|"]
    for r in rows:
        out.append("| " + " | ".join(str(r[k]) for _, k in cols) + " |")
    return out


def render(res: dict) -> str:
    n = res["tus"]
    out = [
        "# Include fan-in report",
        "",
        f"{n} translation units, {res['headers']} headers, {res['edges']} include edges; "
        f"mean {res['mean_parsed_lines_per_tu']} project header lines reachable per TU.",
        "",
        "## Top headers by fan-in (TUs that transitively include them = TUs rebuilt when touched)",
        "",
    ]
    cols = [
        ("header", "name"),
        ("fan-in", "fan_in"),
        ("% TUs", "percent_of_tus"),
        ("lines", "lines"),
        ("direct", "direct_includers"),
    ]
    out += table(res["top_by_fan_in"], cols)
    out += ["", "## Top headers by fan-in x lines", ""]
    out += table(
        res["top_by_fan_in_x_lines"],
        [("header", "name"), ("fan-in x lines", "fan_in_x_lines"), ("fan-in", "fan_in"), ("lines", "lines")],
    )
    out += ["", f"## Headers included by more than 25% of TUs ({len(res['wide_headers_over_25_percent'])})", ""]
    out += table(res["wide_headers_over_25_percent"], cols)
    out += ["", "## Standard library headers (transitive TU count)", ""]
    out += table(
        res["std_headers"][:40],
        [("header", "name"), ("TUs", "tus_transitive"), ("direct includers", "direct_includers")],
    )
    out += ["", "## Heavy standard headers included from project headers (not .cpp)", ""]
    for h in HEAVY_STD:
        files = res["heavy_std_in_headers"][h]
        out.append(f"- <{h}>: {len(files)}" + (": " + ", ".join(files[:12]) + (" ..." if len(files) > 12 else "") if files else ""))
    out += ["", f"## Files including <iostream> ({len(res['iostream_files'])})", ""]
    out.append(", ".join(res["iostream_files"][:15]) + (" ..." if len(res["iostream_files"]) > 15 else ""))
    out += ["", "## TUs with the most reachable header lines", ""]
    out += table(res["heaviest_tus"], [("TU", "name"), ("parsed lines", "parsed_lines"), ("headers", "headers")])
    out += ["", "## Unresolved includes (generated, other targets or conditional)", ""]
    for k, v in res["unresolved"].items():
        out.append(f"- {k}: {v}")
    return "\n".join(out) + "\n"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    ap.add_argument("--top", type=int, default=40)
    ap.add_argument("--json", help="also write the full result as JSON to this path")
    args = ap.parse_args(argv)
    res = analyse(Path(args.root), args.top)
    if args.json:
        Path(args.json).write_text(json.dumps(res, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    sys.stdout.write(render(res))
    return 0


if __name__ == "__main__":
    sys.exit(main())
