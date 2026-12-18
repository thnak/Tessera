# ADR-128: Pure project helper modules by compile-time inlining

- Status: Proposed
- Date: 2026-12-10
- Area: compiler
- Issues: none
- Evidence: Proposed; the purity/helper-module rules await a spike (the evidence and open questions are in the ADR, with the port-helper guide at [tsx-port-helpers.md](../docs/guides/tsx-port-helpers.md)).
- Related: [ADR-058](ADR-058-react-vite-port-compatibility-tiers.md) (port classes; section 4
  asks for this ADR), [ADR-065](ADR-065-custom-hooks-by-compile-time-inlining.md) (the expansion
  pass reused here), [ADR-066](ADR-066-react-core-additions-for-v1.md) (the measured helper
  gap), [ADR-024](ADR-024-native-first-boundaries.md) (no JS runtime; no function values),
  [ADR-040](ADR-040-generated-base-and-developer-class.md) (developer C++ class, the escape
  hatch), [ADR-036](ADR-036-own-jsx-frontend-and-react-like-model.md) (own front end, one IR),
  [ADR-051](ADR-051-ir-record-types-and-record-values.md) (record types in a helper signature),
  [`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md) sections 4, 5, 6, 8, 9,
  [`ir-v1-expr.md`](../docs/specs/ir-v1-expr.md) sections 4.2, 4.3 and 11,
  [`custom-hooks-v1.md`](../docs/specs/custom-hooks-v1.md)
- Terms: a **helper** is a module-scope lowercase `function` or lowercase `const` arrow that the
  project writes and this ADR makes callable; a **helper module** is a file that declares one or
  more; **inlining** is replacing a call by the helper's normalized body with the arguments
  substituted; a **call site** is one call of a helper in a pure expression.
- History: **Proposed**. The direction is the owner's (a React + Vite port should not have to hand-inline its own `utils/format.ts`); the form, the purity rules, the diagnostics and the limits below are the proposal to review. This is the "own ADR" that [ADR-058](ADR-058-react-vite-port-compatibility-tiers.md) section 4 requires, and it refines item 5 of that ADR's order of work.

## Context

Tessera compiles a TSX subset to IR and then to C++ with no JS runtime
([ADR-024](ADR-024-native-first-boundaries.md); [`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md)
section 1). A React + Vite project ported to it (ADR-058) carries module-scope **helper
functions** and utility modules — `utils/format.ts` with `function formatPrice(...)`,
`formatDate`, `pluralize`, `initials` — used inside render expressions and handler arguments.
Today three separate rules stop them from working:

1. **A lowercase `function` at module scope is parsed as a helper, not a component, and its body
   is skipped rather than lowered.** The parser classifies the declaration as `ItemKind::Helper`
   when the name starts lowercase (`src/compiler/analyzer/src/parser_component.cpp:61-68`), with
   the comment that "a helper is not lowered ... but it must not stop the component beside it from
   being compiled" (`parser_component.cpp:51-56`). The coverage table says the same: a
   module-scope helper is "accepted ... whose body is skipped rather than lowered"
   (`docs/reference/react-core-coverage.md:85`).
