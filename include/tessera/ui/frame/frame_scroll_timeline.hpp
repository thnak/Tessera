// SPDX-License-Identifier: MIT
//
// The frame pipeline's scroll-timeline producer (issue #1721 slice 2): before each animation
// tick it syncs the pipeline's two root-scroller timelines (one per axis) from the scene root's
// scroller metrics, so a `scroll(<axis>)` animation samples the CURRENT offset. The full rule —
// which node is the root scroller, what happens with no scroller, and why the borrowed pointers
// cannot dangle — is documented here and in docs/design/animation-runtime.md section 18.
//
// Root-scroller rule (the slice-2 subset): the SHALLOWEST registered scroll container under
// the scene root — the root itself when scrollable, otherwise the scrollable candidate nearest
// the root by ancestry depth — is the root scroller. Per-ancestor timelines for nested
// scrollers are a later slice; one timeline per axis covers any page that scrolls at the
// root, which is the gallery case.
//
// Sync discipline: floats only, no allocation, no scene walk. The search scans only the
// registry candidates the caller already collected for this frame and picks the shallowest by
// ancestor hops; a scene with no registered container keeps the previous metrics (progress 0
// for a fresh pipeline), so bound animations sample their first frame.

#pragma once

#include "tessera/ui/animation/scroll_timeline.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <span>

namespace tessera::ui::frame {

// The two pipeline-owned timelines, one per axis: a `scroll(x)` spec binds `x`, a `scroll(y)` /
// `scroll()` spec binds `y`. Owning both (instead of switching one timeline's axis per spec) is
// what lets both axes scrub in the same frame.
struct RootScrollTimelines {
    animation::ScrollTimeline x;
    animation::ScrollTimeline y;

    RootScrollTimelines();
};

// Finds the root scroller under `root` (the shallowest candidate by ancestry depth) and syncs
// both timelines from its current offset/content/viewport, with the viewport inset by its
// scrollport insets like the scroll clamp does. `candidates` are the scroll-registry snapshot
// under `root`; when it is empty, the timelines keep their metrics (a fresh pipeline's stay at
// progress 0). Allocates nothing.
void sync_root_scroll_timelines(Node& root, std::span<Node* const> candidates,
                                RootScrollTimelines& timelines) noexcept;

} // namespace tessera::ui::frame
