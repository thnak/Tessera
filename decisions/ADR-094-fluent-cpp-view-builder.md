# ADR-094: A fluent C++ view builder over `ui::Node`

- Status: Proposed
- Date: 2026-12-07
- Area: runtime
- Issues: none
- Evidence: Proposed design with the prototype header in [node_builder.hpp](../include/tessera/ui/scene/node_builder.hpp) and [node_builder_tests.cpp](../tests/unit/node_builder_tests.cpp); no production path or API commitment yet.
- Related: [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base, one path only),
  [ADR-050](ADR-050/README.md) (layers; hand-written `main()` stays supported),
  [ADR-024](ADR-024-native-first-boundaries.md) (no JS/React runtime in production),
  [ADR-056](ADR-056-update-dependency-masks-and-scheduled-children.md) (dirty masks come from the IR),
  [ADR-088](ADR-088-build-time-style-resolution.md)
- Terms: a **fluent builder** is a chain of calls on one object, each returning that object
  (`el("View").class_name("card").child(...)`), as GPUI (Rust) and EUI-NEO (C++) offer. The
  **IR path** is JSX/TSX → IR → generated C++.

## Context

Tessera's only supported way to describe a view is the IR path. A C++ developer who wants no TSX
(a tool, a test fixture, a quick native screen, a host embedding the engine) has only the raw scene
API: `parent.add_child(std::make_unique<Node>(id))` followed by setters, as in
`samples/guibench/src/bench.cpp`. That works but is verbose, and the shape of the tree is hard to
read. Libraries such as GPUI and EUI-NEO show that a fluent builder gives a readable tree in plain
C++ without a source generator.

The owner's current focus is the compiler and its optimization, so this ADR records the design and
a prototype without committing to ship it.

## Decision (proposed)

1. Add a header-only, move-only builder `tessera::ui::build::El`
   (`include/tessera/ui/scene/node_builder.hpp`) that calls the public `Node` setters and nothing
   else. It adds no scene concept, no second render path and no state besides the node under
   construction.
2. Every chained method is rvalue-qualified, so a half-built element cannot be reused after it is
   moved into its parent.
3. The builder is a **scene-construction veneer, not a component model**. It has no state hooks,
   no update masks and no diffing. A tree it builds is static until app code mutates nodes through
   the normal setters. Reactive UI stays on the IR path, which keeps ADR-040's "one path only" for
   components.
4. Styling goes through classes and the stylesheet (`class_name`), plus `style(name, value)` for
   inline declarations. The builder does not add typed style methods in V1: they would be a second
   style vocabulary beside the CSS property registry.
5. Tests assert that a built tree equals the hand-written tree call for call, so the builder
   cannot drift from the setters.

## Consequences

- C++ authors get a readable tree without TSX; the cost is one header and its test.
- A reactive native screen written with the builder has no dirty-mask optimization from ADR-056.
  Docs must say so, or authors will expect parity with generated components.
- The builder is a possible codegen target later (generated code could emit the same chain), but
  that is **not** proposed here: codegen keeps emitting the scene API it emits today.
- Public surface grows. Names are API once shipped; the prototype names (`el`, `class_name`,
  `child`) are not final.

## Alternatives

- **Do nothing; keep the raw scene API.** Zero cost, but hand-written trees stay hard to read.
- **Make the builder the codegen target.** Rejected for now: it changes the generated output the
  compiler work is optimizing, and would couple the builder's names to the IR contract.
- **A full C++ component DSL with state and diffing (GPUI-style).** Rejected: it is a second
  component model and conflicts with ADR-040 and ADR-056.
- **Typed style methods (`.flex().p(8)`).** Deferred: needs a decision on duplicating the
  property registry (ADR-088).

## Follow-up

- Text content: the prototype sets no text because text is owned by the text runtime
  (`set_text_runtime`); decide how a builder text element is created before shipping.
- Event handlers: decide whether `on_click(...)` is allowed given the no-hidden-allocation rule
  (a callable type per handler vs. a plain function pointer plus context).
- Node id allocation: the prototype takes an explicit `NodeId`; an id source would remove it.
- Measure the allocation count of a built tree against the hand-written one before accepting.
- If accepted: add a guide under `docs/guides/`, update `docs/README.md`, flip Status.
