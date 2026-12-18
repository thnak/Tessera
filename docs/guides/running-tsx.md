# Running TSX in process (`tessera_tsx`)

`tessera_tsx` is the design-time counterpart of generated C++: it parses, analyzes and
lowers TSX with the same front end as `tessera_codegen`, evaluates the IR in process
(hooks, expressions, handlers) and drives the resulting scene through the real
`PreviewSession` (layout, style, text, input). No C++ is generated or compiled, so an
edit-to-feedback loop needs no native build. It is a development and test tool — the
production runtime has no TSX interpreter and never will (ADR-040 stays one path:
generated base plus your developer class).

## Basic runs

```text
tessera_tsx FILE.tsx                       build once, print nodes and state cells
tessera_tsx --project DIR                  run a project folder (app.entry of tessera.json)
tessera_tsx FILE.tsx --script steps.txt    apply scripted input steps, then report
tessera_tsx FILE.tsx --json                one machine-readable document on stdout
tessera_tsx FILE.tsx --profile             per-stage wall times (microseconds, single run)
```

Exit codes: `0` ran; `1` diagnostics or no scene; `2` usage/setup. A handler the
session cannot run is reported by name in the step's `unrun` list (with `unrunReason`
when the slot itself said why) and does **not** by itself make the exit code 1.

## Scripts

One step per line; blank lines and `#` comments are ignored.

```text
click <automationId>        press and release the node with that id (ids are in the
                            build-only JSON/text listing; they are stable for a source)
click "<label>"             press the first rendered node whose text or aria-label matches
call <handlerOrBindId> [args...]   run one handler body directly (parity `call` step)
type <automationId> "text"  replace the focused field's text (commit + TextChange)
key <Enter|Escape|Tab|...>  dispatch a key to the focused field
advance <ms>                advance the session clock: resumes `useAsyncEffect` runs
                            whose `await sleep` elapsed (see Async effects)
settle                      run the settle loop without new input
snapshot                    record a scene snapshot step (nodes in the JSON report)
state                       record the current state cells as a step result
```

`call` arguments are ints, floats, `true`/`false` or double-quoted strings. Payload
parameters a caller did not supply (a record parameter with no argument) are reported
`unrun`, never bound with a fabricated record — the same rule the scene path applies.

## Async effects

A `useAsyncEffect` body runs as a task split at its `await` actions (ADR-104): an
awaited service call goes through the host-installed request function (in the CLI:
none is installed, so it fails its run by name inside the effect's `try`), and
`await sleep(ms)` suspends until an `advance` step moves the session clock past the
delay. A changed dependency cancels the run in flight, so it never reaches its next
setter; `max_effect_runs` bounds restarts. This is the GenUi spike's runner
(`tools/poc/genui_spike/genui_effects.cpp`) in the preview session, so the studio
and the CLI show the same behavior.

## Effect timers

A sync `useEffect` body runs whole in the preview — at build, and again on a
dependency change, after the previous run's cleanup (React order) — so its
`setTimeout` / `setInterval` / `useNow` arm real timers on the session's own
deterministic clock (the same `TimerHost` native builds use; the preview always
provides one, so the native "component needs a `TimerHost`" refusal never
happens here). An `advance` step moves that clock and fires what is due —
async runs resume first, then timers, one rebuild after both — so a script
drives `advance 100` and sees the timeout's state change, exactly as a native
app would after 100 ms. Cleanup, a dependency change and unmount disarm the
effect's timers, and clearing a fired handle is a no-op, as in native code.

## JSON output

Schema `tsxVersion: 1`: `module`, `component`, `built`, `sceneNodes`, `nodes`
(kind, uiId, text, name), `diagnostics`, `steps` (per-step `ran`/`unrun` handler ids,
the step's state cells), final `state` cells, and `profile` when requested. State
cells carry a typed value (`{"kind": "int", "value": "2"}`; kind one of
`null/bool/int/float/string/list/record`). Output is deterministic: no timestamps, no
random ids, no host-machine fields, so two runs of the same source and script produce
byte-identical documents.

## Profiling

`--profile` measures the real stages of the real pipeline — nothing is re-implemented
for the measurement:

- `frontend`: parse, analyze, lower and identity assignment over the whole project;
- `session`: stylesheet preparation, session construction (scope seeding, scene walk,
  handler binding) and the first layout/settle — the session builds and lays out in one
  construction, so these are measured together rather than split falsely;
- `steps`: executing the script steps, one dispatch each (zero without a script);
- `total`: wall time for the whole run, glue included, so it is at least the sum.

Numbers are a single run in wall microseconds; they are for comparing shapes and
spotting regressions, not for pinning.

## Budget and sandbox

For sources you did not write (generated UI, third-party samples), the evaluator
budget contract (ADR-140 section 5) is on by default:

- `--budget <maxValueBytes>,<maxSteps>[,<maxDepth>]` overrides the evaluator budget
  contract; the defaults are 65536 bytes, 10000 steps and depth 128. A handler whose
  store would exceed the value cap, whose run exceeds the step cap, or whose expression
  nests deeper than the depth cap is refused as a whole — reported `unrun`, with **no
  partial write** left behind. The step counter resets per dispatch. `0` in a field
  disables that cap (the fixed evaluator depth safety cap still applies); a field not
  written keeps the contract default.
- `--sandbox` adds policy limits before any evaluation: sources over 64 KiB are refused
  before parsing (`GENUI_LIMIT_SOURCE_BYTES`) and scenes over 2048 nodes after the
  build (`GENUI_LIMIT_NODES`). Diagnostics the front end itself raises keep their own
  codes.

## Limits (by design, not by accident)

- `bind::` native handlers run only when the session has a preview body for them; an
  empty-body binding reports as ran with no effect, and a body the evaluator cannot
  run reports `unrun` by name. The runner never executes your developer C++.
- Services are reachable only through sinks the host installs (the GenUi broker shape);
  a bare `callService` with no sink is skipped, exactly as in the preview.
- Clocks are manual: timers and `advance` move only when a script says so. No
  filesystem, network or wall clock is visible to TSX.
- `tessera_tsx` is not a production runner and has no REPL; for interactive design
  work use the studio preview, which shares this evaluation path.
