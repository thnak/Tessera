#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Rewrites test files from <iostream> to tessera/testing/err_stream.hpp.

Including <iostream> costs about 0.68 s of CPU per translation unit, and most tests only print a
failure with std::cerr. `tessera::testing::err()` (include/tessera/testing/err_stream.hpp) writes the
same bytes with a header that costs about as much as <string>. This tool converts the files whose use
of iostream is *fully* covered by that header and leaves every other file untouched.

Dry-run by default: it reports what it would do. `--apply` writes the files.

    python scripts/convert_test_streams.py                  # report only
    python scripts/convert_test_streams.py --list           # one line per file with the reason
    python scripts/convert_test_streams.py --sample 80      # pick 80 convertible files spread
                                                            # round-robin over the directories
    python scripts/convert_test_streams.py --sample 80 --apply
    python scripts/convert_test_streams.py --sample 150 --apply \\
        --targets-from build/compile_commands.json         # whole multi-file targets first

A file is converted when
  * it lives under tests/ (not tests/golden, a generated tree or third_party) and is a hand-written
    .cpp that includes <iostream>;
  * every `std::cerr`/`std::cout` use is a statement that starts with it and continues with `<<`
    up to the closing semicolon (std::endl becomes "\n", std::flush is dropped, and the stateful
    manipulators std::hex/std::dec/std::fixed/std::setprecision(<literal>)/std::setw(<literal>)/
    std::left/std::right become their tessera::testing spellings, in a converted chain only);
  * it uses no other iostream facility (std::setfill, std::cin, std::ostream, std::clog,
    ..., or `using namespace std`).
    File streams are the one exception: a file that already includes <fstream> keeps it
    (std::ifstream/std::ofstream/std::ios::/std::streamsize/std::getline all come from there)
    and only loses <iostream>. Such files are reported as "still include another stream
    header", are not picked by --sample, and are taken only by --only after a build check.
  * a bare `std::ostringstream <var>;` declaration (no constructor arguments) becomes a
    `tessera::testing::TextBuilder <var>;` when every use of the variable inside its enclosing
    block is either a statement starting with `<var> << ...` (the same six spelling-rewritten
    manipulators are allowed in the chain; a `.rdbuf()` element requires the file to already
    include <fstream>, whose buffer the header drains) or a `<var>.str()` read. Any other use
    (constructor arguments, the `.str(x)` setter,
    passing the variable anywhere, a namespace-scope or class-member declaration, ...) refuses
    the file. The <sstream> include itself is kept, so such files stay "heavy" and are taken
    only by --only after a build check, like the <fstream> files above.

The 500-line source limit is checked on the converted text, formatted with clang-format when
it is on PATH: the longer `tessera::testing::err()` call can make clang-format wrap lines, so a
file is refused when the formatted conversion would newly breach the limit (over 500 lines and
not at or below its scripts/source-size-baseline.txt entry). Without clang-format the older
conservative margin applies instead, so a dry run never claims a conversion it cannot check.

The streamed values must be of a type the header formats (strings, characters, integers, floating
point, bool, pointers, enums); that cannot be decided textually, so a converted file is only correct
once it compiles: build the converted targets before committing.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
NEW_INCLUDE = '#include "tessera/testing/err_stream.hpp"'
IOSTREAM_INCLUDE = re.compile(r"^[ \t]*#[ \t]*include[ \t]*<iostream>[ \t]*(//.*)?\r?$", re.M)
SKIP_DIRS = {"golden", "generated", "third_party", "fixtures", "gen"}

