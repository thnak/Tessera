// SPDX-License-Identifier: MIT
//
// The spring half of `FramePipeline::tick_impl` (issue #1721 slice 2 split): split out of
// `frame_pipeline.cpp`, which sits at its size limit, like the style-sync and scroll-timeline
// halves. The spring runtime ticks with the same `dt` as the CSS runtime and merges its
// samples into `into`, so dirty marking and paint interpolation treat them alike.

#include "node_lookup.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"

#include <utility>
#include <vector>

namespace tessera::ui::frame {

void FramePipeline::tick_springs(Node& root, double dt, animation::AnimationTickResult& into) {
    springs_.set_reduced_motion(animations_->reduced_motion());
    if (springs_.empty()) {
        return;
    }
    // Retained scratch, like `node_lookup_buffer_`: a fresh `targets()` vector per tick paid an
    // allocation and an O(n^2) dedup from empty every tick; the scratch keeps its capacity and
    // `targets_into` clears it before refilling (swap-not-assign discipline).
    const std::vector<std::uint64_t>& targets = springs_.targets_into(spring_targets_scratch_);
    detail::NodeLookup lookup(node_lookup_buffer_);
    detail::resolve_ids(root, lookup, targets, [](std::uint64_t target) { return target; });
    for (const std::uint64_t target : targets) {
        if (lookup.find(target) == nullptr) {
            springs_.stop_target(target);
        }
    }
    springs_.tick_into(current_springs_, dt);
    // Merge by slot move: each spring sample transfers its strings into `into`'s next retained
    // slot (the moved-from spring slots keep their declarations capacity for the next tick).
    for (animation::AnimationSample& sample : current_springs_.samples) {
        if (into.samples.size() == into.samples.capacity()) {
            into.samples.push_back(std::move(sample));
        } else {
            into.samples.resize(into.samples.size() + 1);
            into.samples.back() = std::move(sample);
        }
    }
    current_springs_.samples.clear();
    into.finished.insert(into.finished.end(), current_springs_.finished.begin(),
                         current_springs_.finished.end());
    into.dirty = into.dirty | current_springs_.dirty;
    into.keep_awake = into.keep_awake || current_springs_.keep_awake;
    if (current_springs_.keep_awake || !current_springs_.finished.empty()) {
        loop_->request_frame();
    }
}

} // namespace tessera::ui::frame
