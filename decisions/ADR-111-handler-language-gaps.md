# ADR-111: Handler and state language gaps for real-app ports

- Status: Implemented
- Date: 2026-12-08
- Area: compiler
- Issues: #1533
- Evidence: [index_lowering.cpp](../src/compiler/lowering/src/index_lowering.cpp) and the handler/state lowering tests implement the handler language gaps.
- Related: [#1533](https://github.com/thnak/Tessera/issues/1533), [ADR-066](ADR-066-react-core-additions-for-v1.md) (the cheap acceptances, handler control flow, record spread), [ADR-050](ADR-050/README.md) (service calls), [ADR-051](ADR-051-ir-record-types-and-record-values.md) (additive IR precedent), [ADR-100](ADR-100-compiler-gaps-from-wave-c.md) (string methods), [subset spec](../docs/specs/jsx-subset-v1.md) sections 7 to 9, [IR spec](../docs/specs/ir-v1.md) section 2.1, [react-compat](../docs/specs/jsx-intrinsics-v1/react-compat.md) section 4.2, [corpus measurement](../docs/design/react-port-corpus-measurement.md)
- History: **Accepted** (items 1, 2, 3, 5 and item 4, including the keyed `map<string,V>` collection and its evaluator support, are built)

## Context

Async statements in handlers (`async` arrows, `.then` chains) are decided by [ADR-124](ADR-124-promise-style-handler-apis.md).

A port assessment of a large React admin app found five language gaps that push handler code into native C++ on
a typical CRUD page: handler statement control flow, block-body `useMemo`/`useCallback`, spread for immutable
updates, `Record`/`Set` state, and bare `number`. The goal of the issue is under 10 percent native handler code on such a
page. The app is private, so the evidence used here is the in-repo corpus (`tools/corpus`,
`tests/fixtures/corpus/react`, golden `tests/golden/corpus/react-front-end.txt`) plus ten probe components, one
per gap. Reading the code first changed the picture: three of the five items were already partly done.

| Item | State before this ADR | State after |
|---|---|---|
| 1 `if`/`else`, `const`, early `return;` | landed (ADR-066 item 2) | unchanged |
| 1 `for...of` in a handler | `TESSERA_JSX_SUBSET_STATEMENT` | accepted (`forEach` action) |
| 2 block-body `useMemo` | `TESSERA_REACT_UNSUPPORTED_API` | accepted (folded) |
| 2 block-body `useCallback` | accepted (the arrow is the handler) | unchanged |
| 3 object spread of a record | landed (ADR-066 item 3, `recordUpdate`) | unchanged |
| 3 array spread | `TESSERA_JSX_PARSE_UNEXPECTED_TOKEN` | accepted (`listConcat`) |
| 4 `Record<K, V>`, `Map` | `TESSERA_JSX_TYPE_MAP` | same |
| 4 `Set<T>` | accepted as a type name, rejected at `new Set()` | accepted (unique list, `unique`, `has`) |
| 5 bare `number` | `TESSERA_JSX_TYPE_NUMBER`, help "write `int` or `float`" | same code, help names the likely type |

## Decision

1. **Handler control flow.** `if`/`else`, `const` and `return;` stay as ADR-066 item 2 defines them, and
   `for (const x of <list source>) { ... }` is **built**. The parser keeps it as a `ForOf` statement; lowering makes
   one additive IR action `forEach` with `value` the list source (a list reference, or a `filter`/`slice` of one, the
   `is_list_source` set a `.map` loop accepts), `item` the name, and `then_actions` the body, whose statements are
   exactly those of an `if` branch (setter, `.set`, `focus`/`blur`, `callProp`, `callService`, nested
   `if`/`forEach`). The item is an action local for the body only. No `break`, `continue`, `let`, index,
   destructured item, `for...in`, `while` or three-part head: each keeps `TESSERA_JSX_SUBSET_STATEMENT` (or
   `..._MUTATION` for `let`) with a help line naming the supported form. A loop that accumulates is the follow-up
   accumulator form (below): `let acc = init; for (const x of list) { acc += ...; }` folds to `list.reduce`; any
   other accumulator shape keeps `TESSERA_JSX_SUBSET_MUTATION`. The evaluator reads the source once before the body runs; generated code is
   `for ([[maybe_unused]] const auto& x : <source>)` with the item's IR type taken from the source's declared
   `list<T>` (the same derivation list templates use, `loop_source_type`), so no C++ element type is guessed. The
   loop is bounded by the list it walks.
2. **Block-body `useMemo`.** A block of `const` locals followed by one `return <PureExpr>;` is folded (a guard clause `if (c) { return a; }`, with no
   `else`, before the final return folds to `c ? a : <rest>`; any other control flow is left rejected) by the parser
   into the single expression it computes (`const v = useMemo(() => { const a = x; return f(a); }, [x])` becomes
   `const v = f(x)`), so every later pass sees the form it already handles. Substitution runs last local first, so a
   local may read an earlier one. The fold refuses, leaving the existing `TESSERA_REACT_UNSUPPORTED_API`, when the body has
   any other statement (control flow, `let`, a repeated local), when an inner arrow parameter shadows a local (the shared
   substitution does not model shadowing), when the result holds markup, or when the result exceeds 2048 nodes or the
   nesting limit (a chain `a = b + b; b = c + c; ...` doubles per link). The dependency list is compared with the
   inferred set exactly as for the expression form (`TESSERA_REACT_MEMO_DEPS`, a warning). A block-body
   `useCallback` needed no change.
3. **Spread.** Object spread of a record is done (ADR-066). Array spread `[...a, x, ...b]` is **built**: one
   additive expression kind `listConcat` whose `parts` are lists in source order, an element being a one-element
   `array` (so a part needs no flag), and `[...a]` alone is just `a`. A spread of an array literal or outside an
   array is `TESSERA_JSX_SUBSET_SPREAD`. Generated code is `tessera::ui::concat_list(a, list_items(x), b)`
   (`list_ops.hpp`; the result's element type is the first vector part's, elements convert as C++ assignment does),
   and a list-valued `set` already assigned whole, with one fix: an array literal assigned by a handler
   (`setItems([])`) emits a braced list instead of failing. `listAppend`/`listRemove` actions were rejected: they
   mirror a helper a port would write instead of the expression it wrote, and cover neither `[x, ...a]` nor
   `[...a, ...b]`. A `listConcat` is not a loop source (`is_list_source` is unchanged), so a derived list for a
   `.map` or `for...of` is written with `filter`/`slice` of a list reference.
4. **`Set<T>` and `Record`/`Map` state.** `Set<T>`/`ReadonlySet<T>` is **built** as a unique list: the type is
   `T[]` from the parser on (every later pass sees `list<T>`), `new Set()` is the empty list, `new Set(list)` is the
   new call `unique(list)` (first of each equal member, in order; `==`, numbers by value, like `includes`), and
   `set.has(x)` is the list `includes` built earlier. Mutation is written immutably, as React state is:
   `setSel(new Set([...sel, id]))`, `setSel(new Set(sel.filter(v => v !== id)))`; `.add`/`.delete`/`.clear` are
   rejected with that form named. `.size` was not mapped at first, because a record field named `size` is common and
   the front end has no types to tell them apart; lowering has the declared types, so it is mapped there (see
   "Entries and size" below). Design question settled for the
   owner: a set is a list rather than a new IR type, because insertion order then makes iteration deterministic
   and the list loop, filter and `includes` apply unchanged; the cost is that `has`/`unique` are linear, fine for
   selection sets, and a large keyed lookup is what `map<K, V>` is for. `Record<string, V>`, `Map<string, V>` and
   `ReadonlyMap<string, V>` are **built** as the keyed collection `map<string,V>` (a later slice; see "Keyed
   collections" below). Any other key type, or a `Record`/`Map` without arguments, stays `TESSERA_JSX_TYPE_MAP`.
5. **`number` hints.** The code and the rejection stay: a port needs an explicit choice, because `int` and `float`
   differ in overflow, division and formatting (ir-v1.md section 4.1). The help text now reads the name the type is
   written for (a member of a props type or record, or the variable of a `const` such as `[total, setTotal]`):
   a whole-number word (`count`, `index`, `id`, `page`, `size`, and plurals) suggests `int`, a measure word (`price`, `width`,
   `ratio`, `opacity`, ...) suggests `float`, a measure word wins over a whole-number word (`itemWidth`), and a name with no signal keeps
   the neutral text. It is a hint, never a rewrite: the front end has no type inference and must not guess a numeric type
   silently.

## Consequences

- Block-body memos stop being a native-code reason. The expression is recomputed on each update, as any pure local is, so
  a memo that guarded real cost now costs what an inlined filter costs (listFilter streams into the loop it feeds).
- The measurement on the in-repo corpus: 52 files before (42 accepted by the front end, 33 by the pipeline); 57 after,
  with five fixtures added by this ADR (one new acceptance, four documented rejections): 43 accepted, 34 by the pipeline.
  The loop-source and evaluator follow-up adds two fixtures (derived loop sources, memo object spread): 60 files,
  48 accepted by the front end and 42 by the pipeline. The accumulating-loop and map-iteration follow-up adds two
  more (`handler-map-iteration.tsx` accepted, `object-entries.tsx` a documented pipeline rejection) and flips
  `handler-loop.tsx` to accepted: 62 files, 51 accepted by the front end and 44 by the pipeline; the 43-file
  react-port corpus stays 17/7 (26/13 with `--number-as-int`). The ten probes went from 3 to 4 accepted. These are
  small numbers; the issue's 10 percent target can only be measured on the private app (not in this repository);
  the entry-pattern follow-up adds `handler-map-entries.tsx` (63 files, 52 and 45);
  a pair-valued `Object.entries` and the `Set` key index remain unbuilt, and `number` stays an explicit hint.
- The first slice (items 2, 5) was a front-end rewrite. The second adds IR additively: action `forEach`, expression `listConcat` and the pure function `unique`; a module that writes none is byte-identical to before, so `irVersion` stays 1.
- A folded memo moves the expression into each use, so a local used three times is evaluated three times. That matches the
  expression-body form and the component-level `const`.

## Alternatives

- Fold the memo in the rules or the lowering instead of the parser. Rejected: the parser already desugars the expression form
  and the dependency comparison reads the desugared statement, so there is one path.
- Keep a memo's locals as IR locals instead of inlining. Rejected: the IR has no local id (decision 8 of the lowering design).
- Hint `int` from an integer literal initialiser. Rejected for now: the type is parsed before the initialiser, and
  `useState<number>(0)` is the case where `0` says least (a price starts at zero too).

## Keyed collections (item 4, second part)

The IR type is `map<string,V>`: insertion-ordered, string keys (the key type is in the spelling, so another key
type is a new spelling later and not a change to this one), `V` any IR type except another map. Decisions:

- **A map is a value, like a list.** State is replaced whole; there is no in-place mutation, so the change story is
  the one every state cell already has (a `set` marks the cell changed, an equal-value `set` is guarded by `==`
  where a transition asks for it). `StringMap<V>` (`include/tessera/ui/scene/string_map.hpp`) has an
  order-sensitive `==`; the same entries in another order are a different value because they iterate differently.
- **Pure calls, not a new expression kind.** `mapOf`, `mapGet`, `mapHas`, `mapSet`, `mapDelete`, `mapKeys`, `mapValues` join
  the allowlist of ir-v1-expr.md section 4.2, as `unique` did, so the JSON shape, the validator's function check and
  the generated-C++ dispatch are existing machinery. The alternative, one `ExprKind` per operation, was rejected:
  it grows the expression enum six times for operations that are calls.
- **Reads are total.** `mapGet` of an absent key is the zero value of `V`, consistent with `parseIntOr` and
  `length`: no `undefined` in the IR. A port that needs absence tests `mapHas`.
- **Source forms.** `m[k]` (key not a number literal) and `m.get(k)` read; `m.has(k)`; `Object.keys(m)`; `Object.values(m)`;
  `{ ...m, [k]: v }` (the first object computed key form, `ObjectProperty::key_expr`) and `new Map(m).set(k, v)` /
  `.delete(k)` write by copy; `{}`, `{ "a": 1 }` (in a map-typed `useState` initial) and `new Map()` are literals. The
  front end has no types, so these are recognised by shape and the map-ness is checked later: `has` shares the
  `includes` call with `Set` and codegen picks the lookup from the receiver's declared type, and `m[k]` on a state
  that is not a map is `TESSERA_CODEGEN_UNSUPPORTED`. An index that is a number literal stays the old rejection.
- **A literal base folds.** `mapSet(mapOf(...), k, v)` is one `mapOf`, so a literal never needs its type at the
  point of use; a `mapOf` is emitted as a braced initializer in a state initial or a setter argument and is
  `TESSERA_CODEGEN_UNSUPPORTED` anywhere else.
- **Versioning.** Additive: a module without a `map<...>` type or a `map*` call is byte-identical, `irVersion` stays
  `1`. The evaluator (`tessera_ir_eval`) has no map value yet, so a map call there is an unsupported function; the
  generated C++ is the supported consumer.
- **Evaluator and loop sources (issue #1533 follow-up, built).** `tessera_ir_eval` holds a `MapValue`
  (insertion-ordered entries plus the absent-key zero when known): `mapOf`/`mapGet`/`mapHas`/`mapSet`/`mapDelete`/
  `mapKeys` and a map-receiver `includes` evaluate like the generated `StringMap<V>`, an empty map literal assigned to
  a map cell keeps the cell's seeded element zero, and the preview seeds it from the declared `map<string,V>` type.
  `Object.keys(m)` (`mapKeys`), a spread (`listConcat` whose first part is an allowed source) and `new Set(list)`
  (`unique`) are list loop sources for both handler `for...of` and render `.map` (issue #1533: `loop_source_type`
  derives `list<string>` for `mapKeys` and recurses the first part for `listConcat`/`unique`).
- **Built in the issue #1533 follow-up:** `Object.values(m)` as `mapValues(m)` (the values in insertion
  order, evaluator and generated `StringMap::values()`), a direct `for...of` or render `.map` over a map-typed
  reference (walks keys, lowered to `mapKeys(m)` for the IR), and `Object.entries` has an explicit
  `TESSERA_IR_UNSUPPORTED` naming `Object.keys(m)` and `m[k]`.
- **Not built:** a pair type (so `Object.entries` as a value), numeric or enum key types, maps of maps, and
  sharing the key index with `Set`.

### Entries and size

- `for (const [k, v] of Object.entries(m))` and `Object.entries(m).map(([k, v], i) => ...)` are a compiled-tier
  parser rewrite to `Object.keys(m)`, so there is no new IR and no pair type. The loop body opens with
  `const v = m[k]` (a handler local is inlined at each use); a `.map` callback, which has no statement to hold
  one, has its reads of `v` replaced by `m[k]`, and an inner binding that reuses `k` or `v` is rejected. `m` must
  be a plain reference because it is read once per use, and a handler that writes `m` inside the loop sees what
  `m[k]` sees, not a snapshot. The source analysis keeps the `.map` pattern as written
  (`FrontEndOptions::keep_entry_patterns`), so rename and go-to-definition see `k` and `v`. The key is
  required (`[, v]` is `Object.values`), and the accumulating form takes no pattern for the same reason. The
  interpreted tier keeps its `objectEntries`.
- `x.size` lowers to `length(x)` (`length(mapKeys(x))` for a map) when `x` is a reference whose declared type is
  `map<string,V>` or a list, which includes every `Set`. Any other receiver keeps `size` as a field name.

## Follow-up note (2026-12-14, issue #1533 slice D)

Item 2's fold is extended, without changing its decision text above: an `if` guard (braced or a bare
`return a;`, several in a row) folds to a conditional over the rest of the body, and an `if`/`else` whose
branches each end in `return <PureExpr>;` (an `else if` chain recurses) folds to one conditional. Locals
declared before the `if` are visible in both branches; a branch local is scoped to its branch. Everything the
item already refused stays refused by the same code — loops included: loop-carried accumulation stays refused
in a memo (the accumulating handler form of section 9.2 is a handler desugar, not a memo fold). The normative
statement is the subset spec section 7 Memo row and react-compat section 4.2; the suites are `lowering_block_memo`,
`ir_eval_block_memo`, `block_memo_parity` and `scene_block_memo`.

## Follow-up note (2026-12-23, issue #1533)

The decisions above are unchanged; more spellings reach the same IR, so `irVersion` stays 1. They are front-end
rewrites plus one type-directed lowering step, and the runtime stays the SDK's list and `StringMap` code:

- A handler `switch` with literal cases is the `if`/`else` chain (`parser_switch.cpp`); fall-through is rejected.
- A statement `xs.forEach((x) => ...)` is `for (const x of xs.values())`; a bare `return;` is `continue;`.
- `const { a, b: c } = row` and `for (const { a } of rows)` bind one `const` per field.
- `m.keys()`, `m.values()`, `set.values()` and `Array.from(listOrSet)` are the existing map calls or the list
  itself (`iteration_lowering.cpp`); `for (const [k, v] of m)`, `m.entries()` and `.filter` over entries are the
  key walk of "Entries and size".
- A block `useMemo` may use the accumulating loop: its `reduce` parameter is named like the local it
  initializes, which shadows nothing.

Two generator defects these forms depend on are fixed with them: a handler loop over a list of records could not
read `row.field` (the item was not a local of the generated body), and `useState(new Set(["a", "a"]))` kept the
repeat.

`while`, `do` and `for (;;)` stay rejected: their bound is not a list's length.

## Follow-up (status)

1. Map iteration: `Object.values(m)` (`mapValues`) and a direct loop over a map reference (keys, `mapKeys`) are
   built (above), as are the destructured `Object.entries` forms and `.size`. Still open: `Object.entries` as a
   value (no pair type; named rejection) and `Set` sharing the key index (`StringMap` has no index to share; its
   lookups are linear, so an index is a runtime type change of its own).
2. Accumulating loops: `.reduce((acc, item) => <value>, init)` is built as the value expression (`listReduce`,
   issue #1533), and the constrained handler form `let acc = init; for (const x of item) { acc = ... / acc += ... }`
   (optionally under pure `if`/`else`) lowers in the parser to that `reduce` call, so `let` stays
   `TESSERA_JSX_SUBSET_MUTATION` only outside that form (setter calls in the body, `break`/`continue`, multiple
   updates, another target, a shadowing item). A classic `for (;;)` head stays rejected.
3. `number`: the diagnostic stays an explicit choice (decision 5); a project-level default (`int`/`float`) was
   considered and left out because it would make one spelling mean two things across modules.
4. Measure the private app with `tessera_corpus_measure` once its sources can be run through it locally. The
   in-repo corpora are measured in `docs/design/react-port-corpus-measurement.md` (62-file golden corpus 51/44
   after the accumulating/map-iteration follow-up; 43-file react-port corpus unchanged 17/7, or 26/13 with
   `--number-as-int`); the private app is not in the repository, so its <10% native-handler share is still
   unmeasured.

## Tests

`lowering_handler_lang` (loop, spread, Set lowering and the rejections), `ir_handler_lang` (validation, JSON, evaluator),
`jsx_language_gap` (parser forms), `lowering_block_memo` (guard-clause memo) and `codegen_handler_lang_runtime`, which
compiles a TSX component through the real front end, builds the generated C++ and clicks it. The keyed collections add
`ir_eval_map` (the evaluator's map value, copy writes, map values and loop sources), `lowering_map` (types, calls,
literal folding, loop roots, direct map iteration, `Object.values` and the `Object.entries` rejection),
`lowering_control` (map render loop sources), the entry forms and `.size` in `lowering_map`, and `codegen_map_state_runtime` (the same real-front-end round trip
over `Record<string, int>` and `Map<string, string>` state, including `Object.values` and a direct map loop).
The accumulating loop adds parser cases in `jsx_language_gap`, lowering in `lowering_handler_lang` and a generated
C++ click in `codegen_handler_lang_runtime`. The 2026-12-23 forms are in `lowering_iteration` and
`codegen_iteration_runtime`.
