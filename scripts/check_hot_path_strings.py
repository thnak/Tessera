#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Hot-path string-operation gate (ADR-086 section 7, slice 86c).

Over `src/ui/{paint,layout,frame,accessibility,scene}` the hot passes must not parse style values,
construct identifier `std::string`s from views, or compare/find a string view against a literal.
The check is a source ratchet like `check_source_size.py`: `scripts/hot-path-strings-allowlist.txt`
records the violations that exist today, one `path rule count` line each.

* a file/rule above its allowlisted count -> ERROR (the ratchet only turns one way),
* a file/rule below its allowlisted count -> WARN (tighten it with `--update`),
* a file/rule with violations that the allowlist does not name -> ERROR,
* an allowlist entry for a missing file or with a stale zero count -> ERROR/WARN,
* `--update` lowers counts, removes zero entries and adds the first table only when the file is
  absent; it refuses to raise an existing count or add a new violation.

Rules (token scan; comments and string contents are skipped):
  parse            an identifier named `parse_*` (a style-value parse call or helper)
  std-string-view  `std::string(expr)` / `std::string name(expr)` where the argument is not a
                   string literal (a construction that copies an identifier/text view)
  literal-compare  `==` or `!=` with a string literal on either side, or `.find("...")`

Exit codes: 0 = no errors (warnings are fine), 1 = at least one error, 2 = usage error.
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

SCRIPTS_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPTS_DIR.parent
ALLOWLIST = SCRIPTS_DIR / "hot-path-strings-allowlist.txt"
HOT_DIRS = ("paint", "layout", "frame", "accessibility", "scene")
RULES = ("parse", "std-string-view", "literal-compare")
SOURCE_SUFFIXES = (".cpp", ".hpp", ".h", ".cc", ".cxx")

_KEYWORDS = {
    "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break",
    "case", "catch", "char", "char8_t", "char16_t", "char32_t", "class", "compl", "concept",
    "const", "consteval", "constexpr", "constinit", "const_cast", "continue", "co_await",
    "co_return", "co_yield", "decltype", "default", "delete", "do", "double", "dynamic_cast",
    "else", "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto",
    "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not", "not_eq",
    "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register",
    "reinterpret_cast", "requires", "return", "short", "signed", "sizeof", "static",
    "static_assert", "static_cast", "struct", "switch", "template", "this", "thread_local",
    "throw", "true", "try", "typedef", "typeid", "typename", "union", "unsigned", "using",
    "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
}
_TYPE_START_WORDS = {
    "auto", "bool", "char", "char8_t", "char16_t", "char32_t", "const", "double", "float", "int",
    "long", "short", "signed", "unsigned", "void", "wchar_t", "volatile", "typename", "struct",
    "class", "enum",
}


def is_ident_start(c: str) -> bool:
    return c.isalpha() or c == "_"


def is_ident_char(c: str) -> bool:
    return c.isalnum() or c == "_"


def tokenize(text: str) -> List[Tuple[str, str]]:
    """A small C++ lexer: identifiers, string and char literals, operators, other punctuation."""
    tokens: List[Tuple[str, str]] = []
    i = 0
    n = len(text)

    def skip_line_comment() -> None:
        nonlocal i
        while i < n and text[i] != "\n":
            i += 1

    def skip_block_comment() -> None:
        nonlocal i
        i += 2
        while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
            i += 1
        i = min(n, i + 2)

    def raw_string() -> None:
        nonlocal i
        # Skip the optional prefix (`u8R"delim(...)delim"`).
        quote = text.index('"', i)
        i = quote + 1
        delim_end = text.find("(", i)
        if delim_end < 0:
            i = n
            return
        delimiter = text[i:delim_end]
        terminator = ")" + delimiter + '"'
        close = text.find(terminator, delim_end + 1)
        i = n if close < 0 else close + len(terminator)
        tokens.append(("string", ""))

    def quoted(quote_char: str) -> None:
        nonlocal i
        i += 1
        while i < n:
            if text[i] == "\\":
                i += 2
                continue
            if text[i] == quote_char:
                i += 1
                break
            i += 1
        tokens.append(("string", ""))

    while i < n:
        c = text[i]
        if c.isspace():
            i += 1
            continue
        if c == "/" and i + 1 < n:
            if text[i + 1] == "/":
                skip_line_comment()
                continue
            if text[i + 1] == "*":
                skip_block_comment()
                continue
        # Raw string literal with optional encoding prefix.
        raw_prefix = None
        for prefix in ("u8R\"", "uR\"", "UR\"", "LR\"", "R\""):
            if text.startswith(prefix, i):
                raw_prefix = prefix
                break
        if raw_prefix is not None:
            raw_string()
            continue
        # Normal string literal with optional encoding prefix.
        string_prefix = None
        for prefix in ('u8"', 'u"', 'U"', 'L"', '"'):
            if text.startswith(prefix, i):
                string_prefix = prefix
                break
        if string_prefix is not None:
            i += len(string_prefix) - 1
            quoted('"')
            continue
        char_prefix = None
        for prefix in ("u8'", "u'", "U'", "L'", "'"):
            if text.startswith(prefix, i):
                char_prefix = prefix
                break
        if char_prefix is not None:
            i += len(char_prefix) - 1
            quoted("'")
            continue
        if is_ident_start(c):
            start = i
            i += 1
            while i < n and is_ident_char(text[i]):
                i += 1
            tokens.append(("ident", text[start:i]))
            continue
        if c.isdigit():
            start = i
            i += 1
            while i < n and (text[i].isalnum() or text[i] in "._'"):
                i += 1
            tokens.append(("number", text[start:i]))
            continue
        two = text[i : i + 2]
        if two in ("::", "->", "==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=", "*=",
                   "/=", "%=", "&=", "|=", "^=", "<<", ">>", ".*"):
            tokens.append(("op", two))
            i += 2
            continue
        tokens.append(("op", c))
        i += 1
    return tokens


