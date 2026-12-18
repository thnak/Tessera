# ADR-131: Named and indexed slots: element props, `{name}`, `{list[i]}` and slot forwarding

- Status: Implemented
- Date: 2026-12-11
- Area: compiler
- Issues: #1609
- Evidence: [lowering_named_slots_tests.cpp](../tests/unit/lowering_named_slots_tests.cpp), [slot_index_tests.cpp](../tests/unit/slot_index_tests.cpp) and the slot codegen implement named and indexed slots.
- Related: [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base), [ADR-047](ADR-047-component-library-layers-and-design-language.md) (component library), [ADR-058](ADR-058-react-vite-port-compatibility-tiers.md) (React port tiers), [ADR-066](ADR-066-react-core-additions-for-v1.md) (React core coverage), [ADR-080](ADR-080-conditional-instance-keeps-state.md) (a hidden conditional instance keeps its state), [component-model-v1](../docs/specs/component-model-v1.md) section 3, [ir-v1](../docs/specs/ir-v1.md) section 3.4, [ir-v1-slots](../docs/specs/ir-v1-slots.md), [jsx-subset-v1](../docs/specs/jsx-subset-v1-jsx.md) section 10.4, issue [#1609](https://github.com/thnak/Tessera/issues/1609)
- Terms: a **slot** is a position in a callee's tree that the caller fills with nodes it owns; **slot content** is those nodes; **forwarding** is a component placing its own slot inside the slot content of another component; **V1** and **golden** are in the [glossary](../docs/reference/glossary.md).

## Context

A V1 component has one static slot, `children` (ir-v1 section 3.4). component-model-v1 section 3
reserved a `name` on the IR `Slot` node and an `element` prop type for "named slots" without
defining them, and a `Slot` inside another component's slot content was an error. Three library
gaps follow from that (component-library.md section 3.6):

- **Layout** needs four caller-filled regions (header, panel, content, footer).
- **BottomSheetSwitcher** needs one caller-filled panel per sheet and shows only the active one.
- **DropdownMenu** and **MoreMenu** copy the whole markup of `Menu` because they cannot hand their
  `{children}` on to it.

The owner's direction is to accept as much real React as possible. In React, a region is an
element-typed prop (`header: React.ReactNode`), the caller passes JSX as the value
(`<Layout header={<Toolbar />}>`), the callee renders it with `{header}` and tests it with
`{header && ...}`; a switcher takes an array of elements and renders `{panels[active]}`; a wrapper
forwards with `<Menu>{children}</Menu>`. All three are ordinary React, so the TSX surface should be
exactly that, and the compiler should lower each to slots without a runtime element value.

## Decision

1. **An element-typed prop is a named slot.** A prop typed `ReactNode`, `ReactElement`,
   `JSX.Element` (also spelled `React.ReactNode` / `React.ReactElement`) has the IR type
   `element`. It is optional by nature (an absent prop is an empty slot), so `?` is accepted and a
   default value is `TESSERA_IR_SLOT`. `children` may also be typed `ReactNode`; it stays the
   unnamed slot (`children` type), and with that spelling `children?` is accepted.
2. **The callee places it with `{name}`.** `{header}` as a child lowers to a `Slot` node with
   `name: "header"`. Each slot is placed at most once. Read as a value (`{header && <View>...}`,
   `header ? a : b`, `!header`) an element prop is its **presence**, a `bool`: true when the
   caller passed content. The generated field is that `bool`, written by the caller like any value
   prop, so a callee re-evaluates the conditions that read it through the ordinary dirty bit
   ([ADR-056](ADR-056-update-dependency-masks-and-scheduled-children.md)). This is what lets Layout draw no band for an absent region.
3. **The caller fills it with JSX.** `header={<X />}`, `header={<>...</>}`, `header={cond && <X />}`,
   `header={c ? <A /> : <B />}` and `header={c ? <A /> : null}` lower to children of the
   `Component` node that carry `slot: "header"`, lowered in the caller's pre-order like the
   `children` content, and to a presence prop (`true`, or the condition). `null`, `false` and
   `undefined` pass nothing. The content belongs to the caller exactly as `children` content does:
   it reads the caller's state, its handlers stay in the caller, and the caller's walk attaches a
   conditional entry in place inside the callee (the #1171 path, now one walk per slot).
4. **Indexed slots are an element list read by index.** A prop typed `ReactNode[]` (any spelling
   above) has the IR type `list<element>`. The caller passes an array literal of JSX elements,
   `panels={[<A />, <B />]}`; each element is one entry (children with `slot: "panels"`, in array
   order; an entry is one element, not a conditional or a fragment). The callee renders
   `{panels[expr]}`, which lowers to a `Slot` with `name: "panels"` and an `index` expression of
   type `int`. Every entry is built once with its owner; only the entry at the index is attached,
   and a changed index detaches one and attaches the other in place, without rebuilding. An index
   outside the list shows nothing, which is what `undefined` renders in React. A hidden entry keeps
   its state, the keep-alive rule of ADR-080, where React would unmount it; that difference is
   intended (a switcher keeps the half-filled step) and documented in the spec.
5. **Forwarding is allowed.** A `Slot` may sit inside another component's slot content:
   `<Menu>{children}</Menu>`, `<Card><View>{children}</View></Card>`, and
   `<Card header={header}>` (an own element prop passed on, which forwards the content and the
   presence). The forwarded nodes are the outermost caller's; the forwarding component moves them
   into the inner component's slot list at build. A forwarded `Slot` written directly as a child of
   the inner component element has static siblings in that slot (no conditional or list beside
   it), so its position inside the inner slot is a constant offset; the generated slot accessors
   then delegate to the inner instance. An indexed slot is not forwarded in V1
   (`TESSERA_IR_SLOT`).
6. **Additive IR, `irVersion` stays 1.** `Node` gains `name` (a `Slot`'s slot), `slot` (the slot a
   `Component` child fills) and `index` (an indexed `Slot`); types gain `element` and
   `list<element>`. A module without them writes the bytes it wrote before, so every existing golden
   is unchanged. The rules are in [ir-v1-slots](../docs/specs/ir-v1-slots.md); every violation is
   `TESSERA_IR_SLOT` (no new code).
7. **Generated C++.** A callee with named or indexed slots gets one `build` parameter per slot, in
   declaration order after the `children` vector, each a `std::vector<std::unique_ptr<Node>>` built
   by the caller; the position accessors (`slot_<name>_parent()`, `slot_<name>_index()`,
   `set_slot_<name>_count()`) exist only when a caller needs them, exactly as the `children` ones do
   (#1171). An indexed slot keeps its entries in a vector allocated at build; switching moves
   ownership and allocates nothing.

## How the next slices fit

- **Multi-root library components (#1386).** Slot content is already a list of roots, and every
  position count is a count, not 1. A callee that returns a fragment contributes its N roots where a
  one-root callee contributes one, so a multi-root component placed in a named slot, in an indexed
  entry or forwarded needs no change to this model: the caller's walk advances by the instance's
  root count instead of 1. An indexed entry stays "one element", which may be a multi-root instance.
- **List indexing (#1610).** `a[i]` on a value list is the same source syntax as `panels[i]`; the
  lowering dispatches on the receiver's declared type, so `list<element>` lowers to an indexed
  `Slot` and every other list to the indexing expression. `panels.length` can come with #1610 as the
  entry count without changing this decision.

## Consequences

- Layout and BottomSheetSwitcher are built in `tessera-ui`; DropdownMenu and MoreMenu forward their
  children into `Menu` instead of repeating its markup.
- A caller can only pass JSX (or nothing) to an element prop. A string or number as `ReactNode` is
  not accepted in V1 (`TESSERA_IR_SLOT` when the callee's props are known); wrap it in `<Text>`.
- The design-time preview builds named and indexed slots and forwarded content with the same
  rules, so a preview tree is still the tree the native build makes.

## Alternatives rejected

- **Children with a `slot="header"` attribute** (web components). Not React; a port would rewrite
  every region prop.
- **A runtime element value** (`ReactNode` as data). Needs a node factory at run time and an element
  lifetime rule; slots keep content compiled and owned by the caller.
- **Render props** (`header={() => <X />}`). Functions as values are outside V1 (ADR-128).
- **`Children.toArray(children)[i]` for the switcher.** Real React, but it indexes the flattened
  children, which conditionals and fragments renumber; an explicit element list is stable and is the
  idiom React documentation uses for this case.