# Anything from <iostream>/<ostream>/<ios>/<iomanip> the light header does not provide.
# File-stream facilities are NOT here: a file that includes <fstream> already provides them, so
# converting it only drops <iostream> (see FILE_STREAM_TOKENS and the checks in convert_text).
# std::ostringstream is audited separately (audit_ostringstream): only the bare declaration
# behind the `text << in.rdbuf()` idiom converts, to tessera::testing::TextBuilder.
# hex/dec/fixed/setprecision/setw/left/right are NOT here either (batches 5-6): the header spells
# them as its own stateful tags, so a use inside a converted << chain rewrites; audit_manipulators
# refuses any use outside one. Every other manipulator (setfill, scientific, ...) stays refused.
UNSUPPORTED = (
    "cin wcin wcout wcerr clog oct setfill setbase scientific "
    "defaultfloat hexfloat boolalpha noboolalpha showpos noshowpos showbase noshowbase uppercase "
    "nouppercase internal skipws noskipws ws ios_base ostream istream iostream "
    "istringstream stringstream stringbuf "
    "streampos streamoff put_time quoted ends"
).split()
UNSUPPORTED_RE = re.compile(r"\bstd::(" + "|".join(UNSUPPORTED) + r")\b")
# Facilities <fstream> provides, so a file using only these plus cerr/cout << statements converts
# by keeping its <fstream> include and dropping <iostream>. convert_text verifies the include is
# really there, that std::ios appears only as std::ios:: (an openmode), and that std::getline
# never reads from std::cin.
FILE_STREAM_TOKENS = ("ifstream", "ofstream", "fstream", "ios", "streamsize", "getline")
FILE_STREAM_RE = re.compile(r"\bstd::(" + "|".join(FILE_STREAM_TOKENS) + r")\b")
FSTREAM_INCLUDE = re.compile(r"^[ \t]*#[ \t]*include[ \t]*<fstream>[ \t]*(//.*)?\r?$", re.M)
BARE_IOS_RE = re.compile(r"\bstd::ios\b(?!::)")
GETLINE_RE = re.compile(r"\bstd::getline\s*\(([^,)]*)")
# A bare accumulator declaration is the only ostringstream form that converts. Anything else
# spelling std::ostringstream (constructor arguments, a qualified member type, ...) is refused
# by audit_ostringstream with the reason named.
OSSTREAM_DECL_RE = re.compile(r"\bstd::ostringstream\s+([A-Za-z_]\w*)\s*;")
OSSTREAM_TOKEN_RE = re.compile(r"\bstd::ostringstream\b")
STREAMBUF_TOKEN_RE = re.compile(r"\bstd::streambuf\b")
# Manipulators a TextBuilder chain cannot honour. hex/dec/fixed/setprecision/setw/left/right are
# deliberately absent (batches 5-6): the header provides them, so in a converted chain they
# rewrite instead of refusing; audit_manipulators still refuses them anywhere else.
CHAIN_MANIPULATORS_RE = re.compile(
    r"\bstd::(endl|flush|oct|setfill|setbase|scientific"
    r"|defaultfloat|hexfloat|boolalpha|noboolalpha|showpos|noshowpos|showbase|noshowbase"
    r"|uppercase|nouppercase|internal|skipws|noskipws|ws|put_time|quoted|ends)\b"
)
# The six stateful manipulators with a tessera::testing spelling. A setprecision/setw call
# argument must be an integer literal so the audit can see it is the tag and nothing else; a
# variable or expression argument refuses (see audit_chain_manipulators).
MANIPULATOR_RE = re.compile(r"\bstd::(hex|dec|fixed|setprecision|setw|left|right)\b")
SETPRECISION_CALL_RE = re.compile(r"\bstd::setprecision\s*\(\s*(-?\d+)\s*\)")
SETWIDTH_CALL_RE = re.compile(r"\bstd::setw\s*\(\s*(-?\d+)\s*\)")
USING_RE = re.compile(
    r"\busing\s+(namespace\s+std"
    # `using namespace std::chrono_literals` is not a stream facility; only the bare `std` is.
    r"(?![\w:]*::)|std::(cerr|cout|endl|flush|ostream)\b)")
STREAM_RE = re.compile(r"\bstd::(cerr|cout)\b")
# After conversion these still pull in most of what <iostream> costs, so the saving is small.
HEAVY_RE = re.compile(r"^[ \t]*#[ \t]*include[ \t]*<(sstream|fstream|istream|ostream|iomanip|format|print)>", re.M)
# The longer `tessera::testing::err()` makes clang-format wrap lines, so a file near the hard
# source-size limit can cross it after conversion. When clang-format is available the converted
# text is formatted and counted exactly (source-size breaches_limit); NEAR_SIZE_LIMIT is the
# fallback margin, and files at or over it stay unconverted on a box without the formatter.
NEAR_SIZE_LIMIT = 480
HARD_LINE_LIMIT = 500
SIZE_BASELINE = REPO / "scripts" / "source-size-baseline.txt"
# Files the converter must leave alone because converting them exposed a problem in the file itself
# (a warning or lint finding that only shows once the file is rebuilt or re-linted). One line each:
# `repo/relative/path.cpp | reason`; blank lines and lines starting with # are ignored.
SKIP_LIST = REPO / "scripts" / "convert_test_streams_skip.txt"
GENERATED_MARKERS = ("@generated", "DO NOT EDIT", "Generated by", "generated by")


