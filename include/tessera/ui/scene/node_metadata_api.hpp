// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/event_type.hpp"
#include "tessera/ui/scene/node_metadata.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

// Element-metadata surface of `ui::Node` (god-type audit section 3.1): kind, id, class, part,
// component, tag, role, automation id, item key, aria pairs, inline style, generated event bindings
// and the paint payload. The rules and the bounds live in `NodeMetadata` (`node_metadata.hpp`);
// these forwarders keep the node's vocabulary, which generated code and the style, accessibility
// and automation bridges spell, and they own the dirty domain each mutation raises.
//
// A data-free base of `Node`; see `NodeInteractionApi` for the layout reasoning. Bodies are in
// `node_metadata.cpp`, the pure forwards in `node_metadata_api_inl.hpp`.
namespace tessera::ui {

class Node;

class NodeMetadataApi {
public:
    void set_element_kind(std::string_view kind);
    void set_element_kind(ElementKind kind);
    [[nodiscard]] ElementKind element_kind() const;
    // `id` and `className` are selector inputs: setting or clearing them marks Dirty::Style.
    void set_element_id(std::string_view id);
    void set_element_id(style::Symbol id);
    void clear_element_id();
    [[nodiscard]] std::string_view element_id() const;
    [[nodiscard]] style::Symbol element_id_symbol() const;
    [[nodiscard]] style::ClassList class_list() const;
    void set_class_name(std::string_view class_name);
    // A build-time handle (ADR-120): no interning, no allocation.
    void set_class_name(style::ClassList list);
    void clear_class_name();
    [[nodiscard]] std::string_view class_name() const;
    void set_part(std::string_view part);
    // A build-time handle (ADR-086, ADR-120): no interning, no allocation.
    void set_part(style::ClassList part);
    void clear_part();
    [[nodiscard]] std::string_view part() const;
    [[nodiscard]] style::ClassList part_list() const;
    // Setting or clearing a component name re-types the host, so it marks the whole subtree dirty.
    void set_component_name(std::string_view component);
    void set_component_name(style::Symbol component);
    void clear_component_name();
    [[nodiscard]] std::string_view component_name() const;
    [[nodiscard]] style::Symbol component_symbol() const;
    // The text runtime of a controlled field (issue #1273), borrowed and opaque here: the app-layer
    // caret seam reads it while walking the tree. Touches no dirty domain.
    void set_text_runtime(void* runtime);
    [[nodiscard]] void* text_runtime() const;
    void set_element_tag(std::string_view tag);
    void set_element_tag(style::Symbol tag);
    [[nodiscard]] std::string_view element_tag() const;
    [[nodiscard]] style::Symbol element_tag_symbol() const;
    void set_custom_element_id(std::string_view id);
    void set_custom_element_id(style::Symbol id);
    [[nodiscard]] std::string_view custom_element_id() const;
    [[nodiscard]] style::Symbol custom_element_symbol() const;
    void set_automation_id(std::uint64_t automation_id);
    [[nodiscard]] std::uint64_t automation_id() const;
    // The painted text is secret, so tree dumps mask it (decisions/ADR-164). Set by generated code,
    // the preview and a secure text runtime; a reveal toggle leaves it on. Paints nothing.
    void set_secret_text(bool on);
    [[nodiscard]] bool secret_text() const;
    // List/grid instance identity (automation-ids-v1 section 1): a realized virtual item keeps its
    // template `automation_id` and carries the data-lifetime key here. Absent for plain nodes. The
    // "has a key" bit is a node flag because 0 is a legal key.
    void set_item_key(std::uint64_t item_key) noexcept;
    void clear_item_key() noexcept;
    [[nodiscard]] std::optional<std::uint64_t> item_key() const noexcept;
    void set_role(std::string_view role);
    // Build-time forms (ADR-086 slices 86d/86e): a parsed role enum or a symbol constant from
    // generated code (`kSymbol<"button">`; the static name gives the authored text).
    void set_role(style::Symbol role);
    void set_role(AriaRole role);
    void clear_role();
    [[nodiscard]] std::string_view role() const;
    // The parsed ARIA role of `role()`, computed once at set time (ADR-086 slice 86d): passes
    // compare enums instead of text; `Generic` when absent or unknown.
    [[nodiscard]] AriaRole role_kind() const;
    // Stores or replaces one `aria-*` pair; false at the pair cap or for an empty name.
    bool set_aria(std::string_view name, std::string_view value);
    // Generated-code forms (ADR-086 slice 86e): the known key is an enum constant.
    bool set_aria(AriaKey key, std::string_view value);
    bool remove_aria(std::string_view name);
    bool remove_aria(AriaKey key);
    void clear_aria();
    [[nodiscard]] std::span<const AriaAttribute> aria_attributes() const;
    // Parsed aria state, derived at set time (ADR-086 slice 86d): a pass reads a bit or enum.
    [[nodiscard]] bool aria_hidden() const;
    [[nodiscard]] bool aria_modal() const;
    [[nodiscard]] bool aria_disabled() const;
    [[nodiscard]] bool aria_selected() const;
    [[nodiscard]] bool aria_checked() const;
    [[nodiscard]] bool aria_expanded() const;
    [[nodiscard]] bool aria_expandable() const;
    [[nodiscard]] bool aria_current() const;
    [[nodiscard]] bool aria_has_popup() const;
    [[nodiscard]] bool aria_invalid() const;
    [[nodiscard]] AriaLive aria_live() const;

