// SPDX-License-Identifier: MIT
//
// `NodeMetadata`'s component-library record: `part`, the component name of a component-instance
// host, the element tag, and the borrowed text runtime the caret seam reads (issue #1273). All
// four live in the one lazily allocated `ComponentMetadata` record, so they move together; split
// out of node_metadata.cpp to keep that TU under the 500-line cap as the record grew.

#include "tessera/foundation/value/class_list.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_metadata.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string_view>

namespace tessera::ui {
namespace {

// The text overloads cap the name before interning it, so a longer value keeps the shortened name
// it always had.
std::string_view bounded_view(std::string_view text, std::size_t max_bytes) {
    return text.substr(0, std::min(text.size(), max_bytes));
}

} // namespace

NodeMetadata::ComponentMetadata& NodeMetadata::ensure_component_metadata() {
    if (!component_metadata_) {
        component_metadata_ = std::make_unique<ComponentMetadata>();
    }
    return *component_metadata_;
}

std::string_view NodeMetadata::part() const {
    return style::class_lists().text(part_list());
}

std::string_view NodeMetadata::component_name() const {
    return style::symbols().name(component_symbol());
}

std::string_view NodeMetadata::element_tag() const {
    return style::symbols().name(element_tag_symbol());
}

std::string_view NodeMetadata::custom_element_id() const {
    return style::symbols().name(custom_element_symbol());
}

Dirty NodeMetadata::set_part(std::string_view part) {
    return set_part(style::class_lists().intern(bounded_view(part, kMaxMetadataBytes)));
}

Dirty NodeMetadata::set_part(style::ClassList part) {
    if (part == style::ClassList::None) {
        return clear_part();
    }
    if (part_list() == part) {
        return Dirty::Clean;
    }
    ensure_component_metadata().part = part;
    // `part` is a selector input for the host's `::part()` rules.
    return Dirty::Style;
}

Dirty NodeMetadata::clear_part() {
    if (part_list() == style::ClassList::None) {
        return Dirty::Clean;
    }
    component_metadata_->part = style::ClassList::None;
    return Dirty::Style;
}

Dirty NodeMetadata::set_element_tag(std::string_view tag) {
    return set_element_tag(style::symbols().intern(bounded_view(tag, kMaxMetadataBytes)));
}

Dirty NodeMetadata::set_element_tag(style::Symbol tag) {
    if (element_tag_symbol() == tag) {
        return Dirty::Clean;
    }
    ensure_component_metadata().element_tag = tag;
    return Dirty::Style;
}

Dirty NodeMetadata::set_custom_element_id(std::string_view id) {
    return set_custom_element_id(style::symbols().intern(bounded_view(id, kMaxMetadataBytes)));
}

Dirty NodeMetadata::set_custom_element_id(style::Symbol id) {
    if (custom_element_symbol() == id) {
        return Dirty::Clean;
    }
    ensure_component_metadata().custom_element_id = id;
    return Dirty::Style;
}

Dirty NodeMetadata::set_component_name(std::string_view component) {
    return set_component_name(style::symbols().intern(bounded_view(component, kMaxMetadataBytes)));
}

Dirty NodeMetadata::set_component_name(style::Symbol component) {
    if (component == style::Symbol::None) {
        return clear_component_name();
    }
    if (component_symbol() == component) {
        return Dirty::Clean;
    }
    ensure_component_metadata().component_name = component;
    // Types the host for matching, so every `::part()` rule of the subtree re-resolves.
    return Dirty::Style;
}

Dirty NodeMetadata::clear_component_name() {
    if (component_symbol() == style::Symbol::None) {
        return Dirty::Clean;
    }
    component_metadata_->component_name = style::Symbol::None;
    return Dirty::Style;
}

void NodeMetadata::set_text_runtime(void* runtime) {
    if (component_metadata_ && component_metadata_->text_runtime == runtime) {
        return;
    }
    if (runtime == nullptr && !component_metadata_) {
        return;
    }
    if (!component_metadata_) {
        component_metadata_ = std::make_unique<ComponentMetadata>();
    }
    component_metadata_->text_runtime = runtime;
    // A component record left empty by a cleared runtime is dropped, so the node returns to paying
    // only `parts_` for a field that detached.
    if (component_metadata_->part == style::ClassList::None &&
        component_metadata_->component_name == style::Symbol::None &&
        component_metadata_->element_tag == style::Symbol::None &&
        component_metadata_->custom_element_id == style::Symbol::None && runtime == nullptr) {
        component_metadata_.reset();
    }
}
} // namespace tessera::ui
