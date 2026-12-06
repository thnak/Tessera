#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fusible share of a scene (#1298 slice 0): how many IR nodes match the three fusion patterns and how
many of those a closed-world stylesheet proof would let the compiler fuse.

It reads the IR JSON of `tessera_codegen --emit-ir` and the app's stylesheets, and only counts: nothing
is rewritten. A count is per IR template node, so a row component repeated by a loop is weighted with
`--weight Component=N` (the number of instances).

Patterns (docs/design/perf-fusion-slice0.md):
  box_text    a View whose only child is a Text with no events and no id/ref/role/automationId prop
  synthetic   the same with a Text that has no props at all (the compiler-made child of `<View>text</View>`)
  wrapper     a single-child element with no class, style, event, role, id or ref

The proof looks at the *inner* element (the Text, or the wrapper's child): a rule whose rightmost compound
can match it and that sets a blocked property fails the proof. Two policies: `lenient` blocks what the
issue lists (margin, position, transform, opacity, filter, z-index, overflow, animation, transition,
flex item properties), `strict` also blocks box styling on the inner element (padding, border,
background, size), which a composite of one box could not paint separately. A rule is assumed to match
when its rightmost compound does, whatever its ancestors and pseudo-classes say (conservative).
"""

import argparse
import json
import re
import sys

LENIENT = (
    "margin", "position", "top", "left", "right", "bottom", "inset", "transform", "opacity",
    "filter", "z-index", "overflow", "animation", "transition", "flex-grow", "flex-shrink",
    "flex-basis", "flex", "align-self", "order", "display", "visibility", "content-visibility",
)
STRICT_EXTRA = (
    "padding", "border", "background", "width", "height", "min-width", "min-height", "max-width",
    "max-height", "box-shadow", "outline", "box-sizing",
)
IDENTITY_PROPS = {"id", "ref", "role", "automationId", "tabIndex", "key"}


def blocked(prop, names):
    return any(prop == n or prop.startswith(n + "-") for n in names)


def parse_css(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    rules = []
    for m in re.finditer(r"([^{}@]+)\{([^{}]*)\}", text):
        decls = [d.split(":", 1)[0].strip() for d in m.group(2).split(";") if ":" in d]
        for selector in m.group(1).split(","):
            selector = selector.strip()
            if selector:
                rules.append((selector, decls))
    return rules


def rightmost(selector):
    compound = re.split(r"[\s>+~]+", selector.strip())[-1]
    tag = re.match(r"^[A-Za-z][A-Za-z0-9-]*", compound)
    classes = set(re.findall(r"\.([A-Za-z_][\w-]*)", compound))
    return (tag.group(0) if tag else None), classes, bool(re.search(r"#", compound))


def classes_of(node):
    value = node.get("props", {}).get("className")
    if value is None:
        return set(), False
    if isinstance(value, str):
        return set(value.split()), False
    if isinstance(value, dict) and value.get("kind") == "template":
        known, dynamic = set(), False
        for part in value.get("parts", []):
            if isinstance(part, str):
                known.update(part.split())
            else:
                dynamic = True
        return known, dynamic
    return set(), True


def props_blockers(rules, kind, classes, names):
    hits = set()
    for selector, decls in rules:
        tag, need, has_id = rightmost(selector)
        if has_id:
            continue
        if tag is not None and tag.lower() != kind.lower():
            continue
        if not need <= classes:
            continue
        if tag is None and not need:
            continue  # a universal rule is not specific to this element
        hits.update(d for d in decls if blocked(d, names))
    return hits


def identity_free(node):
    return not node.get("events") and not (IDENTITY_PROPS & set(node.get("props", {})))


def inner_status(rules, node):
    """lenient, strict: True when no rule can give the inner element a blocked property."""
    if "style" in node and node["style"]:
        return False, False
    classes, dynamic = classes_of(node)
    if dynamic:
        return None, None  # a class chosen at run time cannot be proven
    kind = node["kind"]
    return (not props_blockers(rules, kind, classes, LENIENT),
            not props_blockers(rules, kind, classes, LENIENT + STRICT_EXTRA))


def walk(node, visit):
    visit(node)
    for child in node.get("children", []):
        walk(child, visit)
    for key in ("fallback", "itemTemplate"):
        if isinstance(node.get(key), dict):
            walk(node[key], visit)


def analyse(component, rules):
    counts = dict(nodes=0, box_text=0, box_text_len=0, box_text_strict=0, synthetic=0,
                  synthetic_len=0, wrapper=0, wrapper_len=0, wrapper_strict=0, unproven=0)

    def visit(node):
        counts["nodes"] += 1
        children = node.get("children", [])
        if node.get("condition") or node.get("loop") or len(children) != 1:
            return
        child = children[0]
        if child.get("condition") or child.get("loop") or child.get("children"):
            pass
        if node["kind"] == "View" and child["kind"] == "Text" and identity_free(child) \
                and not child.get("children"):
            lenient, strict = inner_status(rules, child)
            counts["box_text"] += 1
            if lenient is None:
                counts["unproven"] += 1
            else:
                counts["box_text_len"] += lenient
                counts["box_text_strict"] += strict
            if not child.get("props"):
                counts["synthetic"] += 1
                counts["synthetic_len"] += 1
        node_classes, node_dynamic = classes_of(node)
        if node["kind"] in ("View",) and not node_classes and not node_dynamic \
                and not node.get("style") and identity_free(node) and not node.get("provider") \
                and child["kind"] in ("View", "Text") and identity_free(child):
            lenient, strict = inner_status(rules, child)
            counts["wrapper"] += 1
            if lenient is None:
                counts["unproven"] += 1
            else:
                counts["wrapper_len"] += lenient
                counts["wrapper_strict"] += strict

    walk(component["root"], visit)
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("--ir", required=True, help="IR JSON from tessera_codegen --emit-ir")
    parser.add_argument("--css", nargs="+", required=True, help="the app stylesheets")
    parser.add_argument("--weight", action="append", default=[], metavar="NAME=N",
                        help="instances of a component (a row repeated by a loop)")
    parser.add_argument("--only-prefix", default="", help="report components whose source path starts with this")
    args = parser.parse_args()
    rules = []
    for path in args.css:
        with open(path, encoding="utf-8") as handle:
            rules += parse_css(handle.read())
    weights = {k: int(v) for k, v in (w.split("=") for w in args.weight)}
    with open(args.ir, encoding="utf-8") as handle:
        module = json.load(handle)
    total = {}
    print(f"{'component':<16}{'weight':>7}{'nodes':>7}{'boxtext':>8}{'ok_len':>7}{'ok_str':>7}"
          f"{'synth':>6}{'wrap':>6}{'w_len':>6}{'w_str':>6}{'unprv':>6}")
    for component in module["components"]:
        src = component.get("source", {}).get("file", "")
        if args.only_prefix and not src.startswith(args.only_prefix):
            continue
        weight = weights.get(component["name"], 1)
        c = analyse(component, rules)
        print(f"{component['name']:<16}{weight:>7}{c['nodes']:>7}{c['box_text']:>8}{c['box_text_len']:>7}"
              f"{c['box_text_strict']:>7}{c['synthetic']:>6}{c['wrapper']:>6}{c['wrapper_len']:>6}"
              f"{c['wrapper_strict']:>6}{c['unproven']:>6}")
        for key, value in c.items():
            total[key] = total.get(key, 0) + value * weight
    print(f"{'TOTAL weighted':<16}{'':>7}{total['nodes']:>7}{total['box_text']:>8}{total['box_text_len']:>7}"
          f"{total['box_text_strict']:>7}{total['synthetic']:>6}{total['wrapper']:>6}{total['wrapper_len']:>6}"
          f"{total['wrapper_strict']:>6}{total['unproven']:>6}")
    removable_len = total["box_text_len"] + total["wrapper_len"]
    removable_str = total["box_text_strict"] + total["wrapper_strict"]
    if total["nodes"]:
        print(f"\nphysical nodes a fuser could remove: lenient {removable_len} "
              f"({100 * removable_len / total['nodes']:.1f}% of {total['nodes']}), "
              f"strict {removable_str} ({100 * removable_str / total['nodes']:.1f}%)")


if __name__ == "__main__":
    sys.exit(main())
