// SPDX-License-Identifier: MIT

// Bubbling delivery of the animation runtime's life-cycle events to the scene (docs/specs/
// jsx-intrinsics-v1/common-and-events.md section 5). Split out of frame_pipeline.cpp, which sits
// near its line limit.

#include "node_lookup.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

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
    // The name is borrowed from `event`, which outlives this synchronous dispatch.
    const std::string& name = event.name;
    scene.set_text(name);
    scene.timestamp_s = event.elapsed;
    dispatch_event_to(*target, scene);
    ++delivery.delivered;
}

} // namespace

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
