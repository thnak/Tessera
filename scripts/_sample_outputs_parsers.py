#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""CMake-parsing half of the sample output-list gate (issue #1224).

Split from check_sample_outputs.py for the file-size rules; see that file's docstring
for the policy. This module only turns a sample CMakeLists.txt into its hand-kept
OUTPUT basenames: a deliberately small evaluator for the set/list/foreach shapes
those files use, plus the OUTPUT-section reader. It never guesses: a shape it does
not model that feeds an output is a SetupError there, not a silent pass here.
"""

from __future__ import annotations

import json
import re
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Set, Tuple


class SetupError(Exception):
    """The check cannot run at all (exit 2): never confused with drift (exit 1)."""


_VAR_RE = re.compile(r"\$\{([^}]+)\}")


def _commands(text: str) -> List[str]:
    """Split CMake text into one string per command (comments stripped)."""
    commands: List[str] = []
    current: List[str] = []
    depth = 0
    for line in text.splitlines():
        code = line.split("#", 1)[0]
        current.append(code)
        depth += code.count("(") - code.count(")")
        if depth <= 0 and any(part.strip() for part in current):
            joined = " ".join(current).strip()
            if joined:
                commands.append(joined)
            current = []
            depth = 0
    if current:
        joined = " ".join(current).strip()
        if joined:
            commands.append(joined)
    return commands


def _tokens(command: str) -> List[str]:
    """Whitespace-split a command body, keeping quoted spans together."""
    body = command[command.index("(") + 1 : command.rindex(")")]
    tokens: List[str] = []
    token: List[str] = []
    quoted = False
    for char in body:
        if char == '"':
            quoted = not quoted
            continue
        if char.isspace() and not quoted:
            if token:
                tokens.append("".join(token))
                token = []
            continue
        token.append(char)
    if token:
        tokens.append("".join(token))
    return tokens


def _expand(token: str, variables: Dict[str, List[str]], where: str) -> List[str]:
    """Expand one token; a bare ${VAR} splices the variable's list, embedded expands inline.

    An unset or multi-value name expands to itself, left for `hand_outputs` to reject:
    the sample files reference variables this evaluator deliberately does not model
    (TESSERA_SOURCE_DIR, CMAKE_CURRENT_SOURCE_DIR, ...) in commands that do not feed
    the output lists, and those must not stop the check. A name that does feed an
    output stays visibly unresolved (${...} in the expanded value) and is reported
    there, by the one consumer that cannot proceed without it.
    """
    match = _VAR_RE.fullmatch(token)
    if match:
        name = match.group(1)
        if name not in variables:
            return [token]
        return list(variables[name])
    if "${" not in token:
        return [token]
    expanded = token
    for name in _VAR_RE.findall(token):
        if name in variables and len(variables[name]) == 1:
            expanded = expanded.replace("${" + name + "}", variables[name][0])
    return [expanded]


def _expand_many(tokens: Sequence[str], variables: Dict[str, List[str]], where: str) -> List[str]:
    out: List[str] = []
    for token in tokens:
        out.extend(_expand(token, variables, where))
    return out


# Commands a foreach body may contain without feeding the output lists (the gallery's
# web-file lowering, a font copy, list(GET ...)): they cannot append to an output
# variable without a list(APPEND ...) this evaluator would see, so ignoring them is
# safe. A body whose only effect is such an append still runs its set/list through.
_IGNORED_IN_FOREACH = (
    "string", "get_filename_component", "math", "target_link_options",
    "add_executable", "add_test", "target_include_directories", "target_link_libraries",
    "target_compile_definitions", "target_compile_features", "target_compile_options",
    "set_property", "set_tests_properties", "separate_arguments", "file", "message",
)


def _run_simple(command: str, variables: Dict[str, List[str]], where: str) -> None:
    head = command.split("(", 1)[0].strip()
    if head == "set":
        tokens = _tokens(command)
        variables[tokens[0]] = _expand_many(tokens[1:], variables, where)
    elif head == "list" and _tokens(command)[:1] == ["APPEND"]:
        tokens = _tokens(command)
        variables.setdefault(tokens[1], []).extend(_expand_many(tokens[2:], variables, where))
    elif head == "list" or head in _IGNORED_IN_FOREACH:
        return
    else:
        raise SetupError("{}: unsupported command inside foreach: {!r}".format(where, command))


def _skip_foreach(commands: List[str], index: int) -> int:
    """Index just past the endforeach matching the foreach at `index` (plain values)."""
    depth = 1
    index += 1
    while index < len(commands) and depth > 0:
        if commands[index].startswith("foreach"):
            depth += 1
        elif commands[index].startswith("endforeach"):
            depth -= 1
        index += 1
    return index


def evaluate_cmake(
    text: str, where: str, stop_at: Optional[str] = None
) -> Tuple[Dict[str, List[str]], List[str]]:
    """Evaluate set/list/foreach up to `stop_at` (a command prefix), returning (vars, rest)."""
    variables: Dict[str, List[str]] = {}
    commands = _commands(text)
    index = 0
    while index < len(commands):
        command = commands[index]
        head = command.split("(", 1)[0].strip()
        if stop_at is not None and command.startswith(stop_at):
            return variables, commands[index:]
        if head == "set":
            tokens = _tokens(command)
            if not tokens:
                raise SetupError("{}: set() with no variable".format(where))
            variables[tokens[0]] = _expand_many(tokens[1:], variables, where)
        elif head == "list":
            tokens = _tokens(command)
            if len(tokens) < 2 or tokens[0] != "APPEND":
                raise SetupError("{}: unsupported list() in {!r}".format(where, command))
            variables.setdefault(tokens[1], []).extend(_expand_many(tokens[2:], variables, where))
        elif head == "foreach":
            tokens = _tokens(command)
            if len(tokens) == 4 and tokens[1] == "IN" and tokens[2] == "LISTS":
                loop_var, list_name = tokens[0], tokens[3]
                if list_name not in variables:
                    raise SetupError("{}: foreach over unset ${{{}}}".format(where, list_name))
                body: List[str] = []
                index += 1
                while index < len(commands) and not commands[index].startswith("endforeach"):
                    if commands[index].split("(", 1)[0].strip() == "foreach":
                        raise SetupError("{}: nested foreach() is not supported".format(where))
                    body.append(commands[index])
                    index += 1
                if index >= len(commands):
                    raise SetupError("{}: foreach without endforeach".format(where))
                sentinel = object()
                previous = variables.get(loop_var, sentinel)  # type: ignore[assignment]
                for value in list(variables[list_name]):
                    variables[loop_var] = [value]
                    for body_command in body:
                        _run_simple(body_command, variables, where)
                if previous is sentinel:
                    variables.pop(loop_var, None)
                else:
                    variables[loop_var] = previous  # type: ignore[assignment]
            elif len(tokens) >= 2 and tokens[1] != "IN":
                # A plain-value foreach (foreach (weight Regular ...)) whose body does
                # not feed the output lists: skip it without evaluating.
                index = _skip_foreach(commands, index)
                continue
            else:
                raise SetupError("{}: unsupported foreach() in {!r}".format(where, command))
        elif head == "endforeach":
            raise SetupError("{}: endforeach without foreach".format(where))
        # Every other command is irrelevant to the output lists and is skipped.
        index += 1
    return variables, []


def _output_tokens(commands: Sequence[str], where: str) -> List[str]:
    for command in commands:
        if command.startswith("add_custom_command"):
            tokens = _tokens(command)
            if "OUTPUT" not in tokens:
                raise SetupError("{}: add_custom_command without OUTPUT".format(where))
            tail = tokens[tokens.index("OUTPUT") + 1 :]
            # OUTPUT ends at the next section keyword (COMMAND / DEPENDS / ...).
            for keyword in ("COMMAND", "DEPENDS", "COMMENT", "VERBATIM", "BYPRODUCTS"):
                if keyword in tail:
                    tail = tail[: tail.index(keyword)]
            return tail
    raise SetupError("{}: no add_custom_command found".format(where))


def hand_outputs(cmake_path: Path, seeded: Dict[str, List[str]]) -> Set[str]:
    """The sample's hand-kept OUTPUT basenames (all outputs live in one generated dir)."""
    text = cmake_path.read_text(encoding="utf-8")
    variables, rest = evaluate_cmake(text, str(cmake_path), stop_at="add_custom_command")
    # The caller seeds the generated-dir names (GENERATED_DIR, _gallery_gen, ...):
    # the same variables the files set() from ${CMAKE_CURRENT_BINARY_DIR} or
    # ${PROJECT_BINARY_DIR}, which this evaluator does not model. Seeding before
    # evaluating would be cleaner; instead the outputs are expanded below with
    # the seeds applied, and each value's directory part is then discarded (the
    # comparison is by basename, and every output of these three samples lives
    # in one generated dir -- a second output dir would need its own seed name
    # in the caller and a note in the module docstring).
    variables.update(seeded)
    expanded = _expand_many(_output_tokens(rest, str(cmake_path)), variables, str(cmake_path))
    names: Set[str] = set()
    for value in expanded:
        name = Path(value.replace("\\", "/")).name
        if not name or "${" in name:
            # An unresolved ${...} in the file name itself means the output was
            # never expanded (a component variable the evaluator cannot see):
            # report it, never guess a basename. An unresolved directory prefix
            # (${CMAKE_CURRENT_BINARY_DIR}/generated/...) is harmless -- the
            # comparison is by basename and the directory is the seeded dir's.
            raise SetupError("{}: unresolved output {!r}".format(cmake_path, value))
        names.add(name)
    return names


def addon_outputs(project: Path, namespace: str) -> Set[str]:
    """`<ns>_add_on_*.hpp` a package contributes (cmake/TesseraAddOns.cmake's rule).

    Reads tessera.json's packages and each package's tessera-package.json: a
    `contributes.stylesheets` entry yields the stylesheets header, a
    `contributes.shaders` entry the shaders header. tessera-ui contributes neither
    today, so this is empty for all three samples; it exists so a future add-on
    header is compared instead of silently excused.
    """
    out: Set[str] = set()
    config_path = project / "tessera.json"
    if not config_path.is_file():
        return out
    try:
        config = json.loads(config_path.read_text(encoding="utf-8"))
    except json.JSONDecodeError:
        return out
    for package in config.get("packages", []):
        root = package.get("root", "")
        manifest_path = project / root / "tessera-package.json"
        if not manifest_path.is_file():
            continue
        try:
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        except json.JSONDecodeError:
            continue
        contributes = manifest.get("contributes", {})
        if contributes.get("stylesheets"):
            out.add("{}_add_on_stylesheets.hpp".format(namespace))
        if contributes.get("shaders"):
            out.add("{}_add_on_shaders.hpp".format(namespace))
    return out
