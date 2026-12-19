// SPDX-License-Identifier: MIT
//
// The `Node` forwarders for the identifier metadata of the component library: `part`, the
// component name and the alias tag (ADR-086). Text overloads intern once; handle overloads take a
// build-time constant. Split out of node_metadata.cpp to keep that TU under the 500-line cap.

#include "tessera/foundation/value/class_list.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_metadata.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace tessera::ui {
namespace {

// The text overloads cap the name before interning it, so a longer value keeps the shortened name
// it always had.
std::string_view bounded_view(std::string_view text, std::size_t max_bytes) {
    return text.substr(0, std::min(text.size(), max_bytes));
}

} // namespace

void NodeMetadataApi::set_part(std::string_view part) {
    set_part(style::class_lists().intern(bounded_view(part, kMaxMetadataBytes)));
}

void NodeMetadataApi::set_part(style::ClassList part) {
    Node& self = node();
    if (part == style::ClassList::None) {
        clear_part();
        return;
    }
    if (self.peek<NodeMetadata>().part_list() == part) {
        return;
    }
    self.mark_dirty(self.slot<NodeMetadata>().set_part(part));
}

void NodeMetadataApi::clear_part() {
    Node& self = node();
    if (NodeMetadata* attached = self.parts_->find<NodeMetadata>()) {
        self.mark_dirty(attached->clear_part());
    }
}

void NodeMetadataApi::set_element_tag(std::string_view tag) {
    set_element_tag(style::symbols().intern(bounded_view(tag, kMaxMetadataBytes)));
}

void NodeMetadataApi::set_element_tag(style::Symbol tag) {
    Node& self = node();
    if (self.peek<NodeMetadata>().element_tag_symbol() == tag) {
        return;
    }
    self.mark_dirty(self.slot<NodeMetadata>().set_element_tag(tag));
}

void NodeMetadataApi::set_custom_element_id(std::string_view id) {
    set_custom_element_id(style::symbols().intern(bounded_view(id, kMaxMetadataBytes)));
}

void NodeMetadataApi::set_custom_element_id(style::Symbol id) {
    Node& self = node();
    if (self.peek<NodeMetadata>().custom_element_symbol() == id) {
        return;
    }
    self.mark_dirty(self.slot<NodeMetadata>().set_custom_element_id(id));
}

void NodeMetadataApi::set_component_name(std::string_view component) {
    set_component_name(style::symbols().intern(bounded_view(component, kMaxMetadataBytes)));
}

void NodeMetadataApi::set_component_name(style::Symbol component) {
    Node& self = node();
    if (component == style::Symbol::None) {
        clear_component_name();
        return;
    }
    // Types the host for matching, so every `::part()` rule of the subtree re-resolves.
    const Dirty flags = self.slot<NodeMetadata>().set_component_name(component);
    if (flags != Dirty::Clean) {
        self.mark_subtree_dirty(flags);
    }
}

void NodeMetadataApi::clear_component_name() {
    Node& self = node();
    NodeMetadata* attached = self.parts_->find<NodeMetadata>();
    if (attached == nullptr) {
        return;
    }
    const Dirty flags = attached->clear_component_name();
    if (flags != Dirty::Clean) {
        self.mark_subtree_dirty(flags);
    }
}

} // namespace tessera::ui
