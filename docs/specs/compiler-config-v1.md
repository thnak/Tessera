# `compiler` of `tessera.json` and the optimize flags v1

Status: slice 0 of [ADR-097](../../decisions/ADR-097-compiler-analysis-and-pass-pipeline.md). Part of
[`project-config-v1.md`](project-config-v1.md): the `compiler` object is optional, and a project that omits
it compiles exactly as it did before the optimize stage existed. The stage and its passes are described in
[compiler optimizations](../design/compiler-optimizations.md).

## `compiler`

| Field | Type | Default | Notes |
|---|---|---|---|
| `optimize` | boolean | `true` | `false` switches every pass off |
| `passes` | object | `{}` | Pass name to `"on"` or `"off"`; a pass that is not named is on |

```json
{ "compiler": { "optimize": true, "passes": { "windowing": "off" } } }
```

Validation, in the style of `ui.limits` and `ui.cost` (a bad value fails the run with exit `1` and names the
key):

1. `compiler` is an object; an unknown key of it is an error.
2. `compiler.optimize` is `true` or `false`.
3. `compiler.passes` is an object, each key is the name of a pass listed below, and each value is the string
   `"on"` or `"off"`. A boolean is rejected: the words are the contract.
4. `optimize: false` wins over a pass that is `"on"`.

## Passes

| Name | Code | What it does |
|---|---|---|
| `windowing` | `TESSERA_OPT_WINDOWING` | Decides which `.map` lists are windowed ([ADR-087](../../decisions/ADR-087-dormant-subtrees-and-windowing.md) amendment 1) |
| `dead-hooks` | `TESSERA_OPT_DEAD_HOOKS` | Removes write-only state, empty inline effects, uncalled mutations and unreachable handlers; the first three report `TESSERA_HOOK_NO_EFFECT` (issue #1559 item 4) |

The order of the table is the order the passes run. A pass that is **off** still runs its checks, so the
diagnostics do not depend on the switch, and then leaves the module in the conservative state its rewrite
would otherwise have decided: for `windowing` that is no list windowed (every parent as if it had written
`windowing="off"`), and for `dead-hooks` it is the unchanged module (the checks run over a copy and still report
`TESSERA_HOOK_NO_EFFECT`). `windowing="on"` of the author does not override the switch.

The settings reach every entry that compiles through `tessera_codegen`. A consumer that lowers a project
from memory without it (the preview scene) runs the stage with its defaults.

## Command line

| Flag | Meaning |
|---|---|
| `--remarks` | also report what every pass decided: a line per remark on the console, and records with `severity: "remark"` in `--diagnostics-json` ([compiler-diagnostics-v1.md](compiler-diagnostics-v1.md) section 3.3) |
| `--remarks=<pass>` | the same for one pass |
| `--dump-ir-after=<pass>` | print the canonical IR JSON as it is after that pass |

An unknown pass name is a usage error (exit `2`) that lists the passes. The stage runs inside lowering, after
every component is lowered and before ids are assigned, so a dump has no `componentId` or `uiId` yet.