def mask_source(text: str) -> str:
    """Blanks comments and string/char literals, keeping every offset and newline."""
    out = list(text)
    n = len(text)
    i = 0

    def blank(a: int, b: int) -> None:
        for k in range(a, min(b, n)):
            if out[k] != "\n":
                out[k] = " "

    while i < n:
        c = text[i]
        two = text[i : i + 2]
        if two == "//":
            j = text.find("\n", i)
            j = n if j < 0 else j
            blank(i, j)
            i = j
        elif two == "/*":
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            blank(i, j)
            i = j
        elif c == '"':
            raw = re.search(r'(?:u8|u|U|L)?R$', text[max(0, i - 3) : i]) is not None
            if raw:
                m = re.match(r'"([^()\\ \t\n]{0,16})\(', text[i:])
                if m:
                    end_tok = ")" + m.group(1) + '"'
                    j = text.find(end_tok, i + len(m.group(0)))
                    j = n if j < 0 else j + len(end_tok)
                    blank(i + 1, j - 1)
                    i = j
                    continue
            j = i + 1
            while j < n and text[j] != '"' and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            blank(i + 1, j)
            i = j + 1
        elif c == "'":
            if i > 0 and (text[i - 1].isalnum() or text[i - 1] == "_") and text[i - 1] not in "uUL8":
                i += 1  # digit separator
                continue
            j = i + 1
            while j < n and text[j] != "'" and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            blank(i + 1, j)
            i = j + 1
        else:
            i += 1
    return "".join(out)


def statement_end(masked: str, start: int) -> int:
    """Offset of the ';' ending the statement that begins at start, at bracket depth 0, or -1."""
    depth = 0
    for i in range(start, len(masked)):
        c = masked[i]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
            if depth < 0:
                return -1
        elif c == ";" and depth == 0:
            return i
    return -1


def split_chain(masked: str, start: int, end: int) -> list[tuple[int, int]]:
    """Spans of the top-level '<<' separated elements in masked[start:end]."""
    spans: list[tuple[int, int]] = []
    depth = 0
    last = start
    i = start
    while i < end:
        c = masked[i]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif depth == 0 and masked.startswith("<<", i):
            spans.append((last, i))
            i += 2
            last = i
            continue
        i += 1
    spans.append((last, end))
    return spans


# A stream at the start of a statement: after ';', a closing brace (possibly of a case label's
# block), ')' (an unbraced if/else/while/for body started on this line), else/do -- or right after
# a preprocessor directive line, which ends the previous token stream however it reads masked
# (the `#endif`/`#else` line itself is not code). The directive alternative anchors at a line
# start so a `#` inside an expression (stringize in a macro, already refused) cannot sneak in, and
# both alternatives anchor at the absolute end (\Z): `$` under MULTILINE would also match at any
# interior newline, letting a directive line far above the stream count as its boundary.
STATEMENT_START_OK = re.compile(r"(?:(?:[;{})]|\belse|\bdo)\s*|^[ \t]*#[^\n]*\n\s*)\Z", re.M)


def enclosing_block(masked: str, pos: int) -> tuple[int, int]:
    """The innermost `{...}` block enclosing pos, as (open+1, close) offsets; (0, len) at file scope.

    Only braces count: a declaration in the block can be shadowed in a nested block, which a
    point-in-enclosing-block check keeps out of the audit (the nested use is refused instead).
    """
    depth = 0
    open_at = -1
    i = pos
    while i >= 0:
        c = masked[i]
        if c == "}":
            depth += 1
        elif c == "{":
            if depth == 0:
                open_at = i
                break
            depth -= 1
        i -= 1
    if open_at < 0:
        return 0, len(masked)
    depth = 1
    for j in range(open_at + 1, len(masked)):
        c = masked[j]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return open_at + 1, j
    return open_at + 1, len(masked)


