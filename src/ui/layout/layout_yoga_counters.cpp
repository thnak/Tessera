// SPDX-License-Identifier: MIT
//
// Counts Yoga's layout visits through the upstream event hook (yoga/event/event.h), so the cache
// hit rate of a retained-tree frame can be read without patching Yoga.

#include "tessera/ui/layout/yoga_counters.hpp"
#include "tessera/ui/perf_counters.hpp"

#include <atomic>

#include <yoga/Yoga.h>
#include <yoga/event/event.h>
#include <yoga/node/Node.h>
#include <yoga/node/NodeArena.h>

namespace tessera::ui::layout {
namespace {

void count_visit(YGNodeConstRef /*node*/, facebook::yoga::Event::Type type,
                 facebook::yoga::Event::Data data) {
    using facebook::yoga::Event;
    using facebook::yoga::LayoutType;
    if (type != Event::NodeLayout) {
        return;
    }
    perf::Counter counter = perf::Counter::LayoutYogaLaid;
    switch (data.get<Event::NodeLayout>().layoutType) {
    case LayoutType::kLayout:
        counter = perf::Counter::LayoutYogaLaid;
        break;
    case LayoutType::kMeasure:
        counter = perf::Counter::LayoutYogaMeasured;
        break;
    case LayoutType::kCachedLayout:
        counter = perf::Counter::LayoutYogaCachedLayout;
        break;
    case LayoutType::kCachedMeasure:
        counter = perf::Counter::LayoutYogaCachedMeasure;
        break;
    }
    perf::bump(counter);
}

} // namespace

YogaArenaStats yoga_arena_stats() {
    const auto stats = facebook::yoga::detail::nodeArenaStats();
    return YogaArenaStats{stats.chunks, stats.hugeChunks, stats.liveNodes, stats.peakLiveNodes,
                          facebook::yoga::detail::kNodeBytes};
}

void reset_yoga_arena_peak() {
    facebook::yoga::detail::resetNodeArenaPeak();
}

void enable_yoga_event_counters() {
    static std::atomic<bool> subscribed{false};
    if (!subscribed.exchange(true)) {
        facebook::yoga::Event::subscribe(count_visit);
    }
}

} // namespace tessera::ui::layout
