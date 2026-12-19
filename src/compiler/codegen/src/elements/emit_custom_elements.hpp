// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "core/emit_locals.hpp"
#include "events/emit_events.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Generated runtime bindings for `<CustomElement>` nodes (issue #1432 slices 3/6/7,
// docs/specs/custom-elements-v1.md sections 4, 8 and 9): per-node pointers, prop bag builders
// (`PropertyBag` from the manifest-typed JSX props), mounting through `ElementSceneHost` and
// `ElementRegistry`, prop updates from `apply_state()`, the custom-event sink dispatch to the
// generated handlers (`CustomElement_<id>_<event>` payload records) and the generic-input sink
// dispatch (`onPointer`/`onKey`/`onWheel`/`onText`/`onGamepad` with the shared `ElementEvent`
// record).
namespace tessera::compiler::codegen::internal {

struct DynamicPlan;
struct ListTemplate;

struct CustomElementPropValue {
    std::string name;
    std::string type; // manifest prop type, or inferred from the IR expression
    const ir::Expr* value = nullptr;
};

struct CustomElementBinding {
    std::string jsx_name;   // `onSelect`, `onPointer`
    std::string event_name; // manifest event name for custom events; empty for generic input
    std::string input_kind; // `pointer`, `key`, `wheel`, `text`, `gamepad`; empty for custom
    std::string method;     // generated handler method or binding thunk member
    std::string param_type; // empty (no payload) or the payload record name
    // A list-template handler that reads the loop item/index takes these as leading parameters
    // (issue #1196); the item record stores their current values for the sink dispatch.
    unsigned slot = 0;
    std::vector<HandlerCapture> captures;
};

struct CustomElementSite {
    unsigned ordinal = 0;
    std::string element_id;
    std::string node_field;  // `element_node_<ordinal>_` (component member or item record field)
    std::string props_field; // `element_props_<ordinal>_` (item record prop bag)
    std::vector<CustomElementPropValue> props;
    std::vector<CustomElementBinding> custom_events;
    std::vector<CustomElementBinding> input_events;
    // Issue #1432 dynamic sites: a site inside a list template owns one node and one prop bag per
    // item; a site under a conditional branch is live only while every enclosing branch is
    // attached.
    bool in_template = false;
    unsigned template_ordinal = 0;
    std::vector<unsigned> outer_branches; // component-level conditional branch ordinals
    std::vector<unsigned> item_branches;  // branch ordinals in the site's own item record
    [[nodiscard]] bool dynamic() const noexcept {
        return in_template || !outer_branches.empty();
    }
};

// Parses a JSX string literal `#rgb`/`#rgba`/`#rrggbb`/`#rrggbbaa` into RGBA channels; nullopt for
// a non-literal expression or an invalid color.
[[nodiscard]] std::optional<std::array<float, 4>>
custom_element_color_literal(const ir::Expr& expr);

// True when the node tree holds at least one `CustomElement` node anywhere (including dynamic
// subtrees, so apply_state still emits sync_elements before the collector rejects a dynamic one).
[[nodiscard]] bool tree_has_custom_element(const ir::Node& node);

// Collects the `<CustomElement>` sites of one component in pre-order, matching the `node_N`
// ordinals, and resolves their props, event targets and placement (static, component conditional
// branch, or list-template item). Conditional/list sites are supported (issue #1432 dynamic
// sites); only a retained inner list (#1191) is rejected by name.
[[nodiscard]] bool collect_custom_elements(const ir::Component& component,
                                           const ir::IrModule& module, const DynamicPlan& plan,
                                           const std::vector<const ir::Binding*>& bindings,
                                           std::vector<CustomElementSite>& sites,
                                           std::string& error);

// True when any site needs the dynamic runtime (a conditional branch or list-template site).
[[nodiscard]] bool custom_elements_have_dynamic(const std::vector<CustomElementSite>& sites);
// True when this list template's items own a custom-element site.
[[nodiscard]] bool list_has_custom_elements(std::span<const CustomElementSite> sites,
                                            const ListTemplate& list);
// The generated capture field of one binding capture inside an item record.
[[nodiscard]] std::string custom_element_capture_field(unsigned ordinal, unsigned slot,
                                                       std::size_t index);

// Source/header includes the generated base needs when it holds custom elements.
void emit_custom_element_includes(CppWriter& writer, const std::vector<CustomElementSite>& sites);

// Detail helpers in the generated base's anonymous namespace: hex color parsing for `color` props,
// the `ElementEvent` kind name / text extraction and modifier reads for generic input payloads.
void emit_custom_element_helpers(CppWriter& writer, const std::vector<CustomElementSite>& sites);

// The struct declarations: pointers/frame/host fields and the public mount/update/unmount API plus
// the generated sink dispatch methods and dynamic-site holders.
void emit_custom_element_declarations(CppWriter& writer,
                                      const std::vector<CustomElementSite>& sites);

// The item-record members of a list template's custom-element sites (node pointer, prop bag and
// capture values), inside `struct Item_<n>` (issue #1432 dynamic sites).
void emit_custom_element_item_members(CppWriter& writer, std::span<const CustomElementSite> sites,
                                      const ListTemplate& list);

// The `Parked_<n>` row record of a keyed parking list (emit_dynamic_header calls this): with
// CustomElement sites it gains the guard that detaches a revived/evicted row's elements.
void emit_custom_element_parked_struct(CppWriter& writer, const ListTemplate& list,
                                       std::span<const CustomElementSite> sites);
// Copies one parked item's site pointers into its Parked_<n> guard array (emit_item_park).
void emit_custom_element_parked_nodes(CppWriter& writer, std::span<const CustomElementSite> sites,
                                      const ListTemplate& list);

// Per-item prop bag and capture refresh inside `apply_item_<n>` (locals are the enclosing list's).
[[nodiscard]] bool emit_custom_element_item_apply(CppWriter& writer, const ir::Component& component,
                                                  std::span<const CustomElementSite> sites,
                                                  const ListTemplate& list, std::string_view record,
                                                  const LocalBindings& locals,
                                                  std::span<const ir::RecordType> records,
                                                  std::string& error);

// Park/detach every site of one item record (parked rows and removed/non-parking rows).
void emit_custom_element_item_park(CppWriter& writer, std::span<const CustomElementSite> sites,
                                   const ListTemplate& list, std::string_view item);
void emit_custom_element_item_detach(CppWriter& writer, std::span<const CustomElementSite> sites,
                                     const ListTemplate& list, std::string_view item);

// Emits the typed `bag.set_*` statements of one manifest prop into the caller's `bag`.
[[nodiscard]] bool
emit_custom_element_prop_setter(CppWriter& writer, const CustomElementPropValue& prop,
                                const ir::Component& component, const LocalBindings& locals,
                                std::span<const ir::RecordType> records, std::string& error);

// The member definitions: mount_elements, update_elements, unmount_elements, sync_elements,
// element_props_<ordinal>_ and the custom-event/input dispatchers.
[[nodiscard]] bool emit_custom_element_methods(CppWriter& writer, const ir::Component& component,
                                               const std::vector<CustomElementSite>& sites,
                                               const DynamicPlan& plan, const ir::IrModule& module,
                                               std::string& error);

// The dynamic-site lifecycle member definitions (emit_custom_elements_dynamic.cpp): the borrowed
// registry/manifest helpers, element_sync_all_ and the mount/update/unmount/sync bodies.
[[nodiscard]] bool emit_custom_element_dynamic_lifecycle(
    CppWriter& writer, const ir::Component& component, const std::vector<CustomElementSite>& sites,
    const DynamicPlan& plan, const ir::IrModule& module, std::string& error);

// The sink dispatchers (emit_custom_elements_dispatch.cpp): convert an EmittedEvent/ElementEvent
// payload into the generated record and invoke the resolved handler or binding member.
[[nodiscard]] bool emit_custom_element_custom_dispatch(
    CppWriter& writer, const ir::Component& component, const std::vector<CustomElementSite>& sites,
    const DynamicPlan& plan, std::span<const ir::RecordType> records, std::string& error);
[[nodiscard]] bool emit_custom_element_input_dispatch(
    CppWriter& writer, const ir::Component& component, const std::vector<CustomElementSite>& sites,
    const DynamicPlan& plan, std::span<const ir::RecordType> records, std::string& error);

} // namespace tessera::compiler::codegen::internal