def audit_chain_manipulators(masked: str, a: int, b: int) -> tuple[list[tuple[int, int, str]], str | None]:
    """Audits the elements of one converted `<<` chain, masked[a:b] (the first `<<` excluded).

    The six manipulators with a tessera::testing spelling rewrite in place; a setprecision or
    setw argument must be an integer literal (a variable or expression cannot be audited, so it
    refuses). Any other manipulator refuses, exactly as before batches 5-6. Returns edits + reason.
    """
    edits: list[tuple[int, int, str]] = []
    seg = masked[a:b]
    for mm in MANIPULATOR_RE.finditer(seg):
        name = mm.group(1)
        if name == "setprecision":
            call = SETPRECISION_CALL_RE.match(seg, mm.start())
            if call is None:
                return [], "std::setprecision without an integer-literal argument"
            edits.append((a + mm.start(), a + call.end(), "tessera::testing::setprecision(" + call.group(1) + ")"))
            continue
        if name == "setw":
            call = SETWIDTH_CALL_RE.match(seg, mm.start())
            if call is None:
                return [], "std::setw without an integer-literal argument"
            if call.group(1).startswith("-") and int(call.group(1)) != 0:
                return [], "std::setw with a negative literal argument"
            edits.append((a + mm.start(), a + call.end(), "tessera::testing::setw(" + call.group(1) + ")"))
            continue
        edits.append((a + mm.start(), a + mm.end(), "tessera::testing::" + name))
    return edits, None


def audit_manipulators(masked: str, allowed: list[tuple[int, int]]) -> str | None:
    """Refuses any of the six header-spelled manipulators outside a converted chain span.

    `allowed` holds the (start, end) spans of the chains already audited by
    audit_chain_manipulators. A spelling anywhere else -- stored, passed, applied to a stream in
    a statement that did not convert -- keeps the file on <iostream>. Assumes the caller already
    refused the other manipulators.
    """
    for mm in MANIPULATOR_RE.finditer(masked):
        if not any(lo <= mm.start() < hi for lo, hi in allowed):
            return f"std::{mm.group(1)} outside a converted << chain"
    return None


def audit_ostringstream(masked: str, text: str) -> tuple[list[tuple[int, int, str]], str | None, list[tuple[int, int]]]:
    """Audits every std::ostringstream in the file; returns (decl edits, refusal reason).

    Only the bare `std::ostringstream <var>;` behind the read-a-file idiom converts (to a
    TextBuilder). Every use of the variable inside its enclosing block must be a statement
    starting with `<var> << ...` (the six spelling-rewritten manipulators may appear in the
    chain; a `.rdbuf()` element needs a <fstream> include, which the file keeps) or a
    `<var>.str()` read. Anything else refuses the whole file: a refused file is a success for
    this conversion, a wrong one is not. The returned spans are the statements audited here, so
    audit_manipulators can tell a rewritten manipulator from a stray one.
    """
    decls = list(OSSTREAM_DECL_RE.finditer(masked))
    tokens = list(OSSTREAM_TOKEN_RE.finditer(masked))
    if not decls and not tokens:
        return [], None, []
    if len(decls) != len(tokens):
        if STREAMBUF_TOKEN_RE.search(masked):
            return [], "uses std::streambuf", []
        return [], "uses std::ostringstream outside a bare declaration", []
    edits: list[tuple[int, int, str]] = []
    keep_spans: list[tuple[int, int]] = []
    for decl in decls:
        var = decl.group(1)
        token_start, token_end = decl.span()
        var_at = token_start + decl.start(1) - token_start
        block_start, block_end = enclosing_block(masked, token_start)
        if block_start == 0:
            return [], f"std::ostringstream {var} is declared at namespace scope, not in a block", []
        for use in re.finditer(r"\b" + re.escape(var) + r"\b", masked[block_start:block_end]):
            at = block_start + use.start()
            if at == var_at:
                continue  # the declaration's own variable name
            if at < token_start:
                return [], f"std::ostringstream {var} is used before its declaration", []
            nxt = masked[at + len(var):].lstrip()
            if nxt.startswith(".str"):
                if not re.match(r"\.str\s*\(\s*\)", nxt):
                    return [], f"std::ostringstream {var} uses the .str(x) setter", []
                continue
            if not nxt.startswith("<<"):
                return [], f"std::ostringstream {var} is used outside a << statement or .str() read", []
            if not STATEMENT_START_OK.search(masked[:at]):
                return [], f"std::ostringstream {var} << is not at the start of a statement", []
            end = statement_end(masked, at)
            if end < 0:
                return [], f"unterminated << statement on std::ostringstream {var}", []
            seg = masked[at:end]
            manip = CHAIN_MANIPULATORS_RE.search(seg)
            if manip:
                return [], f"std::ostringstream {var} chain uses std::{manip.group(1)}", []
            if ".rdbuf()" in seg and not FSTREAM_INCLUDE.search(text):
                return [], f"std::ostringstream {var} streams .rdbuf() without including <fstream>", []
            chain_edits, chain_reason = audit_chain_manipulators(masked, at, end)
            if chain_reason is not None:
                return [], f"std::ostringstream {var} " + chain_reason, []
            edits.extend(chain_edits)
            keep_spans.append((at, end))
        edits.append((token_start, token_end, "tessera::testing::TextBuilder " + var + ";"))
    if STREAMBUF_TOKEN_RE.search(masked):
        return [], "uses std::streambuf", []
    return edits, None, keep_spans