2. **Calling a helper in a pure expression is `TESSERA_JSX_SUBSET_CALL`.** A pure expression may
   only call functions on the allowlist imported from `"tessera"`
   ([`ir-v1-expr.md`](../docs/specs/ir-v1-expr.md) section 4.2; [`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md)
   section 8.2).
3. **Cross-file helper modules are not compiled at all.** A project file is compiled as a module
   of components, types and constants; nothing lowers a function declared in `utils/format.ts`.

ADR-058 section 4 states the boundary explicitly: "Pure helper functions the project writes
(`utils/format.ts`) may be compiled by the same front end when they fit the expression subset; that
needs its own ADR and is not decided here" (lines 119-124). Section 5 lists "project helper modules"
as item 5 of the order of work, after server-state and motion shims (line 133). Issue
[#552](https://github.com/thnak/Tessera/issues/552) tracks the question and is marked not planned
until it is answered. This ADR answers it.

The gap is measured, not hypothetical. ADR-066's second corpus (issue #660) found the
lowercase-helper parser false positive to be the largest single rejection cause; on the
repository's own React sources **13 files** declare such a helper and 16 files were rejected for
the component-name code ([ADR-066](ADR-066-react-core-additions-for-v1.md), "Second spike corpus"
and the step-1 note). Only the parser acceptance was fixed (a lowercase declaration no longer stops
its neighbours compiling); **execution was not**, so a ported `formatPrice(...)` still fails at the
call. The hook expansion pass already proves the lowering route: it is a parse-tree rewrite that
expands a call into the callee's body, and it already handles a body that is only a `return`
(`src/compiler/analyzer/src/hook_expansion.cpp:170-172`).

## Decision

### 1. Accept two helper declaration forms, typed with the V1 grammar

A module-scope declaration is a **pure project helper** when it is one of:

```tsx
// a lowercase function declaration
export function formatPrice(cents: int, currency: string): string { ... }

// a lowercase const bound to an arrow
export const pluralize = (count: int, noun: string): string => { ... };
```

- The name starts lowercase. An uppercase name is still a component (a `function`) or an ordinary
  constant (a `const`), exactly as today
  ([`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md) section 4: "a lowercase `const` arrow is an
  ordinary constant"; components are declared with an uppercase name).
- Parameters and the return type are required and use the V1 type grammar: `int`, `float`,
  `string`, `bool`, records (ADR-051), string-literal unions, `T | null`
  ([`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md) section 5). `number` stays rejected
  (`TESSERA_JSX_TYPE_NUMBER`); the helper's parameter types are declared, not inferred.
- The arrow form is new grammar: today a lowercase `const` initializer is a `ConstDecl` whose
  initializer must be a pure expression, and a function expression is not one
  ([`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md) section 4, `ConstDecl = ... PureExpr`, and
  section 8.2 "rejected: ... function expressions"). The parser gains one alternative for a
  lowercase `const` bound to an arrow, and nothing else changes.

### 2. A helper body is pure and total

"The body fits the expression subset" (ADR-058 section 4) is made concrete. A helper body is:

- a sequence of `const` local declarations, optional `if`/`else` statements, and exactly one
  `return` as the last statement — the same shape a custom hook body has
  ([`custom-hooks-v1.md`](../docs/specs/custom-hooks-v1.md) section 2), minus hooks;
- every expression is a **pure expression** of section 8: literals, parameters, locals, the
  allowlisted pure functions of [`ir-v1-expr.md`](../docs/specs/ir-v1-expr.md) section 4.2, other
  pure helpers, and the operators and conditionals of the subset;
- **total**: it never throws and always terminates. With no recursion (decision 4) and only the
  V1 operators — whose division, modulo, overflow and formatting rules are already defined and
  total ([`ir-v1-expr.md`](../docs/specs/ir-v1-expr.md) section 4.1) — this is a static property,
  not a promise.

A helper **may not**:

- call a hook, use a ref, start an effect or read a service (that is the custom-hook form,
  ADR-065);
- mutate anything, or take a parameter it writes;
- read props, state, environment values or a mutable module binding (a helper is closed over
  nothing: its only names are its parameters, its locals and pure functions); whether a
  compile-time top-level constant may be read is an open question (section 7);
- allocate a closure, return a function value, or take a function-typed parameter (decision 3).

An impure or non-inlinable body is **not silently accepted**: it stays on the existing typed escape
hatch, the developer C++ class reached through `// Note: bind::<id>`
([ADR-040](ADR-040-generated-base-and-developer-class.md); [`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md)
section 9.3), and the diagnostic names that hatch.

### 3. No function values in V1

A parameter is a value: `int`, `float`, `string`, `bool`, a record, a string-literal union or
`T | null`. A function-typed parameter (`(x: int) => int`) is `TESSERA_REACT_HELPER_FORM` in V1.
The IR has no general function value, and the subset allows function values only as handlers
([`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md) section 8.2: "no closures, no function values
except those in section 9"). A higher-order helper would need a second function-value model next to
handlers; the port's common helpers (`format`, `pluralize`, `initials`) do not need one. This can be
revisited if a corpus shows it matters.

### 4. Reject recursion; cap expansion size and depth

- **Recursion is rejected in V1**, directly or through a cycle of helpers
  (`TESSERA_REACT_HELPER_RECURSION`, the helper analogue of `TESSERA_REACT_HOOK_CYCLE`). A
  recursive pure function cannot be expanded to a finite expression, and the alternative (a real
  recursive function in the generated C++) is the shared-function design rejected in section 6.
- **Expansion is bounded** by the existing hook limits' shape: a depth cap (a helper calling a
  helper calling ...) and an added-node/statement cap, both diagnostics
  (`TESSERA_REACT_HELPER_SIZE`). The numbers are provisional and need a measurement (section 5),
  like the hook limits ([`custom-hooks-v1.md`](../docs/specs/custom-hooks-v1.md) section 7).

### 5. Lower by inline expansion at each call site

A call to a pure helper is replaced by the helper's body, at the expression, with arguments
substituted — no IR `call`, no generated function, no function value. The mechanism reuses the
custom-hook expansion pass ([ADR-065](ADR-065-custom-hooks-by-compile-time-inlining.md);
`src/compiler/analyzer/src/hook_expansion{,_clone,_substitute}.cpp`):

- The pass already **resolves a callee** (same file, import, package), **clones** the body,
  **substitutes** parameters, **renames** introduced names to a call-site-unique prefix and tracks
  the **call site** for related-span diagnostics ([`custom-hooks-v1.md`](../docs/specs/custom-hooks-v1.md)
  section 4). Those are the pieces a helper expansion needs.
- The one new piece is **normalization to a single expression**, because a helper call sits inside
  a pure expression where a hook call sits as a statement. A helper body is rewritten once, before
  substitution: each `const` is substituted at its uses, and an `if`/`else` chain ending in
  `return` becomes a nested `conditional`. This is the same fold ADR-111 item 2 applies to a
  block-body `useMemo` ("a block body of `const` locals and one `return` is folded into that one
  expression", [`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md) section 7, Memo).
- Parameter substitution may duplicate an argument expression (a pure expression has no side
  effects, so this is semantically safe, only costly) and inlining may duplicate a helper body at
  each call; the size cap of decision 4 bounds both.
- After expansion the ordinary rules, lowering and code generation see an expression the author
  could have written by hand. The IR is unchanged: `irVersion` stays `1`, and an allowlisted
  `call` still names only a `"tessera"` function ([`ir-v1-expr.md`](../docs/specs/ir-v1-expr.md)
  section 4.2). Determinism is preserved because the expansion is a pure function of the source
  and the helper's body ([`ir-v1-expr.md`](../docs/specs/ir-v1-expr.md) section 11).

### 6. Cross-file and package resolution follow the component import rules

A helper is found in the same file, in another project file imported by a relative path, or in a
package resolved through a `tessera.json` root — the component import rules
([`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md) section 4; ADR-065 decision 6). The component
import path is implemented; **custom-hook import-following is not** (ADR-065, "What this does not
settle": `collect_hook_declarations` reads the module it is given, so a hook declared in another file
is not found). A helper that reuses the hook expansion pass must therefore resolve its declaration
through the component path and hand the expanded body to the pass, rather than assume the hook path
follows imports. Import cycles stay `TESSERA_JSX_SUBSET_IMPORT_CYCLE`. The helper module is compiled
by the same analyzer, rules and lowering pipeline as any component, so there is one front end and one
IR, not a second path.

### 7. Diagnostics

New codes, all registered with fixtures in `diagnostic_registry.hpp` and
`tests/golden/jsx/diagnostics-registry.txt` (the registry rule of
[`custom-hooks-v1.md`](../docs/specs/custom-hooks-v1.md) section 9):

| Code | When | Interaction |
|---|---|---|
| `TESSERA_REACT_HELPER_FORM` | A declaration does not have the form of decision 1: missing or non-V1 parameter/return type, a bare `number`, destructuring/rest parameters, a function-typed parameter, an arrow with a JSX body | Distinct from `TESSERA_REACT_HOOK_FORM`: a helper is not a hook |
| `TESSERA_REACT_HELPER_IMPURE` | The body contains a hook call, a ref, an effect, a service read, a mutation, a write to a parameter, a read of props/state/environment/mutable module state, or a nested function value | Names the `// Note: bind::<id>` developer-class hatch |
| `TESSERA_REACT_HELPER_CALL` | A call to a resolved helper with the wrong argument count or type; a call from a position that cannot inline; a call to a name that is neither an allowlisted function nor a pure helper | The generic `TESSERA_JSX_SUBSET_CALL` remains for an ordinary pure expression outside a compiled helper module |
| `TESSERA_REACT_HELPER_RECURSION` | Direct or mutual recursion through helpers | The analogue of `TESSERA_REACT_HOOK_CYCLE` |
| `TESSERA_REACT_HELPER_SIZE` | Expansion exceeds the depth or added-node cap | The analogue of `TESSERA_REACT_HOOK_SIZE` (warning below the hard cap, like the hook's 200/400) |

A helper that is used by nothing is still parsed and checked once on its own, so a form error is
reported without a call site (the hook rule). Spans of expanded expressions keep the helper's own
position, with the call site as the related span (`RelatedSpan`, ADR-065 decision 7). A pure-helper
body must not degrade silently: every form this ADR does not accept is one of the codes above, and
none of them falls back to the "skipped body" behaviour of `parser_component.cpp:51-56`.

## Consequences

### Positive

- A ported `utils/format.ts` works: its pure helpers compile and are callable in render expressions
  and handler arguments, which is the largest remaining helper-shaped gap from ADR-058 section 4.
- No new IR: `irVersion` stays `1`, the evaluator and codegen are unchanged, and the purity,
  determinism and "no JS runtime" properties of ADR-024/ADR-036 are preserved.
- The lowered form is exactly what an author could write by hand, so the differential test
  (hand-expanded vs helper call) is the correctness statement, as it is for custom hooks.
- It closes ADR-058 section 5 item 5 and gives ADR-066's measured helper gap an execution path.

### Negative / risks

- Code size: each call site duplicates the helper body, and argument substitution can duplicate
  argument expressions. The size cap bounds it, but a hot helper used many times still grows the
  generated component; this is the same cost custom hooks already accepted
  ([ADR-065](ADR-065-custom-hooks-by-compile-time-inlining.md), Negative/risks).
- A helper's body is its contract. A call that previously "compiled but did nothing" (the skipped
  body) is now checked; a helper that reads module state or stores something in a module binding
  will be rejected rather than making the port fail later at the call.
- `if`/`else` + `return` folding means the generated expression can be larger than the source; the
  normalization and the size cap need their own tests.
- The "no function values" restriction rejects higher-order helpers a real project may have; the
  diagnostic must name the developer-class hatch.

## Alternatives considered

- **A shared C++ function per helper, called through a new IR `call` kind.** Rejected for V1.
  It avoids per-call-site duplication, but a new IR kind must be carried by the evaluator (Wasm
  designer), the validator and codegen in lockstep (ADR-036 item 4), and the IR would need a
  second body representation: the IR `call` of [`ir-v1-expr.md`](../docs/specs/ir-v1-expr.md)
  section 4.2 names a closed allowlist, not a project function, so a project function needs a
  project-wide name table, a purity contract the validator can check, a stable symbol scheme and
  cross-module linking of generated translation units. That is a new artifact and a second
  function model next to handlers, for a feature the parse-tree expansion already delivers with no
  IR change and no linking. If measured code size ever makes duplication a problem, this is the
  design to revisit (a measured trigger, like ADR-057's).
- **Keep rejecting helpers and require a hand edit to inline each call.** Rejected: it is the main
  remaining port friction for ordinary utility modules, and ADR-058's goal is a small, mostly
  type-level edit.
- **Compile helpers as components with a generated class.** Rejected: a helper is a pure value, not
  a lifecycle; a class adds an IR handle, a mount path and state the helper does not have, and
  custom hooks already rejected the same shape for the same reason
  ([ADR-065](ADR-065-custom-hooks-by-compile-time-inlining.md), alternatives).
- **Accept any JavaScript-looking helper, including mutation and closures.** Rejected: there is no
  JS runtime (ADR-024), and a non-pure body cannot lower to a deterministic expression; it stays on
  the typed developer-class hatch (ADR-040).
- **Allow function-typed parameters in V1.** Deferred: it needs a function-value model the IR does
  not have (decision 3); the common helpers do not need it.

## Evidence required before Accepted

This ADR stays Proposed until a spike exists, as ADR-065 and ADR-066 did:

- **A corpus fixture set** of real helper modules (`format`, `pluralize`, `initials`, a record
  formatter, a helper calling a helper) compiled both as a helper call and as the hand-inlined
  expression, asserting the same IR after id mapping (the ADR-065 differential test).
- **A measurement of the size cap**: generated component size and added nodes for a helper used
  many times, to set the depth/node numbers rather than guessing.
- **Diagnostic fixtures** for each code of decision 7, including the "form does not fit" cases that
  must not silently stay on the skipped-body path.
- **A check that the port corpus moves**: the ADR-066 helper-using fixtures that currently stop at
  `TESSERA_JSX_SUBSET_CALL` or `TESSERA_IR_UNRESOLVED` compile once the module is a helper module.

The implementing issues wait for Acceptance; the ADR-058 section 5 item 5 work is reordered to the
helper module once this is Accepted.

## Open questions

- **Compile-time top-level constants.** May a helper read a top-level `const` (a
  compile-time-evaluated literal or record, [`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md)
  section 4), or does V1 keep helpers closed over nothing? Allowing it is pure and convenient; the
  purity proof would then include "the constant is compile-time". Left open.
- **The size and depth numbers.** Provisional until the measurement above.
- **Function-typed parameters.** Deferred (decision 3); reopen only if a measured corpus needs
  them.
- **Helpers in a handler body that is not a pure expression.** A helper call inside a setter
  argument is already a pure expression and should lower; a helper used where the handler grammar
  allows only setters and service calls is out of scope and should stay `TESSERA_REACT_HELPER_CALL`.
  The boundary needs one test.
- **Where the helper typing lives.** Whether the editor typings generator emits a declaration for
  each exported helper, as it does for exported custom hooks
  ([`custom-hooks-v1.md`](../docs/specs/custom-hooks-v1.md) section 8).

## Follow-up

- Update [`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md) sections 4 and 8 and
  [`ir-v1-expr.md`](../docs/specs/ir-v1-expr.md) section 4.2 when this is Accepted, and add a
  `docs/specs/pure-helpers-v1.md` if the rules outgrow the subset spec.
- Write the helper rules into ADR-058 section 4 and move section 5 item 5 to "in progress" when
  the spike starts; record the answer to issue [#552](https://github.com/thnak/Tessera/issues/552).
- Register the five diagnostics with fixtures; extend the expansion pass with the
  expression-normalization step and its differential tests.
- Re-measure the port corpus (ADR-066's `scripts/corpus_react_port.py`) after the slice lands.
