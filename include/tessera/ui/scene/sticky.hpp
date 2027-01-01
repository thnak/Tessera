// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <optional>

// `position: sticky` (docs/specs/scroll-and-gestures-v1.md section 6). Layout places a sticky box
// in normal flow; this pass then moves the scene node's box so it stays inside the scrollport of
// its nearest scroll container, without leaving its containing block. Moving the box (rather than
// adding a transform) keeps paint, hit testing, world bounds and damage on their ordinary paths,
// and it costs no relayout: a scroll only rewrites the boxes of the sticky nodes of that container.
//
// The registry is per thread, like the scroll registry: a scene is built, scrolled and destroyed on
// one thread.
namespace tessera::ui::sticky {

// One inset: logical px, or percent of the scrollport extent on the axis.
struct Inset {
    float value = 0.0f;
    bool percent = false;
    friend bool operator==(const Inset&, const Inset&) = default;
};

// An empty inset is `auto`: the box does not stick on that edge.
struct Insets {
    std::optional<Inset> top;
    std::optional<Inset> right;
    std::optional<Inset> bottom;
    std::optional<Inset> left;
    friend bool operator==(const Insets&, const Insets&) = default;
};

// Makes `node` sticky with `insets`, or, with an empty optional, returns it to its flow position.
// The node is repositioned at once. Returns true when the stored value changed.
bool set(Node& node, const std::optional<Insets>& insets);

// Layout just wrote `node`'s box (a flow position): forget the shift applied to the old one.
void layout_wrote(const Node& node) noexcept;

// Repositions the sticky nodes under `root` (root included). Called after layout is applied.
void update_under(const Node& root);

// Repositions the sticky nodes whose nearest scroll container is `container`. Called when its
// offset or scrollport changes.
void scrolled(const Node& container);

// Called by the Node destructor.
void forget(const Node* node) noexcept;

// How many sticky nodes this thread has registered (tests).
[[nodiscard]] std::size_t size() noexcept;

} // namespace tessera::ui::sticky