def convert_text(text: str) -> tuple[str | None, str]:
    """Returns (new_text, reason). new_text is None when the file cannot be converted."""
    if not IOSTREAM_INCLUDE.search(text):
        return None, "no <iostream> include"
    masked = mask_source(text)
    if USING_RE.search(masked):
        return None, "using-declaration for a std stream facility"
    m = UNSUPPORTED_RE.search(masked)
    if m:
        return None, "uses std::" + m.group(1)
    # The ostringstream accumulator: audited per declaration (see audit_ostringstream); its
    # bare declarations rewrite to TextBuilder and every converted use keeps the file needing
    # the err_stream include, exactly like a converted cerr/cout statement.
    oss_edits, oss_reason, oss_spans = audit_ostringstream(masked, text)
    if oss_reason is not None:
        return None, oss_reason
    # File streams ride on the file's own <fstream> include, which conversion keeps. Claim only
    # what that header provides: std::ios as an openmode (std::ios::binary, ...), never a bare
    # std::ios, and std::getline on a file/string stream, never on std::cin.
    if BARE_IOS_RE.search(masked):
        return None, "uses std::ios outside std::ios::"
    for gm in GETLINE_RE.finditer(masked):
        if re.search(r"\bcin\b", gm.group(1)):
            return None, "uses std::getline on std::cin"
    fm = FILE_STREAM_RE.search(masked)
    if fm and not FSTREAM_INCLUDE.search(text):
        return None, "uses std::" + fm.group(1) + " without including <fstream>"
    # Any other iostream spelling of a stream object: member calls, passing it on.
    edits: list[tuple[int, int, str]] = list(oss_edits)
    uses_stream = bool(oss_edits)
    for sm in STREAM_RE.finditer(masked):
        uses_stream = True
        head_start, head_end = sm.span()
        if not STATEMENT_START_OK.search(masked[:head_start]) and masked[:head_start].strip():
            return None, "std::" + sm.group(1) + " not at the start of a statement"
        after = masked[head_end:].lstrip()
        if not after.startswith("<<"):
            return None, "std::" + sm.group(1) + " is used without <<"
        end = statement_end(masked, head_end)
        if end < 0:
            return None, "unterminated std::" + sm.group(1) + " statement"
        if "\\\n" in text[head_start:end]:
            return None, "stream statement inside a macro"
        # a macro body line: the #define may begin earlier on the line
        line_start = text.rfind("\n", 0, head_start) + 1
        if re.match(r"\s*#\s*define\b", text[line_start:head_start]):
            return None, "stream statement inside a macro"
        target = "err" if sm.group(1) == "cerr" else "out"
        edits.append((head_start, head_end, "tessera::testing::" + target + "()"))
        chain_edits, chain_reason = audit_chain_manipulators(masked, head_end, end)
        if chain_reason is not None:
            return None, chain_reason
        edits.extend(chain_edits)
        elems = split_chain(masked, head_end, end)[1:]
        for a, b in elems:
            token = masked[a:b].strip()
            if token in ("std::endl", "std::flush"):
                ta = a + (len(masked[a:b]) - len(masked[a:b].lstrip()))
                tb = ta + len(token)
                if token == "std::endl":
                    edits.append((ta, tb, '"\\n"'))
                else:
                    # drop " << std::flush": remove from the previous "<<" up to the element end
                    op = masked.rfind("<<", head_end, a)
                    while op > head_end and masked[op - 1] in " \t\n":
                        op -= 1
                    edits.append((op, tb, ""))
    # One of the six header-spelled manipulators anywhere but inside an audited chain keeps the
    # file refused: its spelling is not rewritten, so it would not compile against the light header.
    chain_spans = list(oss_spans)
    for sm in STREAM_RE.finditer(masked):
        chain_end = statement_end(masked, sm.end())
        if chain_end >= 0:
            chain_spans.append((sm.start(), chain_end))
    stray = audit_manipulators(masked, chain_spans)
    if stray is not None:
        return None, stray
    # Any std::cerr/cout left inside a string is masked, so what remains is code we have handled.
    new = text
    for a, b, rep in sorted(edits, reverse=True):
        new = new[:a] + rep + new[b:]
    if re.search(r"\bstd::(endl|flush)\b", mask_source(new)):
        return None, "std::endl/std::flush outside a converted statement"
    new = add_include(new, uses_stream)
    return new, "ok" if uses_stream else "ok (the include was unused)"