def scan_tokens(tokens: Sequence[Tuple[str, str]]) -> Dict[str, int]:
    counts = {"parse": 0, "std-string-view": 0, "literal-compare": 0}
    n = len(tokens)

    def tok(index: int) -> Optional[Tuple[str, str]]:
        return tokens[index] if 0 <= index < n else None

    def is_string(index: int) -> bool:
        return tok(index) is not None and tokens[index][0] == "string"

    for i, (kind, value) in enumerate(tokens):
        if kind == "ident" and value.startswith("parse_"):
            counts["parse"] += 1
        if kind == "op" and value in ("==", "!="):
            if is_string(i - 1) or is_string(i + 1):
                counts["literal-compare"] += 1
        if kind == "ident" and value == "find" and i >= 1 and tok(i - 1) in (
            ("op", "."),
            ("op", "->"),
        ):
            if tok(i + 1) == ("op", "(") and is_string(i + 2):
                counts["literal-compare"] += 1
        if kind == "ident" and value == "std":
            if tok(i + 1) == ("op", "::") and tok(i + 2) == ("ident", "string"):
                opened = tok(i + 3)
                if opened in (("op", "("), ("op", "{")):
                    first = tok(i + 4)
                    if first is not None and first != ("op", ")") and first != ("op", "}"):
                        if first[0] != "string":
                            counts["std-string-view"] += 1
                elif tok(i + 3) is not None and tok(i + 3)[0] == "ident":
                    if tok(i + 4) in (("op", "("), ("op", "{")):
                        first = tok(i + 5)
                        is_literal = first is not None and first[0] == "string"
                        qualified_type = (
                            first is not None
                            and first[0] == "ident"
                            and tok(i + 6) == ("op", "::")
                        )
                        is_function_decl = (
                            first is None
                            or first == ("op", "::")
                            or first == ("op", ")")
                            or (
                                first[0] == "ident"
                                and (
                                    first[1] in _TYPE_START_WORDS
                                    or (first[1] and first[1][0].isupper())
                                    or qualified_type
                                )
                            )
                        )
                        if not is_literal and not is_function_decl and first != ("op", ")"):
                            counts["std-string-view"] += 1
    return counts


def tracked_files() -> Optional[List[str]]:
    if shutil.which("git") is None:
        return None
    try:
        completed = subprocess.run(
            ["git", "-C", str(REPO_ROOT), "ls-files", "-z"],
            check=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
        )
    except (OSError, subprocess.CalledProcessError):
        return None
    return [name for name in completed.stdout.decode("utf-8", "replace").split("\0") if name]


def source_files() -> List[str]:
    prefixes = tuple("src/ui/{}/".format(name) for name in HOT_DIRS)
    tracked = tracked_files()
    if tracked is not None:
        paths = [p for p in tracked if p.startswith(prefixes) and p.endswith(SOURCE_SUFFIXES)]
    else:
        paths = []
        for name in HOT_DIRS:
            root = REPO_ROOT / "src" / "ui" / name
            if not root.is_dir():
                continue
            paths.extend(
                str(p.relative_to(REPO_ROOT)).replace("\\", "/")
                for p in root.rglob("*")
                if p.is_file() and p.suffix in SOURCE_SUFFIXES
            )
    return sorted(set(paths))


