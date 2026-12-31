# Compiler decision register

One living entry point for compiler decisions. [decisions/README.md](../README.md) holds the
ADR index, metadata schema and status rules; the [register index](README.md) links every
area. The generated block lists every ADR whose metadata `Area` is `compiler`, grouped by status,
with supersede/amend links already resolved (do not chain-walk superseded decisions). The
block is maintained by `python3 -B scripts/gen_adr_index.py --write` and checked by the
`decisions` gate; never edit it by hand.

<!-- generated:register-decisions:start -->
### In force

- [ADR-007](../ADR-007-compiler-ir.md) — A neutral IR between JSX and C++ codegen — **Implemented** (amended by ADR-025).
- [ADR-036](../ADR-036-own-jsx-frontend-and-react-like-model.md) — Own JSX/TSX front end and a React-like (not React-identical) model — **Implemented** (amended by ADR-065).
- [ADR-039](../ADR-039-lowercase-html-tags-accepted.md) — Lowercase HTML tags are accepted as aliases of the intrinsic elements — **Implemented** (amended by ADR-059).
- [ADR-040](../ADR-040-generated-base-and-developer-class.md) — Generated base class plus developer-owned class instead of protected regions — **Implemented** (supersedes ADR-008; amended by ADR-086).
- [ADR-051](../ADR-051-ir-record-types-and-record-values.md) — IR record types and record values (object-literal defaults) — **Implemented**.
- [ADR-056](../ADR-056-update-dependency-masks-and-scheduled-children.md) — Generated components update only what changed: dependency masks, and children are scheduled, never called — **Implemented**.
- [ADR-058](../ADR-058-react-vite-port-compatibility-tiers.md) — Porting a React + Vite project: four compatibility classes, and a typing budget — **Accepted**.
- [ADR-059](../ADR-059-html-tags-supported-not-rejected.md) — HTML tags are supported or approximated, not rejected — **Implemented** (amends ADR-039).
- [ADR-061](../ADR-061-compiler-owned-formatter.md) — The compiler owns formatting: one canonical printer, `tessera fmt` — **Implemented**.
- [ADR-080](../ADR-080-conditional-instance-keeps-state.md) — A conditional component instance keeps its state (keep-alive branch slots) — **Accepted** (amended by ADR-087).
- [ADR-081](../ADR-081-declarative-overlay-element.md) — Overlays open from TSX through a declarative `<Overlay>` element anchored by a `ref` — **Implemented**.
- [ADR-097](../ADR-097-compiler-analysis-and-pass-pipeline.md) — A named analysis and pass pipeline between IR validation and codegen — **Accepted**.
- [ADR-100](../ADR-100-compiler-gaps-from-wave-c.md) — Expression-language and TSX gaps that wave C hit — **Implemented**.
- [ADR-103](../ADR-103-record-typed-component-props.md) — Record-typed component props (object literals on a component reference) — **Implemented**.
- [ADR-110](../ADR-110-dom-browser-api-substitutes.md) — Typed substitutes for DOM and browser APIs — **Implemented**.
- [ADR-111](../ADR-111-handler-language-gaps.md) — Handler and state language gaps for real-app ports — **Implemented**.
- [ADR-121](../ADR-121-lazy-is-lazy-init.md) — `lazy` is lazy initialization, never code loading — **Accepted**.
- [ADR-124](../ADR-124-promise-style-handler-apis.md) — Promise-style handler APIs in TSX and the lifetime Tessera manages for them — **Accepted**.
- [ADR-128](../ADR-128-pure-helper-modules.md) — Pure project helper modules by compile-time inlining — **Accepted**.
- [ADR-131](../ADR-131-named-and-indexed-slots.md) — Named and indexed slots: element props, `{name}`, `{list[i]}` and slot forwarding — **Implemented**.
- [ADR-132](../ADR-132-list-sort-in-tsx.md) — List sort in TSX expressions — **Implemented**.
- [ADR-133](../ADR-133-multi-root-components.md) — Multi-root components: a component may return a fragment whose roots join the caller's parent — **Implemented**.
- [ADR-134](../ADR-134-list-indexing.md) — List indexing and record lists as prop arguments — **Implemented**.
- [ADR-140](../ADR-140-tsx-interpreter-tier.md) — A TSX interpreter tier: the evaluator becomes an opt-in production runtime that runs a superset of the compiled TSX subset, hosts compiled components, and serves generative UI, server widgets, plugins and hot reload under two trust profiles — **Accepted** (amends ADR-024, ADR-122).
- [ADR-151](../ADR-151-start-view-transition-in-handlers.md) — `startViewTransition` in a handler: an implicit `ViewTransitionHost` service — **Accepted**.
- [ADR-152](../ADR-152-navigator-route-transitions.md) — `<Navigator>` sets the route-transition policy of a window — **Accepted**.
- [ADR-153](../ADR-153-render-time-state-reads.md) — a handler reads the render-time value of state — **Accepted**.
- [ADR-162](../ADR-162-callback-props-with-several-scalar-parameters.md) — Callback props with several scalar parameters — **Accepted**.
- [ADR-164](../ADR-164-secret-state.md) — State a secure text field fills is secret and is never serialized — **Accepted**.