def add_include(text: str, uses_stream: bool = True) -> str:
    """Swaps the include; a file that never streams just loses it (it needs nothing in its place)."""
    text = re.sub(IOSTREAM_INCLUDE.pattern + r"\n?", "", text, count=1, flags=re.M)
    text = text.lstrip("\n") if text.startswith("\n") else text
    # Collapse the blank line a removed include may leave behind at a block boundary.
    text = re.sub(r"\n\n\n+", "\n\n", text)
    if NEW_INCLUDE in text or not uses_stream:
        return text
    inc = re.search(r"^[ \t]*#[ \t]*include\b.*$", text, re.M)
    if inc is None:
        return NEW_INCLUDE + "\n\n" + text
    if '"' in inc.group(0):
        return text[: inc.start()] + NEW_INCLUDE + "\n" + text[inc.start() :]
    return text[: inc.start()] + NEW_INCLUDE + "\n\n" + text[inc.start() :]


def is_generated(path: Path, text: str) -> bool:
    if any(part in SKIP_DIRS for part in path.parts) or ".g." in path.name:
        return True
    head = "\n".join(text.splitlines()[:5])
    return any(marker in head for marker in GENERATED_MARKERS)


def read_text(path: Path) -> str:
    """Reads as LF text; write_text puts CRLF back, so a CRLF file stays CRLF."""
    with path.open("r", encoding="utf-8", errors="surrogateescape", newline="") as fh:
        return fh.read().replace("\r\n", "\n")


def write_text(path: Path, text: str) -> None:
    if b"\r\n" in path.read_bytes():
        text = text.replace("\n", "\r\n")
    with path.open("w", encoding="utf-8", errors="surrogateescape", newline="") as fh:
        fh.write(text)


def candidates(root: Path) -> list[Path]:
    return sorted(p for p in (root / "tests").rglob("*.cpp") if p.is_file())


def load_skip_list(path: Path) -> dict[Path, str]:
    skips: dict[Path, str] = {}
    if not path.is_file():
        return skips
    for line in read_text(path).splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        name, _, reason = line.partition("|")
        skips[Path(name.strip())] = reason.strip() or "no reason given"
    return skips


def count_lines(text: str) -> int:
    """Line count the way scripts/check_source_size.py counts: a trailing newline adds no line."""
    if not text:
        return 0
    return text.count("\n") + (0 if text.endswith("\n") else 1)


