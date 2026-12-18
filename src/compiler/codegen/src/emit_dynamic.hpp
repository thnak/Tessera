// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"
#include "emit_custom_elements.hpp"
#include "emit_dirty.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// IR -> generated C++ for the two dynamic child forms (docs/design/compiler.md section 11):
//
// - a conditional child is a sibling node carrying `condition`; lowering emits one branch per
//   possible child (a ternary emits two complementary branches), so codegen builds every branch
//   subtree once in build() and apply_state() attaches/detaches the present one at its source
//   position;
// - a list template is one node carrying `loop` plus `key`; codegen generates a per-item builder,
//   a bounded item table keyed by the lowered key expression, and a per-item content pass.
namespace tessera::compiler::codegen::internal {

// How one child of a parent participates in the generated child-set update.
// `IndexedSlot` is a callee's `{list[i]}` position (ADR-131): it shows at most one entry, chosen
// by its index expression, so it advances the walk by one or zero. `Roots` is an instance of a
// multi-root component whose root count can change (ADR-133): the walk re-places its roots and
// advances by its live count.
enum class DynamicChildKind : std::uint8_t { Static, Conditional, List, IndexedSlot, Roots };

struct DynamicChild {
    DynamicChildKind kind = DynamicChildKind::Static;
    unsigned ordinal = 0;           // the child's pre-order ordinal
    const ir::Node* node = nullptr; // the IR child (nullptr for Static entries)
    // A Static entry that is the callee's `Slot`: it advances the walk by the live number of slot
    // nodes, not by one (#1180).
    bool slot = false;
    // ADR-131: for a `Slot` entry the slot it places, for an entry of a slot host the callee slot
    // it fills ("" is `children`). A slot host walks each slot in its own block.
    std::string slot_name;
    // A conditional component instance built by `build_branch_<ordinal>()` on the first show.
    bool lazy = false;
    // `mount="idle"`: the branch is also built by the owner's idle hook once the scene is quiet.
    bool idle = false;
    // An `Overlay` (ADR-081): it attaches nothing to its parent, so it does not advance the walk.
    bool detached = false;
    // The nodes a Static entry puts in the parent: 1, or the fixed root count of a multi-root
    // instance (ADR-133).
    std::size_t roots = 1;
    // ADR-139: the enclosing `<AnimatePresence>` group of a conditional child (0: no presence).
    unsigned presence_group = 0;
};

// One `<AnimatePresence>`-controlled sibling set (ADR-139). Consecutive conditional children of
// one parent with a `presence` field share a group for mode="wait" sequencing and the
// `presenceMaxExiting` cap; a keyed list with presence gets its own group for the cap and exiting
// row table. `template_ordinal` is non-zero for a conditional group inside a list item, whose
// state lives in the item record.
struct PresenceGroup {
    unsigned id = 0;
    unsigned parent_ordinal = 0;
    unsigned template_ordinal = 0;
    unsigned list_ordinal = 0; // non-zero for a presence-controlled keyed list
    bool wait = false;
    std::vector<unsigned> children; // conditional branch ordinals in source order
};

// A parent node whose child set is dynamic. `children` lists every child in IR order so the
// generated update walk can compute deterministic sibling positions: a static child always advances
// the position, a conditional branch advances it only while present, and a list advances it by its
// generated item count.
struct DynamicGroup {
    unsigned parent_ordinal = 0;
    // Issue #1191: this slot host's content carries a retained inner list; its List entry
    // reconciles per outer item over the inner table in that item's record.
    bool slot_list = false;
    std::vector<DynamicChild> children;
    // Non-zero when the group's parent is inside a list template: the walk then runs per item, over
    // the item record's own branch slots and group parent, not over the component's members
    // (docs/design/compiler-node-state.md section 4).
    unsigned template_ordinal = 0;
    // The group's parent is a `Component` instance: its children are the caller's slot content,
    // which the callee reparents, so the walk resolves the live parent and start position through
    // the callee's slot accessors instead of the host node (#1171).
    bool slot_host = false;

