// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"

#include <array>
#include <optional>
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
};

struct CustomElementSite {
    unsigned ordinal = 0;
    std::string element_id;
    std::string node_field; // `element_node_<ordinal>_`
    std::vector<CustomElementPropValue> props;
    std::vector<CustomElementBinding> custom_events;
    std::vector<CustomElementBinding> input_events;
};

// Parses a JSX string literal `#rgb`/`#rgba`/`#rrggbb`/`#rrggbbaa` into RGBA channels; nullopt for
// a non-literal expression or an invalid color.
[[nodiscard]] std::optional<std::array<float, 4>>
custom_element_color_literal(const ir::Expr& expr);

// True when the node tree holds at least one `CustomElement` node anywhere (including dynamic
// subtrees, so apply_state still emits sync_elements before the collector rejects a dynamic one).
[[nodiscard]] bool tree_has_custom_element(const ir::Node& node);

// Collects the static `<CustomElement>` sites of one component in pre-order, matching the
// `node_N` ordinals, and resolves their props and event targets. A custom element inside a
// conditional, list template or virtual item template is rejected with a named error (the
// generated base owns one static node pointer per site).
[[nodiscard]] bool collect_custom_elements(const ir::Component& component,
                                           const ir::IrModule& module,
                                           const std::vector<const ir::Binding*>& bindings,
                                           std::vector<CustomElementSite>& sites,
                                           std::string& error);

// Source/header includes the generated base needs when it holds custom elements.
void emit_custom_element_includes(CppWriter& writer, const std::vector<CustomElementSite>& sites);

// Detail helpers in the generated base's anonymous namespace: hex color parsing for `color` props,
// the `ElementEvent` kind name / text extraction and modifier reads for generic input payloads.
void emit_custom_element_helpers(CppWriter& writer, const std::vector<CustomElementSite>& sites);

// The struct declarations: pointers/frame/host fields and the public mount/update/unmount API plus
// the generated sink dispatch methods.
void emit_custom_element_declarations(CppWriter& writer,
                                      const std::vector<CustomElementSite>& sites);

// The member definitions: mount_elements, update_elements, unmount_elements, sync_elements,
// element_props_<ordinal>_ and the custom-event/input dispatchers.
[[nodiscard]] bool emit_custom_element_methods(CppWriter& writer, const ir::Component& component,
                                               const std::vector<CustomElementSite>& sites,
                                               const ir::IrModule& module, std::string& error);

// The sink dispatchers (emit_custom_elements_dispatch.cpp): convert an EmittedEvent/ElementEvent
// payload into the generated record and invoke the resolved handler or binding member.
[[nodiscard]] bool emit_custom_element_custom_dispatch(CppWriter& writer,
                                                       const ir::Component& component,
                                                       const std::vector<CustomElementSite>& sites,
                                                       std::span<const ir::RecordType> records,
                                                       std::string& error);
[[nodiscard]] bool emit_custom_element_input_dispatch(CppWriter& writer,
                                                      const ir::Component& component,
                                                      const std::vector<CustomElementSite>& sites,
                                                      std::span<const ir::RecordType> records,
                                                      std::string& error);

} // namespace tessera::compiler::codegen::internal
