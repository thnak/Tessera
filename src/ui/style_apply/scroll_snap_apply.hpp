// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"
#include "tessera/ui/scene/sticky.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <optional>

namespace tessera::ui::style_apply {

// The scroll snap inputs of one computed style: its snap role (container and/or area) and its
// `scroll-margin-*` / `scroll-padding-*`. A function of the style alone, so it is read once per
// shared style, not once per node.
struct SnapInputs {
    SnapContainer container;
    SnapArea area;
    SnapInsets margin;
    SnapInsets padding;
};

[[nodiscard]] SnapInputs resolve_snap_inputs(const style::ComputedStyle& style);

// Records them in the scroll controller's side table, or erases the records when the style no
// longer declares any. Never marks a dirty domain: snap is a policy input read when a drag, fling,
// wheel or keyboard move comes to rest, and the insets are read by `scroll_into_view`. Returns true
// when a record changed, so a caller that memoises "already applied" can tell a change from no
// change.
bool apply_scroll_snap_inputs(Node& node, const SnapInputs& inputs);

// The insets of a `position: sticky` style, or nothing for any other position
// (include/tessera/ui/scene/sticky.hpp).
[[nodiscard]] std::optional<sticky::Insets>
resolve_sticky_insets(const style::ComputedStyle& style);

} // namespace tessera::ui::style_apply
