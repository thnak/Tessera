# Compiler: per-branch and per-item instance state

Status: implemented (issue #231). This is the part of the C++ codegen design
([`compiler.md`](compiler.md) section 11) that decides where a **component instance** lives when it
is not a fixed child of the generated struct: one instance per conditional branch, and one instance
per keyed list item. It also gives the keyed-list item record the per-item presence slots that the
future `AnimatePresence` state machine of [`element-transitions-v1.md`](../specs/element-transitions-v1.md)
section 3 needs, so that work does not have to redesign the list table again.

The form of a JSX component instance is an ordinary IR `Component` node (ir-v1 section 3.4); the IR
already carries `condition` and `loop` on every node, so this slice adds **no IR field** and no
validation change. What changes is only where codegen puts the generated instance object.

## 1. The model in one paragraph

Every generated component instance is one object of the callee's generated struct. A **fixed child**
is a member of the caller's struct (unchanged: `Card child_2_;`). A **conditional instance** keeps
that member, and the *host node* it built moves between a branch slot and its source position, so the
instance (state, effects, refs, bindings) survives every toggle. A **list item** owns its instances
inside the keyed item record (`struct Item_<n>`), one `std::unique_ptr<Callee>` per `Component` node
in the template subtree; the record also owns the item's nodes, its per-item conditional branch
slots, its dynamic-group parent pointers and its per-item prop guard hashes. Because the whole
record is what moves during keyed reconciliation, an item's instances, their state and their nodes
stay together and follow the key across reorder.

## 2. Conditional instance (fixed child, branch slot)

Lowering already emits a conditional child as a sibling node carrying `condition`, and codegen builds
every branch subtree once in `build()` into `branch_<n>_owned_` and attaches/detaches it in
`apply_children_<p>()` (compiler.md section 11). A `Component` node joins that path unchanged:

- `build()` creates the host node and the instance object, calls the callee's `build(host)`, and
  stores the host node in the branch slot instead of attaching it (the plan already records the child
  as `DynamicChildKind::Conditional`);
- `apply_children_<p>()` attaches/detaches the host node at its source position by hash-guarded
  condition, exactly like an element branch;
- the instance is built, mounted, updated and unmounted **once**, independent of presence. A hidden
  instance therefore keeps its state, and showing it again reattaches the same nodes with the same
  `NodeId`s. That continues the engine's existing branch-slot rule ("a detached branch stays alive in
  its slot and keeps its stable `node::N` id"); it is deliberately **not** React's destroy-on-false,
  which the presence state machine of element-transitions-v1 section 3.2 replaces with an explicit
  `Exiting` state.

### 2.1 Lazy branch: built on the first show (ADR-087 slice 6)

React mounts a conditional's subtree when its condition first holds, so a branch the program never
shows costs nothing. Codegen does the same for the conditional instances that are safe to build late
(`mark_lazy_branches`): the host node, the slot content, the callee's `build()` and its prop
assignments move out of `build()` into a generated `build_branch_<n>()`, which `apply_children_<p>()`
calls the first time the condition holds, just before it attaches the host. From then on the branch is
the keep-alive branch of section 2.

- **Eligible**: a conditional `Component` node with no slot children, outside a list template, whose
  callee has no behaviors, form role, size observation or context it reads. A callee that uses
  services is eligible (the late mount hands it the owner's kept context). A direct slot-content
  conditional `Component` of a caller (a slot-host branch, e.g. a leaf route in a layout's
  slot content) is eligible the same way when its group is not a list-item template: the caller's
  `build_branch_<n>()` builds the host node and instance, and the slot-host walk builds it before
  attaching inside the callee's Slot parent. Anything
  else stays eager; nothing is rejected, except a `lazy` component (ADR-121), whose ineligibility is the named error
  `TESSERA_LAZY_INELIGIBLE` with the reason, because `lazy` is a commitment to build late. The decision is
  `mark_lazy_branches` (`emit_lazy_branches.cpp`); the reasons are slot children, repeated by a list,
  inside a list item, inside slot content of a list item, a behavior, a form role, size observation, a
  context or environment read, and a bare element branch (a conditional child that is not a `Component`
  node, e.g. a route whose `element` is a bare `<View>`; the mark reaches it through the node itself).
  `mount="eager"` opts out explicitly, for a bare branch as for an instance. Route elements lower
  through the router shim to conditional branches (`tesseraRoutePattern === "/p" && <X />`), so the
  same eligibility decides them: an eligible lazy route element builds on first show, `mount="idle"`
  on its element also builds it from the owner's idle hook (`idle_build()`), a lazy leaf in a layout's
  slot content builds the same way, and a lazy layout route (slot children) is
  `TESSERA_LAZY_INELIGIBLE`. Per-route static data registration (ADR-121 decision 4) is not built:
  ADR-120 tables still install at start-up. Tests: `shim_router_lazy`, `codegen_lazy`,
  `codegen_instances`, `codegen_slot_runtime`, `lowering_pending`.
- `build_branch_<n>()` first pushes the instance's props (every value evaluated, no dirty gate: the
  owner's cells may have been consumed while the branch was unbuilt), builds the instance, then joins
  the owner's lifecycle the way a late list item does: it mounts when `mounted_` is set and attaches to
  `scheduler_` when the owner has one. The owner's `mount`/`unmount`/`attach_scheduler`/
  `detach_scheduler` skip a branch with `branch_<n>_built_` false, and `apply_props()` skips its prop
  pushes until it is built, so no pass touches an instance that has no nodes.
- What a program can observe: the callee's effects and `useObservable` subscriptions start at the first
  show (React's timing; they started at construction before), its `ref`s and `bind::` members are
  empty until then, and its `node::N` ids do not exist until then.

## 3. Keyed list of instances

`Item_<n>` (emitted in the caller's header, inside `namespace gen`) gains, for every `Component` node
inside that template subtree:

```c++
std::unique_ptr<Row> child_<ordinal>;                   // one instance per item
std::uint64_t child_<ordinal>_prop_<name>_hash = 0;     // per-item prop change guard
bool child_<ordinal>_prop_<name>_bound = false;         // callback prop, bound once
```

`build_item_<n>(item, index, id_slot, out)` creates the host node (item id slot), makes the instance,
calls `out.child_<ordinal>->build(host)`, and mounts it when the caller is already mounted. Slot
content inside a template (`<Row key={i}><Text>{entry}</Text></Row>`, #1176) is built in item mode
and handed over as `build(host, std::move(slot_<ordinal>))`: the nodes belong to the item, so loop
variables read in them land in the item's text sites. A size-observing callee, forms and refs inside a
template are rejected loudly (deferred), matching section 6.

A **virtual item template** (`VirtualList`/`VirtualGrid`, #1219) holds instances the same way: the item
record of the realized window owns them (`virtual_<n>_items_`), `apply_virtual_<n>()` moves a reused
record, and a record that leaves the window is unmounted and detached from the scheduler and the
behavior router before its subtree dies (the shared `emit_item_teardown`). The scheduler and
behavior teardown loops walk the virtual table of such a collection like an eager list's.

A **conditional directly in slot content** (`<Frame>{open && <Text/>}</Frame>`, #1171), for a static
or a per-item instance, is a branch slot of the caller, not an entry of the slot vector. The callee
only reparents the nodes it is given, so it also records where it placed its Slot
(`slot_parent()`/`slot_index()`/`set_slot_count()`, emitted only when some caller in the module
needs them, so other generated bases are unchanged). The caller's walk starts at `slot_index()` and
attaches and detaches the branch inside `slot_parent()`.

A **list directly in slot content** (`<Panel>{names.map(...)}</Panel>`, #1179) is the same shape: the
list node builds nothing in the caller's slot vector, and the slot host's walk calls the list's
`apply_list_<n>(parent, position)` with the callee's `slot_parent()` and a position that starts at
`slot_index()` and advances by `list_<n>_count_`.

A **conditional component instance directly in slot content** (`<Frame>{open && <Row />}</Frame>`,
#1162) is the same branch slot with the instance as the branch: the instance is built and mounted
once in the caller, its host node is stored in the caller's `branch_<n>_owned_` instead of the slot
vector, and the slot walk attaches and detaches that host inside `slot_parent()` at the Slot index.
When the branch is eligible for lazy building (ADR-121 decision 5), its host node, instance build and
first prop push live in the caller's `build_branch_<n>()` instead of `build()`, and the same slot walk
calls it on the first show (or the owner's idle hook) before attaching. A ternary pair in slot content
is two such branches (`cond` and `!cond`); a named slot's conditional
and list content walk the same way under the callee's per-slot position accessors. Still rejected by
name, because they have no slot position to attach at: a conditional or looped `Slot` node itself, a
multi-root callee whose root is a `Slot` (ADR-133 M4), a conditional list template
(`cond && items.map(...)`), and a lazy slot-host branch inside a list-item template
(`pending-ui-v1.md` section 7).

A **list directly in a per-item instance's slot** (`<Frame>{tags.map(...)}</Frame>` inside an
outer `.map`, #1191) is an inner list (section 6): the host's per-item walk reconciles it inside
`slot_parent()` at the Slot position, beside the other slot siblings.

When the callee's **Slot has conditional or list siblings** (#1180), its index and node count move at
run time. The callee's own walk then records `slot_index_ = position` where it reaches the Slot and
advances by `slot_count_` (the static slot vector size at build time) instead of by one, which also
fixes the older miscount for a conditional sibling after a static Slot. After its own walk the
caller stores `position - slot_start` through `set_slot_count()`. Positions are indices into the
live child vector, so each attach lands correctly whichever walk runs first in a flush: an insertion
before a sibling shifts it, and a detach is by node pointer.

`apply_item_<n>(slot, item, index)` is the per-item content pass. It now (1) applies the per-item
props hash-guarded (`force` on the first pass for a new item), and (2) runs the per-item conditional
child walks (section 4) before the text pass. `update()` calls each live item instance's `update()`
after the fixed-child updates; `mount()`/`unmount()` mount/unmount the live item instances, and an
item created or removed at run time mounts/unmounts its instance at that moment; the parent stores
the `UpdateScheduler*` from `attach_scheduler()` so a late-created instance attaches immediately.

Reconciliation is unchanged: the key list is hashed first (`order_hash_`), a changed list moves the
item records through the table, matching new keys against the previous key strings. A matched record
carries its `unique_ptr` instances, so **state survives reorder**; a new key builds a fresh record; a
removed key unmounts its instances and **parks** the record (its nodes, instances and state) in a
bounded per-list table, `ParkedRows` ([ADR-095](../../decisions/ADR-095-park-removed-list-rows.md)):
the key's return re-attaches the record and mounts its instances again, and the oldest parked record
is destroyed past `max(512, peak live rows)` or after 256 reconcile passes (ADR-095 Amendment 1). Ids: node ids keep the
existing `template id + id_slot * kItemIdStride` scheme (a reused item keeps its slot, an inserted
one takes a free slot), and the automation identity stays the item's `(template uiId, item key)`:
item nodes carry the template's `automationId`/`uiId`, and a numeric item key is also published as
`Node::set_item_key()` on the item root so the automation layer can address one live instance
(automation-ids-v1 section 1; a string key is matched by the generated key table, which is what the
keyed reuse and the presence table key on).

**Callbacks that read the loop (#1196).** A per-item instance's callback prop (`onSelect={() =>
setSel(i + 1)}`) may read the template's item and index. The IR handler lists them in `captures`;
the generated method takes them as leading parameters (`handler_N(const std::string& item, int i,
...)`), and the lambda that binds the callback holds by-value init-captures of the item's current
values. The lambda is built with the item and rebound by `apply_item_<n>` whenever the hash of the
captured values (guard member `prop_guard_member(ordinal, prop)` in `Item_<n>`) changes, so a
reorder or a changed item never leaves a stale index. An unchanged item rebinds nothing and
allocates nothing. The preview records the same values per callback when the instance is built
(`SceneInstanceFrame::callback_captures`) and binds them while the handler runs. A record item
(`list<Note>`, `onOpen={() => open(n.id)}`, #1239) has no printable form, so the hash covers each
scalar and string field of the record (nested records, lists and optionals are not tracked); the
lambda still copies the whole record.

**Scene events that read the loop (#1199).** A scene event on a template node (`<View key={i}
onClick={() => select(i)}>`) has no lambda to hold the values: its adapter is a free function
installed by `Node::bind_event` with a `void*` context. The item record (`Item_<n>`) therefore owns
one adapter object per capturing handler (`HandlerCapture_<template>_<slot>`, a `unique_ptr` so its
address is stable when a keyed reconcile moves the record), holding the component pointer and one
value per captured name. `bind_event` gets that object's address, so a click on any realized row
reaches *that row's* values; the static adapter forwards them as the handler's leading parameters,
exactly as the callback-prop lambda does. `apply_item_<n>` refreshes the stored values from the
item's current loop values (guarded, so an unchanged item copies nothing), which is what makes a
list that shifts under the same keys reach the right values. The preview binds the same values from
the build scope when it records the node's handler (`SceneEventHandler::captures`). Nothing is
allocated per event: the adapter object is created with the item and freed with it.

## 4. Conditional inside a list item

The item record also owns one branch slot per `node::<ordinal>` conditional in its template subtree,
plus one `Node* group_parent_<ordinal>` per dynamic group inside it (the item's own copies of the
component-level `branch_<n>_*` / `children_parent_<p>_` members):

```c++
std::unique_ptr<tessera::ui::Node> branch_<ordinal>_owned;
tessera::ui::Node* branch_<ordinal>_node = nullptr;
std::uint64_t branch_<ordinal>_hash = 0;
bool branch_<ordinal>_set = false;
bool branch_<ordinal>_present = false;
tessera::ui::Node* group_parent_<ordinal> = nullptr;
```

`build_item_<n>` fills `group_parent_<ordinal>` for every element inside the item that owns dynamic
children, and builds each conditional branch subtree into its slot (the same `emit_node` emitter, in
"item mode": branch slots and group parents resolve to `out.` fields instead of `this->` members).
`apply_item_<n>` runs the same deterministic position walk as `apply_children_<p>()` — a static child
advances the position, a present branch advances it after `insert_child`, an inner list advances it
by its count — using the item's slots, so a branch lands at its source position inside the item and
an unchanged condition touches no node. The condition may contain a component instance (its
`unique_ptr` lives in the same record), which is the "conditional inside a keyed list of components"
case: state belongs to the item and survives both the branch toggle and a reorder.

## 5. Presence (`AnimatePresence`, ADR-139, built in #1808)

The item record carries the per-item presence slot (`Item_<n>::presence` for a keyed list, and
`branch_<k>_presence` for a conditional inside the template). A removed keyed-list item keeps its
record (nodes, instances, state) in the `Exiting_<n>` table `list_<n>_exiting_` while its key
is gone; a key returning during `Exiting` reuses the same row and reverses it to `Present`. The
generated state machine (`tick_presence`, per-item `tick_item_presence_<p>`) owns phases, exit
timeouts (`presenceExitTimeoutMs`/`TESSERA_PRESENCE_TIMEOUT`), the `presenceMaxExiting` cap,
`mode="wait"` hiding and reduced-motion/battery-saver instant paths. Component conditional branches
use the matching `branch_<k>_presence_` slot. Scene-side exit gates (hit testing, focus,
accessibility, automation `presence: "exiting"`, layout pop) live on `NodePresence`; proof is
`tests/golden/codegen/Presence.g.hpp` and `tests/unit/codegen_presence_runtime_tests.cpp`.

## 6. A list inside a list

A `.map` inside a list template is an **inner list**. It is the same keyed list as a top-level one
(section 3), with the same generated `build_item_<n>`, `apply_item_<n>` and `apply_list_<n>`, and two
differences:

- **Ownership.** Its table (`list_<n>_items`/`_hashes`/`_set`/`_keys`/`_count` and the order hash)
  is a set of fields of the outer `Item_<o>` record, one table per outer item. So it moves with the
  outer row on a reorder, stays with a parked outer row, and is destroyed with a removed one. Its
  member functions take that record and the outer loop values as trailing parameters
  (`Item_<o>& tessera_outer, const T& group, std::size_t tessera_outer_index`).
- **No parking.** A removed inner row is unmounted and destroyed; the same key coming back is a new
  row. Parking is the filter cache of a component-level list.

The template sees both callbacks' parameters in text, attributes, keys, conditions, component props,
callback props (#1196) and scene handlers (#1199); the two levels must use different names. Keys are
unique among the rows of one outer item. Node ids carry both levels (`outer_slot * kItemIdStride +
inner_slot * kInnerItemIdStride`, the inner multiplier a wide odd constant so the pair stays
injective). Teardown, revival of a parked outer row, presence exit, lifecycle, scheduler, behavior
and context calls visit the inner rows' component instances through their outer records.

**The source** may be a member of the outer item (`group.items`), a component state or prop list, or
a `filter`/`slice`/`sort` of either that reads the outer item. A derived inner source has no
component-level cache: it is computed once per outer item each time the outer list is updated.

**Cost.** The outer list's read set includes everything its rows read, inner lists included, so an
unrelated state change skips it. When it is updated, each inner list hashes its keys and each row
hashes its content, as a flat list of the same number of rows does: nothing is allocated (except a
derived source's vector) and no node is written for a row that did not change; an unchanged key list
moves no node.

**Windowing.** An inner list is never windowed. The outer list may be: the eligibility pass looks
through the inner rows too, so rows whose components keep state keep the outer list whole. A
`VirtualList` item template may hold an inner list; recycling a row releases its inner rows.

**Preview.** `tools/codegen/scene_build_children.cpp` builds both levels with both parameters bound.
As for one level, the preview keys instance state by position, not by key.

### 6.1 Still rejected loudly (`TESSERA_CODEGEN_UNSUPPORTED`)

A third list level (lowering: `TESSERA_IR_UNSUPPORTED`), presence on or inside an inner list, an
explicit windowing mark on an inner loop, a `CustomElement` inside an inner list, a virtual
collection inside a list template, inner callback parameters that reuse an outer name, a `useRef`
target, text field, `Markdown` or media node inside a template, a size-observing (`onSizeChange`) or
form-bound (`Form`/`Field`) callee inside a template, and a conditional list node directly in a
`Component`'s tree position. Move such content into its own component, or out of the list.

## 8. Binding read sets (ADR-056 slice 1)

[ADR-056](../../decisions/ADR-056-update-dependency-masks-and-scheduled-children.md) gives every
binding a compile-time dependency set. `analyze_binding_reads` (`src/compiler/codegen/src/binding_reads.*`)
computes it: one entry per dynamic binding of a component, `(kind, pre-order ordinal, name)` mapped to
the sorted cell ids (`state::`, `prop::`, `anim::`, `env::`) it reads. It is a pure IR analysis and
changes no emitted code; slice 2 turns each entry into a mask bit.

| Kind | Binding | Name |
|---|---|---|
| `Text` | a node's paint text, including a controlled input's `value`/`defaultValue` | none |
| `Metadata` | `id`, `className`, `role`, `aria-*` | the prop |
| `Style` | one inline style entry | the property |
| `Condition` | a conditional child's `condition` | none |
| `ListSource` | the list a loop or virtual collection repeats over | none |
| `ListItem` | everything the per-item content reads: the list cell plus every other cell the template names | none |
| `InstanceProp` | a prop passed to a component instance (this is also the form state: `Form`/`Field` are instances) | the prop |
| `Attribute` | any other prop of a node | the prop |
| `Effect` | an effect's deps (ordinal is its index in `effects`) | the effect id |

**Rules.** A reference to a loop item or index (or a field of one) reads nothing, because the list
template's own binding carries the list cell. A dotted field of a cell reads its base cell. A `ref::`
node ref is assigned once at mount and is not a reactive input. A call to one of the pure functions the
expression emitter knows reads what its arguments read.

**Conservative default.** Anything the analysis cannot see through reads *every* declared cell, and
the entry says so (`all`): an unknown call target, a reference that is neither a loop local nor a
declared cell, a missing operand, an effect dep that is not a declared cell. A missed dependency would
be a stale UI; an extra one is a re-run the hash gate already absorbs, so the failure direction is
"re-run too much". A binding whose expression is a literal is present with an empty set.

## 9. The dirty mask (ADR-056 slice 2)

Slice 1's read sets become masks. Every component gets one bit per declared cell (state, animated value,
prop; sorted by IR id, so a cell's bit is its index in `declared_cells`), one extra "everything" bit that every binding mask carries (so a first build or a hand `update()` reaches a binding that reads no cell), and one `DirtyMask<N>` member,
`dirty_` (`include/tessera/ui/scene/dirty_mask.hpp`: one `uint64_t` word up to 64 bits, an array of
words above, same generated shape). Emitted shape:

- `static constexpr std::size_t kBit_<member>` per cell, public, so an owner can mark a child's prop.
- `kDirty_<kind>_<ordinal>[_<name>]` per gated binding: `text`, `meta`, `style`, `cond`, `list`
  (the whole per-item content of a list template, so it also covers the list source), `prop` (an
  instance prop). Each is `DirtyMask<N>::of({bits...})` in the base's detail namespace.
- A setter sets its bit and schedules; a handler's `set`/`anim.set` action sets the bit
  unconditionally (a controlled input whose state is unchanged must still snap back); an animated
  tick or the reduced-motion hook sets the bit of the value that moved.
- `apply_state()` snapshots `dirty_`, evaluates each binding only when `dirty_.intersects(kDirty_...)`,
  and at the end clears only the snapshot, so a setter fired during the pass survives for the next one.
  The hash gate is unchanged and stays the second filter.
- `update()` is the hand call: `mark_all_dirty(); flush_update();`. The scheduler ticket runs
  `flush_update()` (effects, then `apply_state()` over the dirty cells). A fresh component starts with
  every bit set, so `build()` evaluates everything.
- `apply_props()` re-evaluates an instance prop only when a cell it reads is dirty, and a written prop
  calls `child.note_dirty(Child::kBit_prop_<name>_)`. Per-item props do the same through the item
  record. A record-valued prop owns one bit per leaf member in the child's base (ADR-103,
  `cell_bit_ids`), never an aggregate `kBit_prop_<name>_` bit, so both paths note every leaf; the
  per-item refresh compares with `==` and notes/schedules only on a change (issue #1701).

Not gated, on purpose: effects (`update_effects()` hashes their deps itself), the controlled-input
editor sync, form field refresh (the form controller is not a cell; a changed field value marks the
Field instance `mark_all_dirty()`), a binding the table does not record, and the virtual-collection
item passes (scroll-driven, not state-driven).

**Children are scheduled, not called (slice 3).** `flush_update()` no longer calls `update()` on static
or per-item instances. A written instance prop emits `child.note_dirty(Child::kBit_prop_x_);
child.schedule_update();` (per item: through the item record), a field refresh of a form marks the
Field `mark_all_dirty()` and schedules it, and `UpdateScheduler` runs a ticket marked from a running
update in the same pass when it is later in attach order. A list-literal prop (`notes={[entry]}`) is
hash-guarded per item so an unchanged item schedules nothing. `mount()`/`unmount()` still cascade.

Test seam: with `TESSERA_BINDING_TRACE` defined before the generated header is included, each gated
binding calls `TESSERA_BINDING_RAN(this, "text:2")` when it re-evaluates. `codegen_mask_runtime` uses it
over the committed `mask/Probe.g.hpp` (fixture `tests/unit/codegen_mask_module.hpp`).

## 7. Tests

- `codegen_nested_list_runtime_tests` (TSX fixture in `tests/unit/codegen_base/nested_list/`):
  reorder, insert and delete at both levels on the mounted page, state and node identity, handlers
  and callback props reading both parameters, what an update repaints, a filtered inner source, and
  inner lists under windowed, virtual and presence lists. `codegen_nested_list_diagnostics_tests`
  pins the refusals.
- `codegen_instances_tests` (IR fixture in `tests/unit/codegen_instances_fixture.hpp`): emission of
  the item-record instance fields, the per-item props and presence slots, the lifecycle/scheduler
  propagation, and the `--write` goldens under `tests/golden/codegen/instances/`.
- `codegen_instances_runtime_tests`: the stored goldens compiled into
  `tessera_codegen_instances_sample` — a keyed list of component instances (one instance per item,
  state survives a reorder, a removed key unmounts its instance), a conditional instance (same host
  node across toggles, state kept), a conditional inside a list item (per-item presence, numeric item
  key), a list-typed prop mapped inside the callee, and the owner lifecycle.
- `codegen_composition_tests` keeps the fixed-child composition goldens and now accepts a conditional
  instance instead of rejecting it.
- `codegen_binding_reads_tests` (hand-built IR): per binding kind the read set is exactly the named
  cells, a literal reads nothing, an unrecognized expression reads all; plus a coverage check that every
  text, metadata, conditional, list and effect binding the collectors produce for the committed fixtures
  has an entry.
