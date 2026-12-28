# ADR-133: Multi-root components: a component may return a fragment whose roots join the caller's parent

- Status: Implemented
- Date: 2026-12-11
- Area: compiler
- Issues: #1386, #1619
- Evidence: [lowering_multi_root_tests.cpp](../tests/unit/lowering_multi_root_tests.cpp), [component_host_codegen_tests.cpp](../tests/unit/component_host_codegen_tests.cpp) and the multi-root runtime tests implement multi-root components.
- Related: [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base), [ADR-047](ADR-047-component-library-layers-and-design-language.md) (component library), [ADR-064](ADR-064-astryx-style-component-system.md) (tier 4 field stack), [ADR-080](ADR-080-conditional-instance-keeps-state.md) (keep-alive branch), [ADR-131](ADR-131-named-and-indexed-slots.md) (named and indexed slots), [ir-v1](../docs/specs/ir-v1.md) sections 2 and 3.4, [ir-v1-multi-root](../docs/specs/ir-v1-multi-root.md), [jsx-subset-v1](../docs/specs/jsx-subset-v1-jsx.md) section 10.1, issues [#1386](https://github.com/thnak/Tessera/issues/1386) and [#1619](https://github.com/thnak/Tessera/issues/1619)
- Terms: a **multi-root component** returns a fragment (`return <>...</>`); its **roots** are the fragment's children; an instance of it is **hostless**: it adds no node of its own. A **walk** is the generated child-set update of one parent (`apply_children_<p>()`, [compiler.md](../docs/design/compiler.md) section 11). **V1** and **golden** are in the [glossary](../docs/reference/glossary.md).

## Context

A V1 component lowers to exactly one root node (jsx-subset-v1 section 10.1), and an instance adds
a host node that the callee's root hangs under. ADR-064 tier 4 names `FieldLabel` and
`FieldStatus` as parts of their own, but `Field`, `TextField` and `TextAreaField` wrote the
label and status `Text` lines inline: a component for them would have added a host node (and a
wrapper for the two status lines), which changes the scene tree, the layout of the field container
and every `::part()` match and golden that relies on it. The owner's decision on #1386
(2026-12-11) is to make them components by allowing **multi-root library components**: a component
may return a fragment whose roots are spliced into the caller's parent, not wrapped. React allows a
fragment return everywhere, and the owner's direction is to accept as much real React as possible.

## Decision

1. **A component may return a fragment.** `return <>...</>` lowers to a component whose `root` is
   a node of the new kind `Fragment`. Its children are the roots and follow the View child rules:
   elements, text runs (as `Text` nodes), conditionals (`cond && <X/>`, ternaries), lists
   (`.map`), nested fragments (spliced) and component instances, including other multi-root ones.
   It applies to every component, library or project; the tier-4 parts are the first users.
2. **IR shape: one additive node kind, `irVersion` stays 1.** `Fragment` is only a component's
   root, holds at least one root and carries nothing but its id, uiId, source and children. A root is
   not a `Slot`, an `Overlay` or a `Suspense` (each needs a position of its own). The rules are
   M1-M4 of [ir-v1-multi-root](../docs/specs/ir-v1-multi-root.md); a module without a fragment
   writes the bytes it wrote before.
3. **Mount: the roots join the parent.** A multi-root instance has no host node. Its generated
   `build(parent, slots...)` appends the static roots to the parent it is given, at the position
   the instance is written, and builds a conditional root into its branch slot as any component
   does. The caller passes the node whose child loop is running; for slot content it passes a
   holder node and moves the roots into the slot vector in order. Lifecycle (`mount`,
   `update`, `unmount`, scheduler, behaviors, services) is unchanged: the instance is an
   ordinary member of its owner, or of an item record inside a list template.
4. **Update: a changing root count is placed by the caller.** A component whose root count can
   change (a conditional or list root, or a nested instance whose count can) records where its
   roots start (`roots_index_` in the parent) and runs the ordinary walk from there, so a
   conditional root attaches and detaches in place and a list root inserts its items in place. It
   exposes `root_count()` (the live number of its nodes in the parent) and
   `place_roots(parent, index)`. A fixed-count component exposes a constant `root_count()` and an
   empty `place_roots()`.
5. **The caller's walk counts the instance.** In the caller's dynamic plan (emit_dynamic_plan.cpp)
   an instance of a fixed-count multi-root component is a static entry worth its root count, so the
   walk advances by that count instead of 1. An instance whose count can change is a `Roots`
   entry: the walk calls `place_roots(parent, position)` and advances by `root_count()`, every
   time it runs. That is the same rule the #1171 slot-host walk and the #1180 Slot count use: a
   position is a count of live nodes, never "one per entry". A nested multi-root root of a
   multi-root component is re-placed the same way from the outer `place_roots`. A `Slot` beside a
   changing instance records its index in the callee's walk (`slot_needs_position`), and a forward
   offset (ADR-131 decision 5) counts a fixed-count sibling by its roots.
   Instances update independently, so an earlier sibling can change its count after the caller's
   walk last ran. The walk therefore also hands each changing instance a callback to itself
   (`set_roots_owner`), and the instance's own root walk calls it first: the caller re-places
   every instance from live counts (and asks its own caller first, when it is multi-root too)
   before any root attaches. The callback is a plain function pointer, so nothing allocates.
   The owner's `apply_state()` also applies each multi-root instance right after writing its
   props (the instance's `apply_state()` is dirty-gated), so the roots repaint in the owner's own
   pass, as a hand-written subtree would, instead of waiting for the instance's scheduler ticket.
6. **Teardown.** The roots are owned by the caller's parent node, as children always are; a hidden
   conditional root stays in the instance's branch slot. A list row or a conditional subtree that
   holds a multi-root instance removes its roots with it, and the instance is torn down with its
   owner exactly as a hosted instance is.
7. **Identity.** The instance keeps the `Component` node's id and uiId, and the id it would have
   given a host seeds its `node_id_base_`, so two instances still build distinct node ids. It has
   no node, so it takes no `automationId`: identity assignment mirrors none onto the `Fragment`
   or the instance, and an explicit one is a codegen error. A root takes one as usual.
8. **Hit-testing, layout, a11y.** The instance has no box: its roots are laid out, hit-tested and
   exposed to assistive technology as children of the caller's parent, in order. A `::part()`
   name on a root is matched against the nearest component host above it, which is the caller's,
   so `Field::part(field-label)` keeps matching `FieldLabel`'s line.
9. **Preview.** The design-time scene build (tools/codegen/scene_build*) builds a `Fragment` root as
   its children and a multi-root instance straight into the parent, so the preview tree is the
   native tree. The evaluator (src/compiler/eval) evaluates the same expressions and needs no
   change.
10. **Library.** `FieldLabel` (one `Text`, part `field-label`) and `FieldStatus` (two `Text`
    lines, part `field-status`, each conditional on `hideEmpty`) are `tessera-ui` components.
    `Field`, `TextField` and `TextAreaField` compose them and keep their scene trees node for
    node. The bundled registry ships them beside `Field`, and a module that imports a library
    component receives the library components it instantiates.

## Amendment: at most one root (2026-12-28)

A fragment whose roots carry mutually exclusive conditions (what an early `return`, a `switch` or a
`?:` lowers to) shows one element or none. Its instance gets the ordinary `display: contents` host,
in generated code and in the preview, so it may be a list row, a conditional child or slot content.
A fragment that can show several roots stays hostless, so
`Field`'s tree and part matching are unchanged. The rule reads the conditions, not the source form.

## Rejected in V1 (TESSERA_CODEGEN_UNSUPPORTED, with a wrap hint)

- A conditional multi-root instance (`{c && <FieldStatus/>}`): a branch slot owns one node. Put
  the condition on the roots, or wrap the instance in an element.
- A multi-root instance as a list template root (`items.map(i => <FieldStatus/>)`), as for every
  instance today.
- A multi-root instance whose root count changes, as slot content or inside a list template: the
  callee caches its slot count and an item walk has no member to re-place. A fixed-count one is
  accepted in both places.
- `useRef`, `onSizeChange` or `automationId` on a multi-root instance: there is no node.
- A `Slot`, `Overlay` or `Suspense` as a root (IR rule M4), and a fragment with no root.

## Consequences

- `Field`, `TextField` and `TextAreaField` build the label and status through `FieldLabel` and
  `FieldStatus` and their scene trees are unchanged; the `field-label`/`field-status` parts keep
  working. `Field.g.hpp` and the form goldens change in generated code only.
- A caller pays one `root_count()` call per changing instance per walk; a fixed-count instance
  costs nothing at run time beyond its build.
- The IR gains one node kind; tools that switch over the kinds handle it.

## Alternatives rejected

- **A wrapper `View` per part.** Changes the scene tree, the flex layout of the field and the part
  matching, which is what the owner ruled out.
- **Inlining the callee at compile time.** Loses the instance's own state, effects and props as an
  update boundary, and duplicates code per use.
- **`display: contents` on a host node.** Keeps a node in the scene that layout, hit-testing and
  a11y would each have to skip; the hostless instance needs no rule anywhere else.