    // Inline style declarations (compiler `style={{...}}`), applied with Origin::Inline after the
    // cascade. This text-name overload is the text-as-input path (Studio preview, hot reload, the
    // interpreter, designer overrides): it stores the authored name and borrowed value text.
    bool set_inline_style_text(std::string_view name, std::string_view value);
    // Typed inline writes (ADR-085 slices 6 and 7b): the value overload takes a pre-typed value
    // without parsing; the text overload parses once at the call and stores the typed result.
    bool set_inline_style(style::PropertyId property, style::ComputedValue value);
    bool set_inline_style(style::PropertyId property, std::string_view value);
    void clear_inline_style();
    bool remove_inline_style(std::string_view name);
    [[nodiscard]] std::span<const InlineStyleDeclaration> inline_style() const;

    // Generated event bindings (docs/design/scene-graph.md section 6), invoked at the Target phase
    // after the node's own on_event listeners and before bubbling. Binding marks no dirty domain.
    bool bind_event(EventType type, BoundEventHandler handler, void* context = nullptr);
    // Issue #1861: the capture-phase form used by generated `on<Gesture>Capture` handlers.
    bool bind_capture_event(EventType type, BoundEventHandler handler, void* context = nullptr);
    bool bind_default_action(EventType type, BoundEventHandler handler, void* context = nullptr);
    bool unbind_event(EventType type);
    // The context-checked removal (`NodeMetadata::unbind_event(type, context)`): only a binding
    // registered with this exact `context` is removed, so a shared table's other owners keep
    // theirs.
    bool unbind_event(EventType type, void* context);
    void clear_event_bindings();
    [[nodiscard]] bool has_event_binding(EventType type) const;
    [[nodiscard]] std::span<const EventBinding> event_bindings() const;
    // Invokes every binding registered for `event.type` in registration order, in the requested
    // phase (default Target/bubble). Called by dispatch_event_to; returns the count invoked.
    std::size_t run_event_bindings(const Event& event, bool capture = false) const;
    void run_default_actions(const Event& event) const;

    // Optional app/compiler-supplied paint payload (D9), purely visual: it marks Paint|Render only.
    void set_paint_data(std::optional<PaintData> data);
    void clear_paint_data();
    [[nodiscard]] const std::optional<PaintData>& paint_data() const;

protected:
    NodeMetadataApi() = default;
    ~NodeMetadataApi() = default;

private:
    void write_role(std::string_view next, AriaRole kind);
    [[nodiscard]] Node& node() noexcept;
    [[nodiscard]] const Node& node() const noexcept;
};

} // namespace tessera::ui
