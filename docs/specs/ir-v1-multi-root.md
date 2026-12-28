# IR v1: multi-root components

Normative rules for a component that returns a fragment. It extends [ir-v1.md](ir-v1.md) sections 2
(`root`) and 3.4 (component nodes) and is the IR side of
[ADR-133](../../decisions/ADR-133-multi-root-components.md); the source form is in
[jsx-subset-v1-jsx.md](jsx-subset-v1-jsx.md) section 10.1. The kind is additive: `irVersion` stays
`1`, and a module without a `Fragment` serializes to the same bytes as before.

## 1. The `Fragment` root

```json
{ "kind": "Fragment", "id": "node::1", "uiId": "...",
  "children": [
    { "kind": "Text", "id": "node::2", "uiId": "...", "props": { "part": "field-status" } },
    { "kind": "Text", "id": "node::3", "uiId": "...", "condition": { "kind": "ref", "id": "prop::shown" } } ] }
```

A component whose `root` is a `Fragment` is a **multi-root component**; the Fragment's children are
its **roots**, in order. A `Fragment` owns no scene node and has no box.

## 2. Rules

- M1. A `Fragment` is only a component's `root` (`TESSERA_IR_MALFORMED`).
- M2. A `Fragment` has at least one child (`TESSERA_IR_MALFORMED`).
- M3. A `Fragment` carries only `id`, `uiId`, `source` and `children`: no `props`, `style`,
  `events`, `text`, `key`, `condition`, `loop`, `automationId`, provider fields, `mount`,
  `lazy`, `slot`, `fallback` or `itemTemplate` (`TESSERA_IR_MALFORMED`).
- M4. A root is not a `Slot` (`TESSERA_IR_SLOT`), and not an `Overlay`, a `Suspense` or another
  `Fragment` (`TESSERA_IR_MALFORMED`). Any other node is a root, including a conditional node, a
  list template and a `Component` node (which may itself be multi-root).

The roots take `node::` ids in the component's pre-order after the Fragment (`node::1`), and every
other rule of ir-v1 applies to them as to the children of any node.

## 3. Instances

A `Component` node whose target is multi-root has the ordinary shape (ir-v1 section 3.4); only its
runtime meaning differs.

- The instance adds no node. Its roots are placed in the caller's parent at the position of the
  `Component` node, in order; inside slot content they are slot content in that order.
- A root with a `condition` is attached or detached in place; a list root inserts its items in
  place. The number of nodes an instance holds is its **root count**.
- The `Component` node keeps its `id` and `uiId`; the uiId seeds the instance's node id base.
  The roots are laid out, hit-tested and exposed to accessibility as children of the caller's
  parent, and a `::part()` on a root matches against the caller's component host.

## 4. What codegen rejects

`TESSERA_CODEGEN_UNSUPPORTED` (V1, ADR-133): a multi-root instance with a `condition` or `loop`, or
with `automationId`, a `useRef` target or `onSizeChange`; and an instance whose root count can
change (a conditional or list root, directly or through a nested multi-root instance) used as slot
content or inside a list template. The preview builds the same trees as codegen and does not
re-check these forms.

None of this applies to a component whose roots carry mutually exclusive conditions (an early
`return`, a `switch`, a `?:`): it shows at most one root, so its instance has the ordinary host.
