// SPDX-License-Identifier: MIT
//
// `NodeMetadata`'s component-library record: `part`, the component name of a component-instance
// host, the element tag, and the borrowed text runtime the caret seam reads (issue #1273). All
// four live in the one lazily allocated `ComponentMetadata` record, so they move together; split
// out of node_metadata.cpp to keep that TU under the 500-line cap as the record grew.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_metadata.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string_view>

namespace tessera::ui {
namespace {

// Element metadata is borrowed (docs/design/scene-graph.md section 5), so a cap only shortens the
// view; it never copies or allocates.
std::string_view bounded_view(std::string_view text, std::size_t max_bytes) {
    return text.substr(0, std::min(text.size(), max_bytes));
}

} // namespace

Dirty NodeMetadata::set_part(std::string_view part) {
    const std::string_view next = bounded_view(part, kMaxMetadataBytes);
    if (next.empty()) {
        return clear_part();
    }
    if (component_metadata_ && component_metadata_->part == next) {
        return Dirty::Clean;
    }
    if (!component_metadata_) {
        component_metadata_ = std::make_unique<ComponentMetadata>();
    }
    component_metadata_->part = next;
    // `part` is a selector input for the host's `::part()` rules.
    return Dirty::Style;
}

Dirty NodeMetadata::clear_part() {
    if (!component_metadata_ || component_metadata_->part.empty()) {
        return Dirty::Clean;
    }
    component_metadata_->part = {};
    return Dirty::Style;
}

std::string_view NodeMetadata::element_tag() const {
    return component_metadata_ ? component_metadata_->element_tag : std::string_view{};
}

Dirty NodeMetadata::set_element_tag(std::string_view tag) {
    const std::string_view next = bounded_view(tag, kMaxMetadataBytes);
    if (element_tag() == next) {
        return Dirty::Clean;
    }
    if (!component_metadata_) {
        component_metadata_ = std::make_unique<ComponentMetadata>();
    }
    component_metadata_->element_tag = next;
    return Dirty::Style;
}

Dirty NodeMetadata::set_component_name(std::string_view component) {
    const std::string_view next = bounded_view(component, kMaxMetadataBytes);
    if (next.empty()) {
        return clear_component_name();
    }
    if (component_metadata_ && component_metadata_->component_name == next) {
        return Dirty::Clean;
    }
    if (!component_metadata_) {
        component_metadata_ = std::make_unique<ComponentMetadata>();
    }
    component_metadata_->component_name = next;
    // Types the host for matching, so every `::part()` rule of the subtree re-resolves.
    return Dirty::Style;
}

Dirty NodeMetadata::clear_component_name() {
    if (!component_metadata_ || component_metadata_->component_name.empty()) {
        return Dirty::Clean;
    }
    component_metadata_->component_name = {};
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
    if (component_metadata_->part.empty() && component_metadata_->component_name.empty() &&
        component_metadata_->element_tag.empty() && runtime == nullptr) {
        component_metadata_.reset();
    }
}
} // namespace tessera::ui
