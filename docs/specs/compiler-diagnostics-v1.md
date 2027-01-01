# Compiler diagnostics document v1

Status: proposed. Normative for `tools/codegen/` (the `--diagnostics-json` output and the browser
module) and for anything that consumes it. Companion to [`jsx-subset-v1.md`](jsx-subset-v1.md)
section 13 (the diagnostics themselves), [`ir-v1.md`](ir-v1.md) section 9 (IR validation) and
[`designer-protocol-v1.md`](designer-protocol-v1.md) section 3 (the wire shapes this reuses).

Terms: **diagnostic** is one reported problem (code, severity, message, span); **span** is a byte
range in a UTF-8 file with a resolved line/column pair; **document** is the JSON value this spec
defines. "V1" is the first-release scope ([AGENTS.md](../../AGENTS.md#non-negotiables) rule 8).

## 1. Why this artifact exists

The native CLI has always reported diagnostics, but only as *text*: the driver formats each one at
the moment it is reported, so the span is gone by the time anything else could consume it. The
design-time preview (issue #165, [`reference-equantic-ui.md`](../design/reference-equantic-ui.md)
section 7.4 slice P1) has to list diagnostics **with spans** in a browser, and its acceptance is that
those diagnostics match the native compiler's for the same input.

Both halves need one machine-readable form, so this is a versioned artifact rather than a private
output format: the page, CI and the eventual MCP `diagnostics` tool
([ADR-045](../../decisions/ADR-045-browser-hosted-studio.md) item 6) all read it.

## 2. Document

```json
{
  "diagnostics": [
    {
      "code": "TESSERA_IR_UNSUPPORTED",
      "message": "`<Nope>` is neither an intrinsic element nor a component declared or imported in this file",
      "severity": "error",
      "span": {
        "file": "ui/Counter.tsx",
        "offset": 44,
        "length": 6,
        "line": 3,
        "column": 11,
        "endLine": 3,
        "endColumn": 17
      },
      "suggestion": "declare or import the component, or fix the tag"
    }
  ],
  "diagnosticsVersion": 1,
  "file": "ui/Counter.tsx"
}
```

| Field | Type | Required | Meaning |
|---|---|---|---|
| `diagnosticsVersion` | integer | yes | Must be `1`. Section 6 |
| `file` | string | yes | The primary input of the run, POSIX separators; `""` when the run had no input |
| `diagnostics` | Diagnostic[] | yes | Every diagnostic of the run, in report order. Always present, `[]` when there are none |

An empty `diagnostics` array means the input compiled without diagnostics; it is a **success**
document, not a missing one. A consumer must never treat "no diagnostics" and "no document" alike: a
run that could not produce a document failed (section 5).

## 3. Diagnostic

| Field | Type | Required | Meaning |
|---|---|---|---|
| `code` | string | yes | A stable `TESSERA_*` code ([`error-model-v1.md`](error-model-v1.md) section 3). `""` only for a message the CLI could not classify |
| `severity` | string | yes | `"error"` or `"warning"`; `"remark"` only on a run with `--remarks` (section 3.3). The spelling of [`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md) section 13.1, never the enum name |
| `message` | string | yes | The user-facing text, already bounded (section 4) |
| `span` | SourceSpan | no | Omitted when the diagnostic has no source location |
| `suggestion` | string | no | Omitted when empty |
| `related` | RelatedSpan[] | no | Omitted when empty; each entry is `{ "span": SourceSpan, "message": string }` |

`span` is the **SourceSpan of [`designer-protocol-v1.md`](designer-protocol-v1.md) section 3.1**, which
is the same span as [`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md) section 13.2: project-relative
`file` with POSIX separators, byte `offset` and `length` into the UTF-8 source, and 1-based
`line`/`column` where a column counts Unicode code points, with `endLine`/`endColumn` exclusive.

A **missing** `span` is meaningful: a setup or usage error (a bad flag, an unreadable file) has no
source position, and placing it at `1:1` would underline the first character of a file it never
examined. Consumers must render such a diagnostic without a location, not with a guessed one.

### 3.1 CSS-module codes (issue #463)

A `*.module.css` file is scoped at compile time
([`css-isolation.md`](../design/css-isolation.md)), so its class map is known exactly and a mistake
in it is a hard error rather than a warning:

| Code | Severity | Meaning |
|---|---|---|
| `TESSERA_CSS_MODULE_UNKNOWN_CLASS` | error | `styles.x` names no `.x` in the imported module file; the message names the file and the class |
| `TESSERA_CSS_MODULE_UNUSED_CLASS` | warning | a class in a module file that no TSX in the project reads |
| `TESSERA_COMPONENT_SHADOWS_LIBRARY` | warning | an application component has the name of a compiled `tessera-ui` component; the application keeps the name and the library's compiles as `TesseraUi<Name>` ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 4) |
| `TESSERA_CSS_MODULE_HASH_COLLISION` | error | two module files in one project share a 24-bit path hash; the message names both |
| `TESSERA_CSS_MODULE_GLOBAL_BLOCK` | error | `:global { ... }` block form; only `:global(.x)` is supported |
| `TESSERA_CSS_MODULE_MALFORMED_GLOBAL` | error | a `:global(` with no matching `)` |
| `TESSERA_CSS_MODULE_MALFORMED` | error | unbalanced braces or a truncated construct in a module file |
| `TESSERA_JSX_STYLES_DYNAMIC` | error | a `className` reads a CSS module but is neither one foldable class string nor a conditional of constant `styles.<ident>` reads: a bare `styles`, or any expression the compiler cannot evaluate. `styles[k]` and `{...styles}` are refused earlier, by `TESSERA_JSX_SUBSET_MEMBER` and `TESSERA_JSX_SUBSET_SPREAD` |

`TESSERA_CSS_MODULE_UNKNOWN_CLASS` is an error, unlike the unknown-class warning of a plain
`className` ([`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md) section 10.3): a plain class name may be
defined by any sheet in the project, so the compiler cannot know it is wrong, while a module class is
defined by exactly one file the compiler has read.

### 3.2 Cost codes (issue #1392)

Cost diagnostics are always warnings: they never stop a build and never change the generated C++.

| Code | Severity | Meaning |
|---|---|---|
| `TESSERA_IR_LARGE_RECORD` | warning | a declared or synthesized record whose generated aggregate is estimated above **256 bytes** or has more than **24 fields** after nested records are flattened; the span is the record's declaration, the message names both numbers and both limits, the suggestion is to split it or keep the bulk in a service and pass an id |

| `TESSERA_IR_LARGE_PROP_BY_VALUE` | warning | a prop or a `useState`/`useReducer` slot of a component whose type is a record over those limits, or `optional<Record>` of one; one warning per member, on the component's span (a prop and a state slot carry no span of their own in the IR). `list<Record>` is not reported: the prop holds a vector header, and the record warning above covers the element |

The estimate is the size of the generated C++ aggregate on a 64-bit target, summed in declaration order
with natural alignment: `bool` 1, `int` 4, `float`/`length`/`node_ref` 8, `string`/`color` 32, `list<T>` 24
(the elements are on the heap), `optional<T>` the value plus a presence flag, a nested record its own
estimate. The defaults are 256 bytes and 24 fields.

The limits are project policy: `ui.cost.largeRecordBytes` and `ui.cost.largeRecordFields` in `tessera.json`
([`project-config-v1.md`](project-config-v1.md)); `0` turns a check off, and a negative or non-integer value is
a config error like `ui.limits`. The warnings are a pass of their own over the lowered module
(`lowering::cost_warnings(module, limits)`) that the CLI runs with the project's limits, and they are
reported like `TESSERA_CSS_MODULE_UNUSED_CLASS`: lowering itself reports none, and `ir::validate()` reports
hard errors only. There is no separate large-list code: `TESSERA_WINDOWING_INELIGIBLE` (ADR-087) already
warns for a list that is not windowed. The estimate is held to the truth by `codegen_record_sizeof`, which
compares it with `sizeof` of the generated aggregates (libstdc++, x86-64).

### 3.3 Optimize codes and remarks (ADR-097)

The code space `TESSERA_OPT_*` is reserved for the optimize stage ([ADR-097](../../decisions/ADR-097-compiler-analysis-and-pass-pipeline.md)):
each pass owns `TESSERA_OPT_<NAME>`, where `<NAME>` is its kebab-case name in upper snake case. A code of this
space is never an error and never a warning by itself: a pass reports a **remark** with it, and a remark is
written to the document only on a run with `--remarks[=<pass>]`, as a record with `severity: "remark"`, the
pass's code, the span of the construct it is about, and `message` = what happened, then `": "` and the reason
when there is one. A remark never changes the exit code. The records of a run without the flag are exactly what
they were before the stage existed. A remark that an author should act on is **also** reported as a warning under
its own, older code (`TESSERA_WINDOWING_INELIGIBLE`); that warning is not behind the flag.

| Code | Pass | Meaning |
|---|---|---|
| `TESSERA_OPT_WINDOWING` | `windowing` | an `applied` remark: a `.map` list is windowed (ADR-087 amendment 1). A list that is not windowed gets the `missed` remark with the code `TESSERA_WINDOWING_INELIGIBLE` |
| `TESSERA_OPT_DEAD_HOOKS` | `dead-hooks` | an `applied` remark (or `missed` while the pass is switched off): a write-only state cell, an empty inline effect or an uncalled mutation is removed; unreachable inline handlers are dropped alongside them (issue #1559 item 4) |
| `TESSERA_HOOK_NO_EFFECT` | `dead-hooks` | the author-facing warning for the same finding, also carried as a `warning` remark: the named state cell, effect or mutation has no observable effect; the suggestion says how to read/call it or remove the hook. It is reported whether the pass is on or off |

New passes add a row here in the change that adds the pass.

### 3.4 Lazy-init codes (ADR-121, issue #1563)

`lazy` means lazy initialization, never code loading: a `lazy` component used as a route element or
a conditional branch is a commitment to build it on its first show (`mount="lazy"`, ADR-087 slice
6). When the instance cannot be built late, codegen refuses it instead of building it eagerly
without a word. Without `lazy` the ADR-087 rule is unchanged: eligible instances are late, the
rest are eager, silently.

| Code | Severity | Meaning |
|---|---|---|
| `TESSERA_LAZY_INELIGIBLE` | error | a `lazy`-marked conditional branch cannot be built on its first show; the message names the instance (`node::N`), its component when it has one, and the reason (slot children, repeated by a list, inside a list item, inside slot content of a list item, a behavior, a form role, size observation, a context or environment read, or a bare element branch), then the remedies: remove `lazy`, write `mount="eager"`, or make the instance eligible. A direct slot-content branch of a caller outside a list template is eligible (slot-host lazy branch) |

A `lazy` use outside a route element or conditional branch (a static instance, a `Suspense` child)
defers nothing today and is not reported: only a conditional branch can be built late, so only
there is the commitment broken. `mount="eager"` on the branch is the author's explicit opt-out and
is never reported. A `lazy` route element with `mount="idle"` is eligible and is also built from the
owner's idle hook; the diagnostic is unchanged.

### 3.5 Numeric codes (issue #1887)

The generated C++ follows C++ promotion and conversion, which a TypeScript author does not see, so the
compiler warns at the TSX level. All are warnings: they never stop a build and never change the generated C++.
The pass (`lowering::numeric_warnings(module)`, run by the CLI after lowering, like section 3.2) types an
operand with `ir::numeric_expr_type` (the usual arithmetic conversions on the table of `numeric_types.hpp`:
`int8_t`/`int16_t`/`uint8_t`/`uint16_t` promote to `int`, floating beats integer, mixed signedness goes to
the unsigned type when it is at least as wide). An operand whose type is not known (a string, an unresolved
reference, a call the inference does not know) never produces a warning. An explicit conversion
`int32_t(x)`, `double(x)`, `float(x)`, `toInt(x)` has exactly that type, which is how a narrowing is silenced.
The span is the nearest one the IR keeps: the handler for an action, the element for a prop or text expression.

| Code | Meaning |
|---|---|
| `TESSERA_NUM_SIGN_MIX` | an arithmetic or comparison operator with one signed and one unsigned operand whose conversion makes the signed one unsigned (`int + uint32_t`, `int < uint32_t`). A non-negative integer literal is not a mix; `int64_t` with `uint32_t` is not (it holds every value) |
| `TESSERA_NUM_NARROWING` | a value stored into a `useState` setter or a component prop of a narrower or integer type: `double` to `float`, floating to an integer, `int64_t` to `int`, `int` to `int8_t`. A literal alone is checked by its range, and a literal beside a `float` operand takes the float. Same-width sign changes are not reported |
| `TESSERA_NUM_UNSIGNED_WRAP` | `-` whose C++ type is unsigned (`uint32_t - uint32_t`, `u - 1`): below 0 it wraps. `uint8_t - uint8_t` promotes to `int` and is silent |
| `TESSERA_NUM_FLOAT_EQUALITY` | `===`/`!==` between two floating values; the suggestion is a tolerance |
| `TESSERA_NUM_FLOAT_INT_COMPARE` | `===`/`!==` between a floating value and an integer. Ordering comparisons (`<`) of a float with an int are not reported |
| `TESSERA_NUM_FLOAT_INDEX` | a floating value as the index of `list[i]`; the suggestion is `toInt` or `floor` |

## 4. Bounded text
A document never grows with the input through its messages. The guarantee is the front end's, not a
second limit applied here: `jsx::DiagnosticSink` truncates every `message`, `suggestion` and related
message at `jsx::kMaxDiagnosticTextBytes` (256 bytes) on a UTF-8 code-point boundary, and enforces
`Limits::max_diagnostics` (100) with one `TESSERA_JSX_LIMIT_DIAGNOSTICS` entry in place of the rest
([`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md) section 15). The document writer must not re-truncate:
a second cut would be a second rule, and the two would drift.

## 5. Production and ordering

One writer produces the document: `write_diagnostics_json()` in
`tools/codegen/diagnostics_json.cpp`. The native CLI (`--diagnostics-json`) and the browser module
(`tessera_diagnostics_json`) both call it, so there is no second assembly path to keep in step.

**The document contains the diagnostics the CLI reports.** That is a *prefix* of the pipeline: the
stages run parse → analyse → lower → validate, and the driver stops at the first stage that fails,
reporting that stage's first diagnostic. A run therefore normally holds exactly one entry, and an
empty array means no stage failed.

This is the CLI's existing and documented contract, not an artifact of this format: `--check` and
every script built on the CLI see the same first-error behaviour, and a diagnostics query does not
change it. It is also not a statement that the input has only one problem — the front end collects
all independent errors it can find in a file ([`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md)
section 13.3) and the validator reports every hard error in a module; the driver chooses to stop.
A complete-list query over that collected set is a separate, later slice and is tracked in
[`docs/reference/open-questions.md`](../reference/open-questions.md); it is not part of version 1.

* **Order** is report order: source order within a stage, under the pipeline's own rules.
* **Determinism.** The text is a pure function of the input and the invocation: no clock, no locale,
  no environment, no filesystem state beyond the files named. Keys are written in byte order and
  container members in report order, so two runs of the same input are byte-identical.
* **Failure.** A run that cannot write the document exits `2` (setup failure) and reports the
  failing path; it never leaves a partial document. The document is written even when the run itself
  failed with `1`, because the diagnostics are the answer the caller asked for.

## 6. Versioning

The artifact follows [`versioning-v1.md`](versioning-v1.md) section 2: `diagnosticsVersion` is `1`.

* Adding an optional field keeps the version.
* Changing a field's meaning, removing a field, or changing the default of a member bumps it, and the
  bump ships a compatibility note and a version check in the consumer.
* A consumer rejects an unknown `diagnosticsVersion` loudly instead of reinterpreting it.

## 7. Native and browser parity

P1's acceptance is that the page reports what the native compiler reports, so parity is a gate, not a
promise: `scripts/ci/wasm_diagnostics_parity.py` runs the host CLI and the Emscripten module over one
corpus and requires **byte-identical** documents. Byte identity, not "equivalent", because the
document is canonical (section 5): any difference is a real drift in which stage stops first, in a
message, or in a span.

The corpus must not be all-valid — a gate that passes when both sides report nothing proves nothing —
so each case declares a minimum diagnostic count and the gate fails a case that under-reports before
it compares bytes. The cases cover a clean file, a lexical error, a structural parse error, a
lowering rejection, a rules rejection, a span that is not on the first line, and a multi-byte UTF-8
line before the error (so the byte offset and the code-point column are both exercised).

The same agreement is proven locally without Emscripten by `codegen_diagnostics_json`
(`tests/unit/codegen_diagnostics_json_tests.cpp`), which runs the file-driven CLI driver and the
in-memory driver over the same corpus and compares their documents. That is what keeps the two
drivers in step: the Wasm module is the in-memory driver behind a C export, so the CI gate's remaining
job is to prove the export wraps it, not to discover a pipeline difference.

### 7.1 What the browser cannot report

The page has one in-memory buffer and no project, so two CLI behaviours are deliberately absent, and
both are reported the way the CLI reports the equivalent situation:

* **No id salt.** Nothing assigns `componentId`/`uiId`/`automationId`, so the validator's
  `TESSERA_IR_MISSING_ID` complaints for them are not actionable and are not reported — exactly the
  filter an unsalted CLI run applies.
* **No files.** A side-effect `import "./x.css"` has no text to compile, so lowering reports
  `TESSERA_IR_STYLESHEET_MISSING` at the import span, which is the CLI's diagnostic for a stylesheet
  that is not there. A relative or package import is an ordinary lowering diagnostic.

**The unsalted-run rule (normative).** An unsalted run defers `TESSERA_IR_MISSING_ID` for
`componentId`, `uiId` and `automationId`; the preview page runs unsalted, so it matches an unsalted
CLI run. Parity (section 7) is therefore stated against an unsalted native run, and a future slice
that gives the page a salt (P5 share links, [`reference-equantic-ui.md`](../design/reference-equantic-ui.md)
section 7.4) must pass that salt to *both* sides of the gate rather than changing what the page
reports on its own.

## 8. Command line

```text
tessera_codegen --diagnostics-json FILE [--namespace NAME] [--salt SALT] [--root DIR] FILE.tsx...
```

`--diagnostics-json` writes one document and generates no C++, so `--out` is not required; it is
mutually exclusive with `--emit-ir` and `--emit-library-cpp`. Exit codes follow the CLI's existing
contract: `0` with an empty array, `1` when the document lists at least one error-level diagnostic,
`2` for a setup failure.

`--remarks[=<pass>]` adds the remark records of section 3.3 (all passes, or one); `--dump-ir-after=<pass>` prints
the canonical IR JSON after a pass. Both take a pass name from [`compiler-config-v1.md`](compiler-config-v1.md);
an unknown name is a usage error (exit `2`).

## 9. `#line` mapping of generated C++ (issues #78, #1843)

The generated base carries `#line` directives so a C++ compiler error, a sanitizer report, a
debugger frame or a breakpoint names the TSX statement the code came from. This is the same span
the document carries, in the compiler's own syntax. **Debug builds of a generated project turn it
on by default; Release builds keep it off** so generated bytes and goldens do not move:

```text
tessera_codegen --write --line-directives=$<IF:$<CONFIG:Debug>,on,off> --out build/generated ui/App.tsx
```

The CLI default is `off`; `--line-directives` (or `=on`) enables the map, `--no-line-directives`
(or `=off`) pins it off, and the generated project's CMake custom command passes `on` for Debug
configurations and `off` for Release (issue #1843).

| Form | Meaning |
|---|---|
| `#line <tsx-line> "<tsx-file>"` | the next line is TSX line `<tsx-line>` of `<tsx-file>` |
| `#line <gen-line> "<Component>.g.hpp"` | the next line is generated line `<gen-line>` again |

- **Scoped to the generated base.** Mapping stops at the end of each mapped region and at the header
  as a whole. The developer-owned `<Component>.hpp`/`.cpp` (ADR-040) are never mapped: a directive
  that leaked across their `#include` would remap the developer's own code to TSX coordinates, which
  is worse than no mapping.
- **What is mapped.** Every IR node's creation/setup statements map to the node's `source` span
  (so a debugger breakpoint on an element line stops in generated code, issue #1843), and every
  `bind::` contract `static_assert` maps to the binding's span. A later slice may map more
  statements of a handler or effect; unmapped statements keep generated-file coordinates.
- **The file is the IR's `source.file`**, which is already project-relative with POSIX separators
  ([`ir-v1.md`](ir-v1.md) section 8). Pass `--root` so the path does not depend on where the project
  was checked out ([`developer-workflow.md`](../guides/developer-workflow.md) section 4).
- **Numbering is restored, not left drifted.** After a mapped region the generated file's own
  numbering resumes at the exact physical line: a diagnostic in unmapped generated code still points
  at its real `.g.hpp` line, and the *second* mapped error is as accurate as the first.
- **A span with no location emits nothing.** A hand-built IR without a `SourceSpan` maps no region;
  no directive is invented.
- **CLI default off, Debug-build default on.** The CLI default changes no generated byte, so the
  committed goldens (`tests/golden/codegen/`) and a `--check` run stay byte-identical. A generated
  project (and `samples/notes`) passes `on` in Debug and `off` in Release; a user invoking the CLI
  directly opts in with `--line-directives=on`.

The directives are proven by `codegen_line_map` (their text, the restored numbering, the
default-off guarantee, node-creation mapping), `codegen_line_map_compile` (a real negative compile
whose two diagnostics must name TSX lines, not lines of the generated base),
`codegen_line_directives_presets` (the generated Debug/Release custom command produces directives
in Debug and none in Release), and `debug_printers_gdb` (the gdb pretty-printer batch test).

## 10. Consumers

A consumer reads the document and must obey section 2's empty-array rule, section 3's optional span
and section 6's version check. Today:

| Consumer | Where | Reads |
|---|---|---|
| Preview page / Wasm module | [`compiler-wasm.md`](../design/compiler-wasm.md) | the document, byte-identical to the CLI's (section 7) |
| Dev-mode error overlay | `include/tessera/ui/devtools/compiler_error_overlay.hpp` | the document, rendered through the app's `OverlayHost` |

The overlay shows the last good frame behind a panel built from the document: the code, the message,
`file:line:column`, and the suggestion as a hint. A warnings-only or clean document shows nothing (a
compile that recovered must not leave a failure on screen), and a diagnostic with no span renders
without a location rather than at a guessed one. Runtime failures reach the same panel through
[`error-boundaries-v1.md`](error-boundaries-v1.md)'s `ReportSink`; a cancellation shows nothing,
because it is a control outcome and not an error.