### Proposed

- [ADR-065](../ADR-065-custom-hooks-by-compile-time-inlining.md) — Custom hooks are accepted in V1 by compile-time inlining — **Proposed** (amends ADR-036).
- [ADR-066](../ADR-066-react-core-additions-for-v1.md) — React core additions for V1 — **Proposed**.
- [ADR-149](../ADR-149-data-driven-generated-components.md) — Data-driven generated components — **Proposed**.
- [ADR-165](../ADR-165-field-arrays.md) — Field arrays are a FieldArray component whose rows are per-item components — **Proposed** (amends ADR-107).

### Superseded or withdrawn

- [ADR-008](../ADR-008-protected-regions-and-manifest.md) — Protected regions, binding manifest, and idempotent merging — **Superseded** (superseded by ADR-040).
<!-- generated:register-decisions:end -->

## Open questions and recorded decisions

The entries below are the `Open questions` sections of the compiler specs and design notes,
copied from the old repo-wide register. `_resolved_` marks a recorded V1 decision;
`_DEFERRED_` marks a decision that waits on the stated trigger; `_superseded_` points at a
later ADR. Answer the question in its source document first, then update its entry here in
the same change, or record an ADR and link both places.

**[`docs/design/compiler.md`](../../docs/design/compiler.md#12-open-questions)**

- **design/compiler.md#1** — Nothing pending: jsx-subset section 18 leaves no question open, and the hook manifest plus its two V1 hooks are fixed. _resolved; jsx-subset-v1.md sections 7.1 and 18; ADR-036._
- **design/compiler.md#2** — already decided: front-end recovery mode skips to the next top-level item, keeps the last valid IR per component, and is never used by codegen. _resolved; jsx-subset-v1.md section 14; ADR-037 item 3._
- **design/compiler.md#3** — No source maps in V1: IR spans are the only TSX-to-C++ mapping and generated C++ carries no #line directives. _resolved; ir-v1.md section 8 (V1 omits #line); ir-v1.md section 14._
- **design/compiler.md#4** — Component-level incrementality: hash component source plus config and versions, skip unchanged components; no node-level regeneration. _resolved; compiler.md section 9; the CLI compares the generated base byte-for-byte._
- **design/compiler.md#5** — V1 keeps exact, explicit dependency arrays and rejects missing or extra deps; no inferred-dependency analysis. _resolved; component-model-v1.md section 2; jsx-ir-lowering.md effect-deps row._
- **design/compiler.md#6** — Fail fast: the CLI stops at the first error (exit 1) and emits no partial C++; tolerant recovery exists only in the designer. _resolved; jsx-subset-v1.md sections 14 and 15; compiler.md sections 2 and 10._
- **design/compiler.md#7** — No migration tool in V1: renaming a bind:: id is a manual reviewed edit of the TSX marker and the developer-class member plus a rebuild; the compiler reports a mismatch. _resolved; ADR-040; compiler.md section 8 binding checks._
- **specs/compiler-diagnostics-v1.md#1** — The diagnostics document holds the diagnostics the CLI reports, i.e. a prefix of the pipeline ending at the first failing stage (one entry in practice), not the complete set the front end and the validator collected. _DEFERRED; Deferred trigger: a consumer needs every independent error at once (a richer preview panel or an MCP `diagnostics` tool that reports a whole file), at which point a complete-list query is added as its own flag rather than by changing what `--check` and existing scripts see; jsx-subset-v1.md section 13.3 and compiler-diagnostics-v1.md section 5._

**[`docs/specs/jsx-subset-v1.md`](../../docs/specs/jsx-subset-v1-jsx.md#18-open-questions-no-decision-yet)**

- **specs/jsx-subset-v1.md#1** — No open question: every listed topic is already decided, so this round changes nothing here. _resolved; jsx-subset-v1.md section 18 states Still open: None; manifest format in section 7.1._

**[`docs/specs/ir-v1.md`](../../docs/specs/ir-v1.md)** open questions (section 14: [`ir-v1-expr.md`](../../docs/specs/ir-v1-expr.md#14-open-questions))

- **specs/ir-v1.md#1** — V1 takes an app-supplied VirtualDataSource (count, keys, measure, build, release); in-memory or async-paged by the app; no nested virtualization. _resolved; virtualization-v1.md sections 3, 8 and 13._
- **specs/ir-v1.md#2** — No #line or source maps in V1; IR spans are the only mapping and generated C++ stays map-free. _resolved; ir-v1.md section 8 (V1 omits #line)._
- **specs/ir-v1.md#3** — IR keeps inline style tokens per node plus stylesheet refs (path and hash); stable rule ids come from the build-time style engine, never embedded CSS. _resolved; ir-v1.md sections 7 and 2 (stylesheets field)._
- **specs/ir-v1.md#4** — Allowlist stays closed: unknown string methods and locale-aware formatting are rejected; adding one edits section 4.2, evaluator and codegen together. _resolved; ir-v1.md sections 4.1 and 4.2._
- **specs/ir-v1.md#5** — Hot reload diffs IR against the last good IR and patches the scene in place; it is design-time only and never regenerates C++. _resolved; designer.md sections 2.1 and 4; designer-protocol-v1.md section 7._

**[`docs/specs/component-model-v1.md`](../../docs/specs/component-model-v1.md#12-open-questions)**

- **specs/component-model-v1.md#1** — already decided: dependency arrays are explicit and matched exactly; missing or extra deps are hard errors. _resolved; component-model-v1.md section 2; jsx-ir-lowering.md effect-deps row._
- **specs/component-model-v1.md#2** — already decided: only the safe useMemo/useCallback forms lower, to plain locals and handlers; the rest is rejected loudly. _resolved; react-compat.md sections 4.2 and 6 Q16._
- **specs/component-model-v1.md#3** — No context or service locator: the app passes services in (generated constructor/props); the only implicit values are theme and breakpoint. _resolved; jsx-subset-v1.md section 7.1; component-model-v1.md section 8._
- **specs/component-model-v1.md#4** — Effects stay void: they start work through services and set state from a completion callback; loading is a status state, never suspense. _resolved; ADR-021; component-model-v1.md sections 2 and 5._
- **specs/component-model-v1.md#5** — already decided: resetKey change or manual reset clears the error, maxAutoRetries is 0, and event-handler exceptions are caught (catchEvents true). _resolved; error-boundaries-v1.md sections 2 and 5._

**[`docs/specs/jsx-intrinsics-v1/react-compat.md`](../../docs/specs/jsx-intrinsics-v1/react-compat.md#6-open-questions)**

- **specs/jsx-intrinsics-v1/react-compat.md#1** — Q1 option C: onChange gets a record with value and target.value; an inline setter reference receives value. _resolved; react-compat.md section 6 Q1; section 2._
- **specs/jsx-intrinsics-v1/react-compat.md#2** — Q2: use the common-and-events.md section 2 field proposal now; move the lists into input.md when that spec tabs them. _resolved; react-compat.md section 6 Q2._
- **specs/jsx-intrinsics-v1/react-compat.md#3** — Q3: native handlers only; preventDefault/stopPropagation are not callable from TSX, revisited with the first port that needs it. _resolved; react-compat.md section 6 Q3._
- **specs/jsx-intrinsics-v1/react-compat.md#4** — Q4: warning, not an error; the field behaves read-only. _resolved; react-compat.md section 6 Q4; text-editing-v1.md._
- **specs/jsx-intrinsics-v1/react-compat.md#5** — Q5: TextArea onSubmit fires on Ctrl/Cmd+Enter only; Enter stays a line break. _resolved; react-compat.md section 6 Q5._
- **specs/jsx-intrinsics-v1/react-compat.md#6** — Q6: no ref members in V1; refs exist only for developer C++. _resolved; react-compat.md section 6 Q6._
- **specs/jsx-intrinsics-v1/react-compat.md#7** — Q7: ARIA tokens with a closed aria-* set; id is a selector target only, with no id-relation props yet. _resolved; react-compat.md section 6 Q7; common-and-events.md section 1.1._
- **specs/jsx-intrinsics-v1/react-compat.md#8** — Q8: only ErrorBoundary.fallback takes an element value; no general slot rule; onError is native or a setter. _resolved; react-compat.md section 6 Q8; error-boundaries-v1.md._
- ***specs/jsx-intrinsics-v1/react-compat.md#9** — Q9: VirtualList/VirtualGrid take a .map child plus an itemTemplate IR field; stickyHeaders stays deferred until header marking exists. _resolved; react-compat.md section 6 Q9; the ir-v1 `itemTemplate` addition landed and the lowering/codegen now consume it._ **Implemented:** `.map` children lower into `Node::item_template` with the loop and key, `estimateSize: 32` is injected when no size prop is written, and the reject matrix is `TESSERA_IR_VIRTUAL`/`TESSERA_IR_LIST_KEY`; codegen emits the bounded window path (`emit_virtual.*`: geometry constants, `kMaxGeneratedVirtualItems = 32`, `apply_virtual_<n>(first, last)` reusing the keyed-list shape with absolute-index NodeId slots); goldens `tests/golden/codegen/VirtualDemo.*`; tests `codegen_virtual`, `codegen_virtual_runtime`, lowering accept/reject in `lowering_control*`. Deferred: collection-level `onScroll`/`onEndReached` props, generated scroll wiring, measurement feedback through `ItemGeometry::refine_measure`, sticky headers.
- **specs/jsx-intrinsics-v1/react-compat.md#10** — Q10: Scroll takes axis only; overflow on View never creates a scroll container. _resolved; react-compat.md section 6 Q10; scroll-and-gestures-v1.md._
- **specs/jsx-intrinsics-v1/react-compat.md#11** — Q11: reject htmlFor and a[href] in V1; label and link relations arrive with the forms and navigation specs. _resolved; superseded by ADR-059 group B (issue #542), react-compat.md section 6 Q11._
- **specs/jsx-intrinsics-v1/react-compat.md#12** — Q12: alias defaults were an opt-in tessera-html-defaults.css. _superseded 2026-11-20 by ADR-063: the user-agent sheet reproduces the browser look automatically._
- **specs/jsx-intrinsics-v1/react-compat.md#13** — Q13: keep focusable View, tabIndex and key/focus events deferred with a warning; revisit with the accessibility spec. _resolved; react-compat.md section 6 Q13._
- ***specs/jsx-intrinsics-v1/react-compat.md#14** — Q14 option O2: user-component children lower to a static Children slot on the Component node; no general children prop. _resolved; react-compat.md section 6 Q14 (section 4.3); component-model-v1.md._
- **specs/jsx-intrinsics-v1/react-compat.md#15** — Q15: accept useState/useEffect/useRef imported from react as tessera hooks and ignore import React. _resolved; react-compat.md section 6 Q15._
- **specs/jsx-intrinsics-v1/react-compat.md#16** — Q16: lower the safe useMemo/useCallback forms to plain locals and handlers; reject the rest. _resolved; react-compat.md sections 4.2 and 6 Q16._
- **specs/jsx-intrinsics-v1/react-compat.md#17** — Q17: rewrite svg+path to Path when d and viewBox are literals; otherwise reject. _resolved; react-compat.md section 6 Q17._
- **specs/jsx-intrinsics-v1/react-compat.md#18** — Q18: reject a Fragment as the returned root; no implicit wrapper View (it would change layout silently). _resolved; react-compat.md section 6 Q18._
- **specs/jsx-intrinsics-v1/react-compat.md#19** — Q19: defaults as written (rows 2, wrap word/none, autofill tokens); the text-editing owner confirms. _resolved; react-compat.md section 6 Q19._
- **specs/jsx-intrinsics-v1/react-compat.md#20** — Q20: plain strings, not keys; catalog extraction is an i18n tool concern. _resolved; react-compat.md section 6 Q20; i18n-v1.md._
- **specs/jsx-intrinsics-v1/react-compat.md#21** — Q21: reject gesture and React-only event names in V1 with suggestions; gesture props arrive with the gesture spec. _resolved; react-compat.md section 6 Q21._
- **specs/jsx-intrinsics-v1/react-compat.md#22** — Q22 option C: a constexpr C++ table in the new leaf library tessera_schema plus a dump tool. _resolved; react-compat.md section 6 Q22; machine-readable.md._
- **specs/jsx-intrinsics-v1/react-compat.md#23** — Q23: fix the inconsistent older examples in a separate docs commit; no code depends on them. _resolved; react-compat.md section 6 Q23._
- **specs/jsx-intrinsics-v1/react-compat.md#24** — Q24: reject secure on TextArea; secure fields are TextInput only. _resolved; react-compat.md section 6 Q24._
- **specs/jsx-intrinsics-v1/react-compat.md#25** — Q25: warn on an icon-only Button without an accessible name; the accessibility tests still fail it. _resolved; react-compat.md section 6 Q25._
- **specs/jsx-intrinsics-v1/react-compat.md#26** — Q26: add total parseIntOr/parseFloatOr to the allowlist, changing ir-v1 section 4.2, evaluator and codegen in one change. _resolved; react-compat.md section 6 Q26._
