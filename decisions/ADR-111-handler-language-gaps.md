# ADR-111: Handler and state language gaps for real-app ports

- Status: **Accepted** (items 2 and 5 landed with this ADR; item 1 is partly landed by ADR-066 item 2 and its loop is specified here, not built; items 3 and 4 are specified here, not built)
- Date: 2026-12-08
- Related: [#1533](https://github.com/thnak/Tessera/issues/1533), [ADR-066](ADR-066-react-core-additions-for-v1.md) (the cheap acceptances, handler control flow, record spread), [ADR-050](ADR-050/README.md) (service calls), [ADR-051](ADR-051-ir-record-types-and-record-values.md) (additive IR precedent), [ADR-100](ADR-100-compiler-gaps-from-wave-c.md) (string methods), [subset spec](../docs/specs/jsx-subset-v1.md) sections 7 to 9, [IR spec](../docs/specs/ir-v1.md) section 2.1, [react-compat](../docs/specs/jsx-intrinsics-v1/react-compat.md) section 4.2, [corpus measurement](../docs/design/react-port-corpus-measurement.md)

## Context

A port assessment of a large React admin app found five language gaps that push handler code into native C++ on
a typical CRUD page: handler statement control flow, block-body `useMemo`/`useCallback`, spread for immutable
updates, `Record`/`Set` state, and bare `number`. The goal of the issue is under 10 percent native handler code on such a
page. The app is private, so the evidence used here is the in-repo corpus (`tools/corpus`,
`tests/fixtures/corpus/react`, golden `tests/golden/corpus/react-front-end.txt`) plus ten probe components, one
per gap. Reading the code first changed the picture: three of the five items were already partly done.

| Item | State before this ADR | State after |
|---|---|---|
| 1 `if`/`else`, `const`, early `return;` | landed (ADR-066 item 2) | unchanged |
| 1 `for...of` in a handler | `TESSERA_JSX_SUBSET_STATEMENT` | same code, help names this ADR; design below |
| 2 block-body `useMemo` | `TESSERA_REACT_UNSUPPORTED_API` | accepted (folded) |
| 2 block-body `useCallback` | accepted (the arrow is the handler) | unchanged |
| 3 object spread of a record | landed (ADR-066 item 3, `recordUpdate`) | unchanged |
| 3 array spread | `TESSERA_JSX_PARSE_UNEXPECTED_TOKEN` | `TESSERA_JSX_SUBSET_SPREAD` with help; design below |
| 4 `Record<K, V>`, `Map` | `TESSERA_JSX_TYPE_MAP` | same |
| 4 `Set<T>` | accepted as a type name, rejected at `new Set()` (`TESSERA_JSX_SUBSET_CLASS`) | `TESSERA_JSX_TYPE_MAP` at the type |
| 5 bare `number` | `TESSERA_JSX_TYPE_NUMBER`, help "write `int` or `float`" | same code, help names the likely type |

## Decision

1. **Handler control flow.** `if`/`else`, `const` and `return;` stay as ADR-066 item 2 defines them. The remaining
   form is `for (const x of <list source>) { ... }`, and it is **specified here but not built**. It lowers to one
   additive IR action `forEach` with `value` the list source (a list reference, or a `filter`/`slice` of one, the same
   set a `.map` loop accepts), `item` the name, and `then` the body, whose statements are exactly those of an
   `if` branch (setter, `.set`, `focus`/`blur`, `callProp`, `callService`, nested `if`/`forEach`). The item is an action local
   like a handler parameter. No `break`, `continue`, `let`, index or `while`: a loop that accumulates needs a
   reduction expression, which is a separate decision (`let` stays `TESSERA_JSX_SUBSET_MUTATION`). The loop is bounded
   by the list it walks, so it adds no new unbounded construct. It is not built because generated code needs the
   list's C++ element type for the item local (the list-item builders derive it in `emit_dynamic_plan.cpp`; an
   action body has no such plan), and emitting a guessed type would compile for strings and fail for `int` items.
2. **Block-body `useMemo`.** A block of `const` locals followed by one `return <PureExpr>;` is folded by the parser
   into the single expression it computes (`const v = useMemo(() => { const a = x; return f(a); }, [x])` becomes
   `const v = f(x)`), so every later pass sees the form it already handles. Substitution runs last local first, so a
   local may read an earlier one. The fold refuses, leaving the existing `TESSERA_REACT_UNSUPPORTED_API`, when the body has
   any other statement (control flow, `let`, a repeated local), when an inner arrow parameter shadows a local (the shared
   substitution does not model shadowing), when the result holds markup, or when the result exceeds 2048 nodes or the
   nesting limit (a chain `a = b + b; b = c + c; ...` doubles per link). The dependency list is compared with the
   inferred set exactly as for the expression form (`TESSERA_REACT_MEMO_DEPS`, a warning). A block-body
   `useCallback` needed no change.
3. **Spread.** Object spread of a record is done. Array spread `[...a, x]` is specified, not built: it needs a
   list-valued `set` action in generated code (a list state is written whole) plus one additive expression kind
   `listConcat` whose operands are list sources and single elements in source order (`[...a, x, ...b]`). The
   alternatives, `listAppend`/`listRemove` actions, were rejected because they mirror the helper a port would write
   instead of the expression it wrote, and they do not cover `[x, ...a]` or `[...a, ...b]`. Until then the form is
   `TESSERA_JSX_SUBSET_SPREAD` with a help line, instead of a parse error that named a token.
4. **`Record`/`Set` state.** Deferred until a keyed-collection IR type exists. `Record` with fixed keys is already a declared
   record. Dynamic keys need `map<K, V>` (string keys first, insertion-ordered so iteration is deterministic) and `Set<T>` is
   a `list<T>` with idempotent add; both need a membership test on a list, which has no IR form today (`includes` is
   string-only, ADR-100). That expression is the first piece to build, because it also unblocks selection state written as
   `T[]`. `Set<T>` now reports `TESSERA_JSX_TYPE_MAP` at the type, one error where it used to be an error at the `new` call.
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
  The ten probes went from 3 to 4 accepted. These are small numbers; the issue's 10 percent target can only be measured
  on the private app, and items 1 (loop), 3 (array spread) and 4 are what it still needs.
- No IR change, no schema change, no generated-code change in this ADR: every landed form is a front-end rewrite.
- A folded memo moves the expression into each use, so a local used three times is evaluated three times. That matches the
  expression-body form and the component-level `const`.

## Alternatives

- Fold the memo in the rules or the lowering instead of the parser. Rejected: the parser already desugars the expression form
  and the dependency comparison reads the desugared statement, so there is one path.
- Keep a memo's locals as IR locals instead of inlining. Rejected: the IR has no local id (decision 8 of the lowering design).
- Hint `int` from an integer literal initialiser. Rejected for now: the type is parsed before the initialiser, and
  `useState<number>(0)` is the case where `0` says least (a price starts at zero too).

## Follow-up (not built)

1. `forEach` action: IR kind and JSON, validator scoping of the item, evaluator, generated `for`, the element type
   for the item local, spec rows, parity test. Needs the element-type derivation exposed to action emission.
2. `includes` over a list: **built** as the existing `includes` call with a list receiver (evaluator, `string_includes` template in `list_ops.hpp`, tests `ir_eval_string`, `lowering_list_ops`, `codegen_derived_source`; no new IR kind, no schema change). Still open: `Set<T>` as a unique list and `map<K, V>`.
3. `listConcat` plus list-valued `set` in generated code, then array spread.
4. Measure the private app with `tessera_corpus_measure` once its sources can be run through it locally.
