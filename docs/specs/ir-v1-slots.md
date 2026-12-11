# IR v1: named and indexed slots

Normative rules for named slots, indexed slots and slot forwarding in the IR. It extends
[ir-v1.md](ir-v1.md) section 3.4 (component nodes and the `children` slot) and is the IR side of
[ADR-131](../../decisions/ADR-131-named-and-indexed-slots.md); the source forms are in
[jsx-subset-v1-jsx.md](jsx-subset-v1-jsx.md) section 10.4 and the component model in
[component-model-v1.md](component-model-v1.md) section 3. Every field here is additive:
`irVersion` stays `1`, and a module that uses none of them serializes to the same bytes as before.

## 1. Types

| IR type | Source spelling | Meaning |
|---|---|---|
| `element` | `ReactNode`, `ReactElement`, `JSX.Element`, `React.ReactNode`, `React.ReactElement` | A named slot. Read as a value it is the slot's presence (`bool`). |
| `list<element>` | the same spellings with `[]` | An indexed slot: an ordered list of entries, one shown at a time. |

- Both are prop types only. A state, a record member or a binding of either type is
  `TESSERA_IR_SLOT`.
- A slot prop has no `default`: an absent prop is an empty slot (`TESSERA_IR_SLOT` otherwise).
- `children` keeps its own type (`children`); it is the unnamed slot. Writing it as
  `children?: ReactNode` in source still lowers to the `children` type.

## 2. Node fields

| Field | On | Type | Meaning |
|---|---|---|---|
| `name` | `Slot` | string | The `element` or `list<element>` prop this Slot places. Absent: the `children` slot. |
| `index` | `Slot` | Expression (`int`) | Present exactly when `name` is a `list<element>` prop: the entry to show. |
| `slot` | a child of a `Component` node | string | The named slot this child fills. Absent: the `children` slot. |

```json
{ "kind": "Slot", "id": "node::4", "uiId": "...", "name": "panels",
  "index": { "kind": "ref", "id": "prop::active" } }
```

```json
{ "kind": "Component", "id": "node::2", "uiId": "...", "component": "comp::Layout",
  "props": { "header": { "kind": "ref", "id": "state::signedIn" } },
  "children": [ { "kind": "View", "id": "node::3", "uiId": "...", "slot": "header", "children": [] } ] }
```

## 3. Rules

All violations are `TESSERA_IR_SLOT` unless noted.

**In the callee.**

- S1. A `Slot` is a leaf with no props, style, events, text, key or condition.
- S2. A `Slot` without `name` needs a `children` prop; a `Slot` with `name` needs a prop of
  that name typed `element` or `list<element>`.
- S3. A `Slot` of a `list<element>` prop has an `index`, an `int` expression over the callee's
  scope; a `Slot` of any other slot has none.
- S4. Each slot is placed at most once. A `Slot` is not the component root and not inside a `loop`
  template.
- S5. Only a `Slot` carries `name` or `index` (`TESSERA_IR_MALFORMED` on any other node).

**In the caller.**

- C1. A child of a `Component` node with `slot` fills that named slot; the target must declare it.
  A child without `slot` fills `children` (ir-v1 section 3.4). `slot` on a node that is not a
  direct child of a `Component` node is an error.
- C2. Content for a named slot comes with a presence entry in `props` under the slot's name: a
  `bool` literal or a `bool` expression over the caller's scope (the condition of `cond && <X/>`,
  `true` for unconditional content). A literal of another type is an error. A slot with no content
  has no entry, which reads as `false`.
- C3. Each entry of a `list<element>` slot is one child with `slot` set, in source order, without
  `condition` or `loop`. A `props` entry for a `list<element>` prop is an error.
- C4. Slot content nodes belong to the caller: they take `node::` ids in the caller's pre-order
  (children, then item template, then fallback, as for `children` content) and read the caller's
  scope only.

**Forwarding.**

- F1. A `Slot` may appear inside another component's slot content. Its content is the outer
  caller's, moved into the inner instance's slot when the forwarding component builds.
- F2. A `Slot` written directly as a child of a `Component` node (with or without `slot`) has only
  static siblings in that slot: none of them has a `condition` or a `loop`.
- F3. An indexed `Slot` is not slot content of another component.

## 4. Runtime meaning

- A named slot attaches the caller's nodes at the `Slot` position, in order. The presence field
  lets the callee skip a wrapper whose slot is empty.
- An indexed slot owns every entry from build. The entry at `index` is attached at the `Slot`
  position; an index below 0 or past the last entry attaches nothing. A changed index detaches the
  shown entry and attaches the new one in place; a hidden entry keeps its nodes and state (the
  keep-alive rule of ADR-080). No allocation happens on a switch.
- The generated C++ and the design-time preview follow these rules (ADR-131 item 7).