def load_size_baseline(path: Path) -> dict[str, int]:
    """path -> pinned line count, mirroring check_source_size.read_baseline."""
    entries: dict[str, int] = {}
    if not path.is_file():
        return entries
    for line in path.read_text(encoding="utf-8").splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        parts = stripped.split()
        if len(parts) == 2 and parts[1].isdigit():
            entries[parts[0]] = int(parts[1])
    return entries


_clang_format: str | None = None
_clang_format_checked = False


def clang_format_bin() -> str | None:
    """The formatter, looked up once. None means: measure nothing, use NEAR_SIZE_LIMIT."""
    global _clang_format, _clang_format_checked
    if not _clang_format_checked:
        _clang_format_checked = True
        _clang_format = shutil.which("clang-format")
    return _clang_format


_format_cache: dict[int, int] = {}


def formatted_line_count(text: str, root: Path) -> int | None:
    """Lines in `text` after clang-format with the repo style, or None when unavailable.

    The repo .clang-format sits at the root; `--style=file:<path>` pins it regardless of where
    the scratch file lives. Cached by content hash so repeat dry runs stay cheap.
    """
    fmt = clang_format_bin()
    if fmt is None:
        return None
    key = hash(text)
    if key in _format_cache:
        return _format_cache[key]
    style = root / ".clang-format"
    with tempfile.TemporaryDirectory() as scratch:
        probe = Path(scratch) / "probe.cpp"
        probe.write_text(text)
        cmd = [fmt, "-i"]
        if style.is_file():
            cmd.append("--style=file:" + str(style))
        cmd.append(str(probe))
        try:
            subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            lines = count_lines(probe.read_text(encoding="utf-8", errors="surrogateescape"))
        except (OSError, subprocess.CalledProcessError):
            lines = count_lines(text)
    _format_cache[key] = lines
    return lines


def breaches_limit(rel: Path, new_text: str, root: Path, baseline: dict[str, int]) -> str | None:
    """Why the converted text must be refused on size grounds, or None when it may proceed.

    The gate fails a file that is over 500 lines and either new or grown past its baseline
    entry, so conversion is refused exactly then. A file already over the limit at or below its
    baseline converts freely (its count does not grow past the pinned number), and a file whose
    formatted conversion stays within 500 converts however close to the margin it started.
    """
    measured = formatted_line_count(new_text, root)
    if measured is None:
        # No formatter: keep the conservative margin so the claim stays honest.
        if count_lines(new_text) >= NEAR_SIZE_LIMIT:
            return "within 20 lines of the 500-line source limit (no clang-format to verify)"
        return None
    if measured <= HARD_LINE_LIMIT:
        return None
    pinned = baseline.get(rel.as_posix())
    if pinned is not None and measured <= pinned:
        return None
    where = f" (baseline allows {pinned})" if pinned is not None else ""
    return f"conversion would grow it to {measured} lines, over the 500-line source limit{where}"


def classify(root: Path, files: list[Path]) -> list[tuple[Path, str | None, str]]:
    result = []
    skips = load_skip_list(SKIP_LIST)
    baseline = load_size_baseline(root / "scripts" / "source-size-baseline.txt")
    for p in files:
        rel = p.relative_to(root)
        text = read_text(p)
        if not IOSTREAM_INCLUDE.search(text):
            continue
        if is_generated(rel, text):
            result.append((rel, None, "generated, golden or third_party"))
            continue
        if rel in skips:
            result.append((rel, None, "known problem: " + skips[rel]))
            continue
        new, reason = convert_text(text)
        if new is not None:
            refusal = breaches_limit(rel, new, root, baseline)
            if refusal is not None:
                new, reason = None, refusal
        result.append((rel, new, reason))
    return result


def sample(items: list[tuple[Path, str | None, str]], count: int) -> list[Path]:
    """Round-robin over directories so a pilot covers the tree."""
    groups: dict[Path, list[Path]] = {}
    for rel, new, _ in items:
        if new is not None and not HEAVY_RE.search(new):
            groups.setdefault(rel.parent, []).append(rel)
    picked: list[Path] = []
    queues = [groups[k] for k in sorted(groups)]
    while len(picked) < count and any(queues):
        for q in queues:
            if q and len(picked) < count:
                picked.append(q.pop(0))
    return picked


