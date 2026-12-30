// SPDX-License-Identifier: MIT

#pragma once

#include <optional>
#include <span>

// Inline half of `NodeMetadataApi`. Included only by `node.hpp`, after `Node` is complete. Do not
// include this file directly.

namespace tessera::ui {

inline Node& NodeMetadataApi::node() noexcept {
    return static_cast<Node&>(*this);
}
inline const Node& NodeMetadataApi::node() const noexcept {
    return static_cast<const Node&>(*this);
}

inline ElementKind NodeMetadataApi::element_kind() const {
    return node().parts_->identity().kind;
}
inline style::Symbol NodeMetadataApi::element_id_symbol() const {
    return node().parts_->identity().names.element_id_symbol();
}

inline std::string_view NodeMetadataApi::element_id() const {
    return node().parts_->identity().names.element_id();
}
inline style::ClassList NodeMetadataApi::class_list() const {
    return node().parts_->identity().names.class_list();
}

inline std::string_view NodeMetadataApi::class_name() const {
    return node().parts_->identity().names.class_name();
}
inline std::string_view NodeMetadataApi::part() const {
    return node().peek<NodeMetadata>().part();
}
inline style::ClassList NodeMetadataApi::part_list() const {
    return node().peek<NodeMetadata>().part_list();
}
inline style::Symbol NodeMetadataApi::component_symbol() const {
    return node().peek<NodeMetadata>().component_symbol();
}
inline style::Symbol NodeMetadataApi::element_tag_symbol() const {
    return node().peek<NodeMetadata>().element_tag_symbol();
}
inline style::Symbol NodeMetadataApi::custom_element_symbol() const {
    return node().peek<NodeMetadata>().custom_element_symbol();
}
inline std::string_view NodeMetadataApi::component_name() const {
    return node().peek<NodeMetadata>().component_name();
}

inline void NodeMetadataApi::set_text_runtime(void* runtime) {
    node().slot<NodeMetadata>().set_text_runtime(runtime);
}

inline void* NodeMetadataApi::text_runtime() const {
    return node().peek<NodeMetadata>().text_runtime();
}
inline std::string_view NodeMetadataApi::element_tag() const {
    return node().peek<NodeMetadata>().element_tag();
}
inline std::string_view NodeMetadataApi::custom_element_id() const {
    return node().peek<NodeMetadata>().custom_element_id();
}
inline std::uint64_t NodeMetadataApi::automation_id() const {
    return node().peek<NodeDecor>().automation_id;
}
inline bool NodeMetadataApi::secret_text() const {
    return node().peek<NodeDecor>().secret_text;
}
inline void NodeMetadataApi::set_item_key(std::uint64_t item_key) noexcept {
    Node& self = node();
    self.slot<NodeDecor>().item_key = item_key;
    self.hints_.set_has_item_key(true);
}
inline void NodeMetadataApi::clear_item_key() noexcept {
    Node& self = node();
    // Keeps the hint authoritative: with no key there is nothing to read, so the decor slot is not
    // stored just to hold a zero.
    if (NodeDecor* decor = self.parts_->find<NodeDecor>()) {
        decor->item_key = 0;
    }
    self.hints_.set_has_item_key(false);
}
inline std::optional<std::uint64_t> NodeMetadataApi::item_key() const noexcept {
    const Node& self = node();
    return self.hints_.has_item_key()
               ? std::optional<std::uint64_t>(self.peek<NodeDecor>().item_key)
               : std::nullopt;
}
inline std::string_view NodeMetadataApi::role() const {
    return node().peek<NodeDecor>().role;
}
inline AriaRole NodeMetadataApi::role_kind() const {
    return node().peek<NodeDecor>().role_kind;
}
inline std::span<const AriaAttribute> NodeMetadataApi::aria_attributes() const {
    return node().peek<NodeMetadata>().aria_attributes();
}
inline bool NodeMetadataApi::aria_hidden() const {
    return node().peek<NodeMetadata>().aria_hidden();
}
inline bool NodeMetadataApi::aria_modal() const {
    return node().peek<NodeMetadata>().aria_modal();
}
inline bool NodeMetadataApi::aria_disabled() const {
    return node().peek<NodeMetadata>().aria_disabled();
}
inline bool NodeMetadataApi::aria_selected() const {
    return node().peek<NodeMetadata>().aria_selected();
}
inline bool NodeMetadataApi::aria_checked() const {
    return node().peek<NodeMetadata>().aria_checked();
}
inline bool NodeMetadataApi::aria_expanded() const {
    return node().peek<NodeMetadata>().aria_expanded();
}

inline bool NodeMetadataApi::aria_expandable() const {
    return node().peek<NodeMetadata>().aria_expandable();
}
inline bool NodeMetadataApi::aria_current() const {
    return node().peek<NodeMetadata>().aria_current();
}
inline bool NodeMetadataApi::aria_has_popup() const {
    return node().peek<NodeMetadata>().aria_has_popup();
}
inline bool NodeMetadataApi::aria_invalid() const {
    return node().peek<NodeMetadata>().aria_invalid();
}
inline AriaLive NodeMetadataApi::aria_live() const {
    return node().peek<NodeMetadata>().aria_live();
}
inline std::span<const InlineStyleDeclaration> NodeMetadataApi::inline_style() const {
    return node().peek<NodeMetadata>().inline_style();
}
inline bool NodeMetadataApi::has_event_binding(EventType type) const {
    return node().peek<NodeMetadata>().has_event_binding(type);
}
inline std::span<const EventBinding> NodeMetadataApi::event_bindings() const {
    return node().peek<NodeMetadata>().event_bindings();
}
inline void NodeMetadataApi::run_default_actions(const Event& event) const {
    node().peek<NodeMetadata>().run_default_actions(event);
}

inline std::size_t NodeMetadataApi::run_event_bindings(const Event& event, bool capture) const {
    return node().peek<NodeMetadata>().run_event_bindings(event, capture);
}
inline const std::optional<PaintData>& NodeMetadataApi::paint_data() const {
    return node().peek<NodeMetadata>().paint_data();
}

} // namespace tessera::ui