def scan_repo() -> Dict[Tuple[str, str], int]:
    counts: Dict[Tuple[str, str], int] = {}
    for rel in source_files():
        try:
            text = (REPO_ROOT / rel).read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        found = scan_tokens(tokenize(text))
        for rule in RULES:
            if found[rule] > 0:
                counts[(rel, rule)] = found[rule]
    return counts


def read_allowlist(path: Path) -> Dict[Tuple[str, str], int]:
    rows: Dict[Tuple[str, str], int] = {}
    if not path.is_file():
        return rows
    for number, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split()
        if len(parts) != 3 or parts[1] not in RULES or not parts[2].isdigit():
            raise SystemExit("error: {}:{}: expected `path rule count`".format(path.name, number))
        rows[(parts[0], parts[1])] = int(parts[2])
    return rows


def write_allowlist(path: Path, rows: Dict[Tuple[str, str], int]) -> None:
    lines = [
        "# SPDX-License-Identifier: MIT",
        "#",
        "# Today's hot-path string-operation violations (ADR-086 section 7, slice 86c).",
        "# Checked by scripts/check_hot_path_strings.py; each line is `path rule count`.",
        "# The ratchet only shrinks: a count may fall (`--update` lowers it) and may not rise.",
        "# Rules: parse, std-string-view, literal-compare.",
    ]
    for (rel, rule), count in sorted(rows.items()):
        if count > 0:
            lines.append("{} {} {}".format(rel, rule, count))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="compare against the allowlist")
    parser.add_argument(
        "--update",
        action="store_true",
        help="lower allowlisted counts and remove stale ones; never raises a count",
    )
    parser.add_argument("--allowlist", type=Path, default=ALLOWLIST)
    args = parser.parse_args(argv)
    if args.check and args.update:
        print("error: --check and --update are exclusive", file=sys.stderr)
        return 2

    current = scan_repo()
    allowlist_path: Path = args.allowlist
    existed = allowlist_path.is_file()
    allowed = read_allowlist(allowlist_path)

    if args.update:
        raised: List[str] = []
        if existed:
            for (rel, rule), count in sorted(current.items()):
                if count > allowed.get((rel, rule), 0):
                    raised.append(
                        "{} {}: {} violation(s), allowlist has {}".format(
                            rel, rule, count, allowed.get((rel, rule), 0)
                        )
                    )
        if raised:
            for line in raised:
                print("error: " + line + "; fix it instead of raising the allowlist", file=sys.stderr)
            return 1
        updated: Dict[Tuple[str, str], int] = {}
        for key, count in current.items():
            old = allowed.get(key, 0)
            updated[key] = count
            if existed and count < old:
                print("note: {} {}: tightened from {} to {}".format(key[0], key[1], old, count))
        write_allowlist(allowlist_path, updated)
        print(
            "hot-path-strings allowlist written: {} entr(ies), {} violation(s) across {} file(s)".format(
                len(updated), sum(updated.values()), len({key[0] for key in updated})
            )
        )
        return 0

    errors: List[str] = []
    warnings: List[str] = []
    for (rel, rule), count in sorted(current.items()):
        limit = allowed.get((rel, rule))
        if limit is None:
            errors.append(
                "{} {}: {} violation(s) not in the allowlist; migrate it".format(rel, rule, count)
            )
        elif count > limit:
            errors.append(
                "{} {}: {} violation(s) exceeds the allowlisted {}; the ratchet may not grow".format(
                    rel, rule, count, limit
                )
            )
        elif count < limit:
            warnings.append(
                "{} {}: {} violation(s) is below the allowlisted {}; tighten it with --update".format(
                    rel, rule, count, limit
                )
            )
    for (rel, rule), limit in sorted(allowed.items()):
        if not (REPO_ROOT / rel).is_file():
            errors.append("{} {}: allowlist names a file that does not exist".format(rel, rule))
        elif (rel, rule) not in current:
            warnings.append(
                "{} {}: allowlist entry ({}) is stale; remove it with --update".format(rel, rule, limit)
            )
    for line in warnings:
        print("WARN " + line)
    for line in errors:
        print("ERROR " + line)
    print(
        "hot-path-strings gate: {} error(s), {} warning(s), {} violation(s) across {} file(s)".format(
            len(errors), len(warnings), sum(current.values()), len({key[0] for key in current})
        )
    )
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
