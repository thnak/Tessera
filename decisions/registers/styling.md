# Styling decision register

One living entry point for styling decisions. [decisions/README.md](../README.md) holds the
ADR index, metadata schema and status rules; the [register index](README.md) links every
area. The generated block lists every ADR whose metadata `Area` is `styling`, grouped by status,
with supersede/amend links already resolved (do not chain-walk superseded decisions). The
block is maintained by `python3 -B scripts/gen_adr_index.py --write` and checked by the
`decisions` gate; never edit it by hand.

<!-- generated:register-decisions:start -->
### In force

- [ADR-016](../ADR-016-stylesheet-engine.md) — Stylesheet engine — full CSS syntax with staged semantics — **Implemented** (amended by ADR-085, ADR-088).
- [ADR-048](../ADR-048-precompiled-embedded-stylesheets.md) — Precompiled stylesheets embedded as versioned blobs, with a defined cascade order — **Implemented** (amended by ADR-085, ADR-088, ADR-141).
- [ADR-063](../ADR-063-browser-matching-user-agent-defaults.md) — Default styles reproduce the browser's look as far as possible; exceptions are named — **Implemented**.
- [ADR-074](../ADR-074-stylesheet-environment-w3c-names-and-tessera-prefix.md) — Stylesheet environment: W3C names where they exist, `--tessera-` names where they do not — **Implemented**.
- [ADR-085](../ADR-085-typed-style-values.md) — Typed style values and property ids, parsed at prepare time and in generated code — **Implemented** (amends ADR-016, ADR-048).
- [ADR-113](../ADR-113-dynamic-style-values-via-custom-properties.md) — Dynamic style values through CSS custom properties, and the sx classifier — **Implemented**.
- [ADR-136](../ADR-136-component-host-display-contents.md) — A component host is `display: contents` by default — **Implemented**.
- [ADR-141](../ADR-141-css-import-scoped-sheets-isolation.md) — CSS `@import` resolved at build time, stylesheets attached to subtrees, a real isolation boundary for untrusted units, and typed style values before V1 — **Accepted** (amends ADR-048).
- [ADR-148](../ADR-148-foundation-value-layer.md) — A foundation value layer below the style engine — **Implemented**.

### Proposed

- [ADR-088](../ADR-088-build-time-style-resolution.md) — Style resolved at build time for statically known structure — **Proposed** (amends ADR-016, ADR-048).
<!-- generated:register-decisions:end -->

## Open questions and recorded decisions

The entries below are the `Open questions` sections of the styling specs and design notes,
copied from the old repo-wide register. `_resolved_` marks a recorded V1 decision;
`_DEFERRED_` marks a decision that waits on the stated trigger; `_superseded_` points at a
later ADR. Answer the question in its source document first, then update its entry here in
the same change, or record an ADR and link both places.

**[`docs/specs/stylesheet-v1.md`](../../docs/specs/stylesheet-v1.md#17-open-questions)**

- **specs/stylesheet-v1.md#1** — Emit generated C++ tables compiled into the app; no serialized AST asset and no `.css` parsing in a production runtime. _resolved; ADR-016 §6 permits build-time precompilation; generated tables keep static linking (ADR-012) and drop a runtime parser + second format._
- **specs/stylesheet-v1.md#2** — Keep the in-tree tokenizer/parser/cascade for V1; adopting libcss requires a follow-up ADR plus dependencies and notices entries. _resolved; ADR-016 §9 keeps libcss as an interface-level fallback only; the in-tree engine is landed and covered by parser corpora._
- **specs/stylesheet-v1.md#3** — Parsed only in V1; no evaluation order or invalidation is defined until each feature gets a release - no partial evaluation. _resolved; ADR-016 §10 and stylesheet-v1 §3/§10/§11 put nesting, `@scope`, `@container` and `:has()` outside V1._
- **specs/stylesheet-v1.md#4** — 8-bit sRGB-encoded only; `lab`/`lch`/`oklab`/`oklch`/`color()` parse as unsupported; HDR/linear color stays parked out of V1. _resolved; D2 (approved sRGB-encoded formats) and stylesheet-v1 §11, which lists wide-gamut semantics as Later._
- **specs/stylesheet-v1.md#5** — `@property` stays parsed-only in V1; typed custom properties and animating custom properties are V1.1 scope. _resolved; stylesheet-v1 §10/§11 mark `@property` Later and name V1.1; animation targets typed longhands only._
- **specs/stylesheet-v1.md#6** — Already decided: window-wide theme switches use view transitions and the update recalc suppresses per-token style transitions. _resolved; view-transitions-v1.md + ADR-035 own theme/global effects; the entry is a resolved statement, not an open question._