def targets_of(compile_commands: Path, root: Path) -> dict[Path, str]:
    """Maps each source file (repo-relative) to its CMake target, from compile_commands.json.

    The target is the `CMakeFiles/<target>.dir/` part of the object path, so a source compiled into
    several targets keeps the last one; test sources belong to one executable each.
    """
    mapping: dict[Path, str] = {}
    for entry in json.loads(compile_commands.read_text(encoding="utf-8")):
        m = re.search(r"CMakeFiles/([^/\\]+)\.dir/", entry.get("output", "") or entry.get("command", ""))
        if m is None:
            continue
        src = Path(entry["file"])
        if not src.is_absolute():
            src = Path(entry.get("directory", ".")) / src
        try:
            mapping[src.resolve().relative_to(root)] = m.group(1)
        except ValueError:
            continue
    return mapping


def select_by_target(items: list[tuple[Path, str | None, str]], count: int, target_of: dict[Path, str]) -> list[Path]:
    """Whole multi-file targets first (largest first), so their compile time drops; then a spread fill.

    Only targets with at least two convertible files are taken whole, and only while they fit in count.
    """
    # A file no configured target compiles (another platform's, or an option that is off) cannot be
    # verified by a build, so it is not picked.
    convertible = [i for i in items if i[1] is not None and not HEAVY_RE.search(i[1]) and i[0] in target_of]
    by_target: dict[str, list[Path]] = {}
    for rel, _, _ in convertible:
        if rel in target_of:
            by_target.setdefault(target_of[rel], []).append(rel)
    picked: list[Path] = []
    for name in sorted(by_target, key=lambda t: (-len(by_target[t]), t)):
        files = by_target[name]
        if len(files) >= 2 and len(picked) + len(files) <= count:
            picked.extend(sorted(files))
    taken = set(picked)
    rest = [i for i in convertible if i[0] not in taken]
    return picked + sample(rest, count - len(picked))


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", type=Path, default=REPO, help="repository root (default: this checkout)")
    ap.add_argument("--apply", action="store_true", help="write the converted files")
    ap.add_argument("--list", action="store_true", help="print one line per file")
    ap.add_argument("--sample", type=int, default=0, help="convert only N files, spread over directories")
    ap.add_argument("--targets-from", type=Path, default=None, metavar="COMPILE_COMMANDS",
                    help="with --sample: take whole multi-file CMake targets first (needs a configured build)")
    ap.add_argument("--only", nargs="*", default=[], help="convert only these repo-relative paths")
    args = ap.parse_args(argv)

    root = args.root.resolve()
    items = classify(root, candidates(root))
    ok = [i for i in items if i[1] is not None]
    bad = [i for i in items if i[1] is None]

    selected = {rel for rel, _, _ in ok}
    if args.sample:
        if args.targets_from:
            selected = set(select_by_target(items, args.sample, targets_of(args.targets_from, root)))
        else:
            selected = set(sample(items, args.sample))
    if args.only:
        selected = {Path(o) for o in args.only} & selected

    reasons: dict[str, int] = {}
    for _, _, reason in bad:
        reasons[reason] = reasons.get(reason, 0) + 1

    if args.list:
        for rel, new, reason in items:
            print(("CONVERT " if new is not None else "SKIP    ") + rel.as_posix() + "  " + reason)
    print(f"files including <iostream>: {len(items)}")
    print(f"convertible: {len(ok)}")
    heavy = sum(1 for rel, new, _ in ok if HEAVY_RE.search(new or ""))
    print(f"  of which still include another stream header (<sstream>, <fstream>, ...): {heavy}")
    print(f"not convertible: {len(bad)}")
    for reason, n in sorted(reasons.items(), key=lambda kv: (-kv[1], kv[0])):
        print(f"  {n:5d}  {reason}")
    if args.apply:
        written = 0
        for rel, new, _ in ok:
            if rel in selected and new is not None:
                write_text(root / rel, new)
                written += 1
        print(f"written: {written}")
    else:
        print(f"dry run: {len(selected)} files would be written (use --apply)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
