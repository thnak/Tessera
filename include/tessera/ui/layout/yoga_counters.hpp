// SPDX-License-Identifier: MIT

#pragma once

namespace tessera::ui::layout {

// Starts counting Yoga's per-node layout visits into the perf counters (LayoutYogaLaid,
// ...Measured,
// ...CachedLayout, ...CachedMeasure; perf_counters.hpp) through Yoga's own event hook, so no Yoga
// source changes. Off until called: a process that never asks has no subscriber, and Yoga's publish
// is then one load and a branch per visit. Idempotent; the subscription lasts for the process.
void enable_yoga_event_counters();

} // namespace tessera::ui::layout
