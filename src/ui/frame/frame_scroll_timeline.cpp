// SPDX-License-Identifier: MIT
//
// The frame pipeline's scroll-timeline producer (issue #1721 slice 2); see the header for the
// root-scroller rule. Implementation notes:
//
// * The root scroller is the SHALLOWEST registered container under the scene root. The caller
//   hands the registry snapshot `collect_under` already gathered for this frame's scroll
//   stepping (containers only, inert ones pruned), so the scan is O(containers) ancestor hops
//   and never a scene walk. Depth is counted to `root` itself; ties keep the first candidate
//   in registry order, which is deterministic for a given scene.
// * Metrics read through the same NodeScrollApi the clamp reads (offset, content, bounds minus
//   scrollport insets), so progress here and the clamp there agree bit for bit.

#include "tessera/ui/frame/frame_scroll_timeline.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_registry.hpp"

namespace tessera::ui::frame {
namespace {

// Ancestor hops from `node` up to `root` (0 for root itself); a huge value when `root` is not
// an ancestor, so an unrelated candidate never wins the shallowest scan.
std::size_t depth_to_root(const Node& root, const Node* node) noexcept {
    std::size_t depth = 0;
    for (const Node* current = node; current != nullptr; current = current->parent()) {
        if (current == &root) {
            return depth;
        }
        ++depth;
    }
    return static_cast<std::size_t>(-1);
}

} // namespace

RootScrollTimelines::RootScrollTimelines() {
    x.set_axis(animation::ScrollAxis::X);
    y.set_axis(animation::ScrollAxis::Y);
}

void sync_root_scroll_timelines(Node& root, std::span<Node* const> candidates,
                                RootScrollTimelines& timelines) noexcept {
    // Shallowest registered container: scan the snapshot (already pruned to containers under
    // `root`) for the fewest ancestor hops. Registry order breaks ties, deterministically.
    Node* scroller = nullptr;
    std::size_t best_depth = static_cast<std::size_t>(-1);
    for (Node* candidate : candidates) {
        if (candidate == nullptr || !(candidate->scrollable_x() || candidate->scrollable_y())) {
            continue;
        }
        const std::size_t depth = depth_to_root(root, candidate);
        if (depth < best_depth) {
            best_depth = depth;
            scroller = candidate;
        }
    }
    if (scroller == nullptr) {
        return; // no scrollable root: progress stays where it was (0 for a fresh pipeline)
    }
    timelines.x.set_axis_metrics(scroller->scroll_x(), scrollport_width(*scroller),
                                 scroller->content_width());
    timelines.y.set_axis_metrics(scroller->scroll_y(), scrollport_height(*scroller),
                                 scroller->content_height());
}

// The pipeline half of the producer: collect this frame's registry snapshot into the retained
// scratch (so a steady frame allocates nothing), then sync both timelines from it. The body
// lives here, with `sync_root_scroll_timelines`, because `frame_pipeline.cpp` sits at its size
// limit; the registry snapshot is the only container list the tick consults.
void FramePipeline::sync_scroll_timelines(Node& root) {
    scroll_registry::collect_under(root, scroll_candidates_scratch_);
    sync_root_scroll_timelines(root, scroll_candidates_scratch_, root_timelines_);
}

} // namespace tessera::ui::frame