    [[nodiscard]] bool in_template() const {
        return template_ordinal != 0;
    }
};

// One interpolated text node inside a list template: the per-item content pass rebuilds it from the
// loop item/index values (the template expressions reference loop locals).
struct ListTextSite {
    unsigned ordinal = 0; // pre-order ordinal of the Text node
    unsigned site = 0;    // index in the template's text list (Item_<ordinal>::texts)
    const ir::Expr* text = nullptr;
    int wrap_mode = -1; // a TextArea's `wrap`: -1 absent, 0 "none", 1 "word" (issue #1252)
};

// One dynamic element metadata value inside a list template (issue #1240): `className`, `id`,
// `role`, an `aria-*` attribute or one inline `style` declaration whose value reads the loop
// item/index. The item record owns the current string; the per-item content pass re-applies it to
// the realized row only when the value actually changed, mirroring the item text machinery.
struct ListMetadataSite {
    unsigned ordinal = 0; // pre-order ordinal of the node that carries the value
    unsigned site = 0;    // index in the template's metadata list (Item_<ordinal>::meta_*[site])
    MetadataField field = MetadataField::ElementId;
    std::string name; // the aria attribute or inline style name; empty for id/className/role
    const ir::Expr* value = nullptr;
};

// One collection-level event target of a virtual collection (`onScroll`, `onEndReached`). Both
// targets are generated member functions: an inline handler's `handler_<n>` or a `bind::` region.
struct VirtualEventTarget {
    bool present = false;
    std::string member;   // generated member function name
    bool payload = false; // the target takes the scene `ScrollEventInfo` payload
};

// The collection-level events a virtual collection declares (virtualization-v1.md section 10).
// They are driven by the generated `scroll_virtual_<n>` entry point, not by a scene `EventType`:
// the scene has no scroll event type yet, and the collection owns the scroll offset.
struct VirtualEventWiring {
    VirtualEventTarget on_scroll;
    VirtualEventTarget on_end_reached;
};

// One numeric geometry input of a virtual collection (virtualization-v1.md section 10). `cpp` is
// the emitted C++ expression: a literal such as `32.0`, or `static_cast<double>(<member>)` for a
// value `update_virtual_geometry_<n>()` re-evaluates from a state/prop cell.
struct VirtualGeometryValue {
    bool present = false; // the collection declares this input
    bool literal = false; // a number literal (compile-time; never re-evaluated)
    double literal_value = 0.0;
    std::string cpp;
};

// One structural geometry input (`orientation`, `columns`, `overscan`, `columnWidth`). A literal is
// emitted as a `static constexpr` member, byte-identical to the literal-only emission; a component
// prop reference makes it a mutable member that `scroll_virtual_<n>()` refreshes from the generated
// props field at sync time (virtualization-v1.md section 10).
struct VirtualOption {
    bool prop_driven = false; // the value comes from a `props.<name>` reference
    std::string cpp;          // generated props member expression when prop-driven
};

// The geometry of one virtual collection, resolved once by the plan walk: the values the generated
// `ItemGeometry` seeds from plus the rule that says whether a change invalidates measurements.
struct VirtualGeometrySpec {
    bool grid = false;
    bool horizontal = false;           // literal main axis: x instead of y
    VirtualGeometryValue fixed_extent; // list `itemSize` / grid `rowHeight` (absent means variable)
    VirtualGeometryValue estimate;     // effective estimate for unmeasured items
    VirtualGeometryValue gap;          // inter-item main-axis gap
    std::int64_t columns = 0;          // literal grid columns; 0 means column-width mode
    double overscan = 200.0;           // literal main-axis overscan distance
    double column_width = 0.0;         // literal grid column extent (column-width mode)
    VirtualOption orientation_source;  // prop-driven orientation (empty for a literal)
    VirtualOption columns_source;      // prop-driven grid column count
    VirtualOption overscan_source;     // prop-driven overscan distance
    VirtualOption column_width_source; // prop-driven grid column extent
    // A declared fixed extent seeds the effective estimate only when no `estimateSize` overrides
    // it, so only then does changing it invalidate the recorded measurements.
    bool fixed_seeds_estimate = false;
};

struct ListTemplate {
    unsigned ordinal = 0;           // the template node's pre-order ordinal
    unsigned subtree_end = 0;       // one past the last ordinal of the template subtree
    unsigned parent_ordinal = 0;    // the owning group's parent ordinal
    bool is_virtual = false;        // a VirtualList/VirtualGrid item template (ir-v1 section 3.5)
    unsigned container_ordinal = 0; // the collection node's ordinal when `is_virtual`
    const ir::Node* node = nullptr;
    const ir::Node* container = nullptr; // the collection node when `is_virtual`
    std::string item;                    // loop item local name
    std::string index;                   // loop index local name (empty when the callback has none)
    std::string element_type; // IR element type of the source list (`string`, `int`, ...)
    std::string element_cpp;  // C++ element type (`std::string`, `int`, ...)
    std::vector<ListTextSite> text_sites;
    // Dynamic element metadata of this template's rows (issue #1240): the per-item content pass
    // re-applies a value only when the shared item hash notices a change and the value itself
    // changed.
    std::vector<ListMetadataSite> metadata_sites;
    // Ordinals of the `Component` nodes in this template subtree: one owned instance per item
    // (docs/design/compiler-node-state.md section 3).
    std::vector<unsigned> instance_ordinals;
    // ADR-139: this keyed-list template carries `presence` (exiting rows stay until their exit
    // animations finish). `presence_group` names its PresenceGroup entry.
    bool presence = false;
    unsigned presence_group = 0;
    // Issue #1191: a list directly in the slot content of a per-item instance of this template.
    // Its table lives inside this template's `Item_<n>` record (one table per outer item, the same
    // ownership the callee instance and its branch slots have) instead of on the component struct,
    // with its own `Item_<inner>` record. Exactly one level: an inner list inside such a list is
    // still rejected (#1191). `slot_lists` holds the inner templates; `slot_host_ordinal` is the
    // per-item instance whose slot the list fills (its `slot_parent()`/`slot_index()` anchor the
    // walk), and `slot_name` the slot it fills ("" is `children`, ADR-131).
    std::vector<unsigned> slot_lists;
    unsigned slot_host_ordinal = 0;
    std::string slot_name;
    VirtualEventWiring events;    // collection-level events (virtual collections only)
    VirtualGeometrySpec geometry; // resolved geometry inputs (virtual collections only)
};

// One `Suspense` boundary of the component (ADR-067 item 2, spike #661). The boundary is a static
// node: it owns no scene node, and the generated component owns both subtrees. `fallback_ordinal`
// is the pre-order ordinal of the fallback subtree's root, which the plan walk visits right after
// the boundary's children so every later ordinal stays aligned with the other collectors.
struct SuspenseSite {
    unsigned ordinal = 0;          // the Suspense node's pre-order ordinal
    unsigned fallback_ordinal = 0; // the fallback subtree root's ordinal
    unsigned fallback_end = 0;     // one past the last ordinal of the fallback subtree
    unsigned read_count = 0;       // suspending reads the boundary covers
};

// One `<Overlay>` element (ADR-081). Like a Suspense boundary it owns no scene node; its one child
// subtree is owned by the generated component and mounted into the host while `open` holds.
struct OverlaySite {
    unsigned ordinal = 0;           // the Overlay node's pre-order ordinal
    const ir::Node* node = nullptr; // the IR node, for its props and events
};

// One `<Stage>` element (ADR-126). Like an Overlay it owns no scene node for its 3D subtree; its
// box is an ordinary node and the Stage3D descendants are data the generated base turns into a
// scene.
struct StageSite {
    unsigned ordinal = 0;           // the Stage node's pre-order ordinal
    unsigned index = 0;             // 0-based among the component's Stage nodes (member names)
    const ir::Node* node = nullptr; // the IR node, for its props and its Stage3D subtree
};

// One `<FlowFigure>` element (ADR-135). Like a Stage it owns no scene node for its data subtree;
// its box is an ordinary node and the `FlowFigureItem` descendants are data the generated base
// compiles into one `figure::CompiledFlowFigure`.
struct FlowFigureSite {
    unsigned ordinal = 0;           // the FlowFigure node's pre-order ordinal
    unsigned index = 0;             // 0-based among the component's FlowFigure nodes (member names)
    const ir::Node* node = nullptr; // the IR node, for its props and its item subtree
};

struct DynamicPlan {
    std::vector<OverlaySite> overlays;          // ascending ordinal
    std::vector<StageSite> stages;              // ascending ordinal
    std::vector<FlowFigureSite> flow_figures;   // ascending ordinal (ADR-135)
    std::vector<DynamicGroup> groups;           // ascending parent ordinal (IR walk order)
    std::vector<ListTemplate> lists;            // ascending template ordinal
    std::vector<SuspenseSite> suspenses;        // ascending boundary ordinal
    std::vector<PresenceGroup> presence_groups; // ADR-139 groups, ascending id
    bool has_presence = false;
    unsigned max_ordinal = 0; // last pre-order ordinal (item ids use max_ordinal + 1)
    bool has_conditionals = false;
    bool has_lists = false;
    bool has_virtual = false; // at least one VirtualList/VirtualGrid item template
    // The dirty mask layout and the binding dependency masks (ADR-056); filled by emit_component.
    DirtyPlan dirty;

