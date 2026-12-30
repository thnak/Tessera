// SPDX-License-Identifier: MIT

// Bubbling delivery of the animation runtime's life-cycle events to the scene (docs/specs/
// jsx-intrinsics-v1/common-and-events.md section 5), and the end of the entries whose node left
// the scene. Split out of frame_pipeline.cpp, which sits near its line limit.

#include "node_lookup.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/animation/property_dirty.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::frame {
namespace {

EventType scene_type(const animation::AnimationEvent& event) {
    const bool transition = event.kind == animation::AnimationKind::Transition;
    switch (event.phase) {
    case animation::AnimationPhase::Run:
        return EventType::TransitionRun; // only a transition reports a run
    case animation::AnimationPhase::Start:
        return transition ? EventType::TransitionStart : EventType::AnimationStart;
    case animation::AnimationPhase::Iteration:
        return EventType::AnimationIteration; // a transition has one iteration
    case animation::AnimationPhase::End:
        return transition ? EventType::TransitionEnd : EventType::AnimationEnd;
    case animation::AnimationPhase::Cancel:
        return transition ? EventType::TransitionCancel : EventType::AnimationCancel;
    }
    return EventType::AnimationEnd;
}

struct SceneDelivery {
    Node* root = nullptr;
    detail::NodeLookup* lookup = nullptr;
    std::size_t delivered = 0;
};

void deliver(void* context, const animation::AnimationEvent& event) {
    auto& delivery = *static_cast<SceneDelivery*>(context);
    // Resolved per event, not once per batch: a handler may remove the node a later event names.
    detail::resolve_ids(*delivery.root, *delivery.lookup, std::span(&event.target, 1),
                        [](std::uint64_t id) { return id; });
    Node* const target = delivery.lookup->find(event.target);
    if (target == nullptr) {
        return; // the node is gone: nothing to deliver to, as on the web
    }
    Event scene;
    scene.type = scene_type(event);
    // The name is a view of the symbol table, valid for the process lifetime.
    scene.set_text(event.name);
    scene.timestamp_s = event.elapsed;
    dispatch_event_to(*target, scene);
    ++delivery.delivered;
}

} // namespace

// A removed node's entry would otherwise run forever and keep the loop awake. Checked here, not in
// `Node::remove_child`, so a node moved within one frame keeps its animations; a parked subtree is
// still in the tree and keeps them too. Costs nothing while the tree does not change.
void FramePipeline::end_detached_animations(Node& root) {
    const std::uint64_t epoch = scene_identity_epoch();
    if (epoch == animation_targets_epoch_) {
        return;
    }
    animation_targets_epoch_ = epoch;
    // Borrows the spring scratch: `tick_springs` refills it later in the same tick.
    std::vector<std::uint64_t>& targets = spring_targets_scratch_;
    targets.clear();
    for (const animation::AnimationEntry& entry : animations_->entries()) {
        targets.push_back(entry.target);
    }
    for (const animation::AnimationEntry& entry : animations_->settled_entries()) {
        targets.push_back(entry.target);
    }
    if (targets.empty()) {
        return;
    }
    detail::NodeLookup lookup(node_lookup_buffer_);
    detail::resolve_ids(root, lookup, targets, [](std::uint64_t id) { return id; });
    for (const std::uint64_t target : targets) {
        if (lookup.find(target) == nullptr) {
            (void)animations_->stop_target(target);
        }
    }
}

namespace {

struct UnseenQuery {
    detail::NodeLookup* lookup = nullptr;
};

// True when the keyframes can only change pixels. A hidden node keeps its box, so an animation of
// its size (or of `visibility` itself) still shows.
bool paint_only(const style::KeyframeBlock& keyframes) {
    return std::ranges::all_of(keyframes.steps, [](const style::KeyframeStep& step) {
        return !has_flag(animation::dirty_for_declarations(step.declarations),
                         Dirty::Style | Dirty::Layout);
    });
}

bool shows_nothing(void* context, const animation::AnimationEntry& entry) {
    const Node* node = static_cast<UnseenQuery*>(context)->lookup->find(entry.target);
    bool hidden = false;
    for (const Node* at = node; at != nullptr; at = at->parent()) {
        // Below a parked node nothing is laid out or painted; the parked node's own box is.
        if (at != node && at->parked()) {
            return true;
        }
        hidden = hidden || !at->rendered();
    }
    return hidden && paint_only(entry.keyframes);
}

} // namespace

// A looping animation that shows nothing keeps its entry and its clock, as CSS does, but is no
// reason for a frame. Asked once the frame's style and parking are final; one that shows again
// wakes the loop here.
void FramePipeline::update_unseen_animations(Node& root) {
    // Borrows the spring scratch, like `end_detached_animations`.
    std::vector<std::uint64_t>& targets = spring_targets_scratch_;
    targets.clear();
    for (const animation::AnimationEntry& entry : animations_->entries()) {
        if (entry.timeline == nullptr && !std::isfinite(entry.timing.iterations)) {
            targets.push_back(entry.target);
        }
    }
    if (targets.empty()) {
        return;
    }
    detail::NodeLookup lookup(node_lookup_buffer_);
    detail::resolve_ids(root, lookup, targets, [](std::uint64_t id) { return id; });
    UnseenQuery query{&lookup};
    if (animations_->set_unseen(&shows_nothing, &query)) {
        loop_->request_frame();
    }
}

std::size_t FramePipeline::deliver_animation_events(Node& root) {
    detail::NodeLookup lookup(node_lookup_buffer_);
    SceneDelivery delivery{&root, &lookup, 0};
    const std::size_t events = animations_->dispatch_events(&deliver, &delivery);
    const std::uint64_t dropped = animations_->dropped_events();
    if (dropped > animation_drops_reported_) {
        perf::bump(perf::Counter::AnimationEventsDropped, dropped - animation_drops_reported_);
        animation_drops_reported_ = dropped;
    }
    if (delivery.delivered > 0) {
        loop_->request_frame(); // a handler may have set state; render it
    }
    return events;
}

} // namespace tessera::ui::frame
