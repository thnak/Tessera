// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>

namespace tessera::ui::layout {

// What the Yoga node arena holds right now: the chunks it has mapped, how many of those are the
// 2 MB huge-page chunks, the nodes live in them and the size of one node. `chunks * chunk bytes`
// against `live_nodes * node_bytes` is how much of the layout tree's memory is holes; the guibench
// memory line prints it.
struct YogaArenaStats {
    std::size_t chunks = 0;
    std::size_t huge_chunks = 0;
    std::size_t live_nodes = 0;
    std::size_t peak_live_nodes = 0; // the most live at once since the process started
    std::size_t node_bytes = 0;
};
[[nodiscard]] YogaArenaStats yoga_arena_stats();
// Restarts `peak_live_nodes` at the live count, so a test or a harness reads the peak of one phase.
void reset_yoga_arena_peak();

// Starts counting Yoga's per-node layout visits into the perf counters (LayoutYogaLaid,
// ...Measured,
// ...CachedLayout, ...CachedMeasure; perf_counters.hpp) through Yoga's own event hook, so no Yoga
// source changes. Off until called: a process that never asks has no subscriber, and Yoga's publish
// is then one load and a branch per visit. Idempotent; the subscription lasts for the process.
void enable_yoga_event_counters();

} // namespace tessera::ui::layout
