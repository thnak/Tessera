// SPDX-License-Identifier: MIT
//
// The host half of container-query length units (`stylesheet-v1.md` `@container` row): decide
// whether a node is a query container for its descendants, and resolve that container's content
// box from the last published layout into the per-node `LayoutInput`. Split out of
// `host_layout_gate.cpp`, which is at its source-size budget.

#pragma once

#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <optional>

namespace tessera::app {

// Whether `style` makes the node a query container, and whether it contains the block axis.
struct LayoutContainerContext {
    bool is_container = false;
    bool block_axis = false;
};

// Eligibility is exactly the container-type value: `size` or `inline-size`. A `container-name` is
// irrelevant to the units (it only filters `@container` queries).
[[nodiscard]] inline LayoutContainerContext
layout_container_context(const ui::style::ComputedStyle& style) {
    const auto type = style.find(ui::style::PropertyId::ContainerType);
    const bool block_axis = type != nullptr && *type == "size";
    return LayoutContainerContext{block_axis || (type != nullptr && *type == "inline-size"),
                                  block_axis};
}

// The nearest eligible query container's content box, from the last published layout. `model` is
// null in a caller that has no read model, which leaves the units invalid - the unit then behaves
// as unset, never as a viewport length.
[[nodiscard]] inline ui::layout::ContainerUnits
resolve_container_units(const ui::layout::LayoutReadModel* model, const ui::Node& container,
                        bool block_axis) {
    ui::layout::ContainerUnits units;
    if (model == nullptr) {
        return units;
    }
    const std::optional<ui::layout::LayoutInfo> info = model->find(container);
    if (!info) {
        return units; // not laid out yet: the settle round resolves it once it is
    }
    units.valid = true;
    units.height_valid = block_axis;
    units.width = info->content_box.width;
    units.height = info->content_box.height;
    return units;
}

} // namespace tessera::app