    [[nodiscard]] const DynamicGroup* group(unsigned parent_ordinal) const;
    [[nodiscard]] const ListTemplate* list(unsigned ordinal) const;
    // The item template owned by a virtual collection node with `container_ordinal`.
    [[nodiscard]] const ListTemplate* virtual_collection(unsigned container_ordinal) const;
    // ADR-139: the presence group with this id, or nullptr.
    [[nodiscard]] const PresenceGroup* presence_group(unsigned id) const;
    // The kind of `child_ordinal` among the children of `parent_ordinal`.
    [[nodiscard]] DynamicChildKind child_kind(unsigned parent_ordinal,
                                              unsigned child_ordinal) const;
    // True when the conditional branch `child_ordinal` is built on its first show.
    [[nodiscard]] bool lazy_branch(unsigned child_ordinal) const;
    [[nodiscard]] bool has_lazy_branches() const;
    [[nodiscard]] bool has_idle_branches() const;
};

// Marks the conditional component instances that are safe to build on their first show (React
// mounts a branch when its condition first holds). A branch stays eager when its instance has slot
// children, behaviors, services, a form role, size observation or a context it reads, because those
// reach the unbuilt instance from the owner's own passes. Sets `DynamicChild::lazy` and
// `ComponentInstance::lazy`. An instance of a `lazy` component that stays eager is a
// `TESSERA_LAZY_INELIGIBLE` error naming the reason (ADR-121); returns false with `error` set.
[[nodiscard]] bool mark_lazy_branches(const ir::IrModule& module, DynamicPlan& plan,
                                      std::vector<ComponentInstance>& instances,
                                      std::string& error);

// Walks the component tree once, validates the dynamic forms this slice supports, and fills `plan`.
// The ordinal numbering matches emit_node/the other collectors (pre-order over every node, template
// subtrees included). Unsupported forms are reported as TESSERA_CODEGEN_UNSUPPORTED.
//
// `records` is the module's record type table, threaded through so a text, key or condition
// position can resolve a dotted member read into a record-typed cell (#827).
// `module` resolves the component instances, so a multi-root instance counts its roots (ADR-133);
// without it every instance is one node.
[[nodiscard]] bool collect_dynamic_plan(const ir::Component& component,
                                        std::span<const ir::RecordType> records, DynamicPlan& plan,
                                        std::string& error, const ir::IrModule* module = nullptr);

// Header emission: the bounded item cap/item structs (namespace scope, before the component
// struct), the generated members, and the method declarations. `adapters` (when given) lets the
// item structs own their item-scoped scene-event adapters (#1199).
struct EventAdapter;
void emit_dynamic_item_structs(CppWriter& writer, const DynamicPlan& plan,
                               const std::vector<ComponentInstance>& instances,
                               const std::vector<EventAdapter>* adapters = nullptr,
                               std::span<const CustomElementSite> custom_elements = {});
void emit_dynamic_fields(CppWriter& writer, const DynamicPlan& plan);
void emit_dynamic_declarations(CppWriter& writer, const DynamicPlan& plan);

// Generated .cpp file-local helpers: the item-id stride constant and the attach/detach slot
// helpers.
void emit_dynamic_helpers(CppWriter& writer, const DynamicPlan& plan);

struct EventAdapter;

// Emits one `<Name>::apply_children_<p>()` (emit_conditional.cpp): the deterministic attach/detach
// walk over one parent's child slots.
[[nodiscard]] bool emit_apply_children(CppWriter& writer, const ir::Component& component,
                                       std::span<const ir::RecordType> records,
                                       const DynamicPlan& plan, const DynamicGroup& group,
                                       std::string& error);

// Emits `<Name>::apply_item_children_<p>(Item_<n>&, const T&, std::size_t)`: the same walk for a
// dynamic child set inside a list item, over the item record's own branch slots
// (docs/design/compiler-node-state.md section 4).
[[nodiscard]] bool emit_item_apply_children(CppWriter& writer, const ir::Component& component,
                                            std::span<const ir::RecordType> records,
                                            const DynamicPlan& plan, const DynamicGroup& group,
                                            std::string& error);

// Emits build_item_<n>(), apply_item_<n>() and apply_list_<n>() for every list template
// (emit_list.cpp). A virtual item template emits apply_virtual_<n>() instead of apply_list_<n>().
// `emit_apply_item` (the per-item content pass) lives in emit_item_content.cpp so emit_list.cpp
// stays within its line budget.
[[nodiscard]] bool emit_apply_item(CppWriter& writer, const ir::Component& component,
                                   std::span<const ir::RecordType> records, const DynamicPlan& plan,
                                   const ListTemplate& list,
                                   const std::vector<ComponentInstance>& instances,
                                   const std::vector<EventAdapter>& adapters,
                                   std::span<const CustomElementSite> custom_elements,
                                   std::string& error);

// The loop locals of one list template for emitted C++ statements (the item range-for variable and
// the generated index), shared by the item builder and the content pass.
[[nodiscard]] LocalBindings list_locals(const ListTemplate& list, std::string_view index_cpp);

[[nodiscard]] bool emit_list_sources(CppWriter& writer, const ir::Component& component,
                                     const ir::IrModule& module, const DynamicPlan& plan,
                                     const std::vector<EventAdapter>& adapters,
                                     const std::vector<DynamicText>& dynamic_text,
                                     const std::vector<DynamicMetadata>& dynamic_metadata,
                                     const std::vector<ControlledInput>& controlled_inputs,
                                     const std::vector<ComponentInstance>& instances,
                                     std::span<const CustomElementSite> custom_elements,
                                     std::string& error);

// Emits build_item_<n>(), apply_item_<n>(), apply_list_<n>() and apply_children_<p>() for the plan.
[[nodiscard]] bool emit_dynamic_sources(CppWriter& writer, const ir::Component& component,
                                        const ir::IrModule& module, const DynamicPlan& plan,
                                        const std::vector<EventAdapter>& adapters,
                                        const std::vector<DynamicText>& dynamic_text,
                                        const std::vector<DynamicMetadata>& dynamic_metadata,
                                        const std::vector<ControlledInput>& controlled_inputs,
                                        const std::vector<ComponentInstance>& instances,
                                        std::span<const CustomElementSite> custom_elements,
                                        std::string& error);

// Calls `method` on every live per-item component instance of the plan (for example `mount`,
// `update`, `unmount`, `attach_scheduler`). `argument` is appended inside the call parentheses
// (`""` for the parameterless lifecycle methods). `reverse` walks each item table backwards, which
// the teardown paths need (a later item unmounts first).
// `only_behaviors`, when set, skips the instances whose component declares no behavior (the
// attach/refresh/detach_behaviors recursion, issue #1174).
// `mount_context`, when set, makes a "mount" call of an instance that uses services go through
// `tessera::appfw::mount_child` with the owner's kept context (issue #1216).
void emit_item_instance_calls(CppWriter& writer, const DynamicPlan& plan, std::string_view method,
                              std::string_view argument = {}, bool reverse = false,
                              const std::vector<ComponentInstance>* only_behaviors = nullptr,
                              const std::vector<ComponentInstance>* mount_context = nullptr);
// Per-item dispatch of a fired accelerator to the item instances that have behaviors: emits a
// `return true` the moment one handled it (#1217).
void emit_item_instance_dispatch(CppWriter& writer, const DynamicPlan& plan,
                                 std::string_view argument,
                                 const std::vector<ComponentInstance>& instances);

// True when the instance with this ordinal references a component that uses behaviors.
[[nodiscard]] bool instance_has_behaviors(const std::vector<ComponentInstance>& instances,
                                          unsigned ordinal);

// True when the plan owns at least one per-item component instance.
[[nodiscard]] bool plan_has_item_instances(const DynamicPlan& plan);

// Emits the teardown of the item records a reconcile dropped (`tessera_old_items` slots not marked
// in `tessera_reused`): unmount, behavior detach and scheduler detach of their component
// instances before the subtree dies. Shared by the eager and the virtual reconcile; emits nothing
// for a template without component instances.
void emit_item_teardown(CppWriter& writer, const ListTemplate& list,
                        const std::vector<ComponentInstance>& instances);

// True when the list keeps the rows it removed for their key's return (issue #1450): an eager
// keyed list. A windowed or virtual list realizes rows by position and never parks.
[[nodiscard]] bool list_parks_rows(const ListTemplate& list);

// Emits the code that re-attaches a revived row's component instances to the owner, mirroring a
// freshly built item (mount, scheduler, behavior router). `item` names the revived item record.
void emit_item_revive(CppWriter& writer, const ListTemplate& list,
                      const std::vector<ComponentInstance>& instances, const std::string& item);

// The id-slot bookkeeping of a parking list: parked rows keep their slots reserved, and
// `tessera_revived` is the record a hit moves out of the table.
void emit_parked_id_bound(CppWriter& writer, const ListTemplate& list);
void emit_parked_id_used(CppWriter& writer, const ListTemplate& list);

// The `else if` arm of the reuse chain that revives a parked row (nothing for a list that does
// not park).
void emit_item_revive_branch(CppWriter& writer, const ListTemplate& list,
                             const std::vector<ComponentInstance>& instances,
                             const std::string& at_base, bool has_custom_elements = false);

// Emits the loop that parks every item record a reconcile dropped (after emit_item_teardown).
void emit_item_park(CppWriter& writer, const ListTemplate& list,
                    std::span<const CustomElementSite> custom_elements = {});

// ADR-139: true when the component has an `<AnimatePresence>`-controlled dynamic child or list.
[[nodiscard]] bool plan_has_presence(const DynamicPlan& plan);
// True when this parent's dynamic group has a presence-controlled conditional branch.
[[nodiscard]] bool plan_has_presence_children(const DynamicPlan& plan, unsigned parent_ordinal);

// Emits `<Name>::tick_presence(double, bool)` and per-item presence tick helpers
// (emit_presence.cpp).
[[nodiscard]] bool emit_presence_sources(CppWriter& writer, const ir::Component& component,
                                         const DynamicPlan& plan,
                                         const std::vector<ComponentInstance>& instances,
                                         std::span<const CustomElementSite> custom_elements,
                                         std::string& error);

// True when the plan holds a VirtualList/VirtualGrid collection: the component then gets a
// `sync_virtual_lists()` the host's UpdateScheduler calls after layout (issue #1218).
[[nodiscard]] bool plan_has_virtual_lists(const DynamicPlan& plan);

// ADR-087 amendment 1 (emit_window.cpp). A windowed list is an eager keyed list whose loop the
// compiler marked `windowing`; `apply_list_<n>` realizes only a row range of it and
// `sync_windowed_lists()` moves that range after layout.
[[nodiscard]] bool list_is_windowed(const ListTemplate& list);
[[nodiscard]] bool plan_has_windowed_lists(const DynamicPlan& plan);
// The C++ expression `apply_list_<n>` iterates (a derived source is its cached member).
[[nodiscard]] bool list_source_text(const ListTemplate& list, const ir::Component& component,
                                    std::string& out, std::string& error);
void emit_window_members(CppWriter& writer, const ListTemplate& list);
// `scroll_list_<n>_to` and `ensure_list_<n>_row` for every windowed list (declarations).
void emit_window_method_declarations(CppWriter& writer, const DynamicPlan& plan);
void emit_window_helper(CppWriter& writer);
// Inside apply_list, after the key/order hash: the window decision, the spacer extents and the
// window's contribution to the order hash.
void emit_window_prelude(CppWriter& writer, const ListTemplate& list);
void emit_window_spacer_before_rows(CppWriter& writer, const ListTemplate& list);
void emit_window_spacers_after_rows(CppWriter& writer, const ListTemplate& list);
[[nodiscard]] bool emit_window_sync(CppWriter& writer, const ir::Component& component,
                                    const DynamicPlan& plan, std::string& error);

// The generated member name for one conditional branch slot (`branch_7_owned_`).
[[nodiscard]] std::string branch_member(unsigned ordinal, std::string_view suffix);

// Issue #1191: the retained per-item slot-list table prefix inside an outer item record
// (`slot_list_<inner>_`). An inner list template accepted as slot content of a per-item instance
// stores its items/hashes/keys/count there, one table per outer item.
[[nodiscard]] std::string slot_list_table_prefix(unsigned ordinal);

// True when a loop source is a derived list (`listFilter`/`listSlice`, not a plain `Ref`), so
// `apply_list_<n>()` materializes it into a cached component member instead of reading a ref.
[[nodiscard]] bool source_needs_cache(const ir::Expr& source);

// The cached member holding a derived loop source (`list_<n>_src_`), and its "has a value yet"
// flag (`list_<n>_src_set_`). Both are empty for a plain `Ref` source, which reads in place.
[[nodiscard]] std::string derived_source_member(unsigned ordinal);
[[nodiscard]] std::string derived_source_set_member(unsigned ordinal);

} // namespace tessera::compiler::codegen::internal
