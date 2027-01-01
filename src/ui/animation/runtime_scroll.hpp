// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/scroll_timeline.hpp"

namespace tessera::ui::animation {

// The elapsed time a scroll-driven entry samples at for `progress`, the single mapping rule of
// docs/design/animation-runtime/ section 18: progress spans the whole effect (delay included),
// so `elapsed = progress * (delay + duration * iterations)` for a finite iteration count, and
// `elapsed = delay + progress * duration` for an infinite one (a finite [0, 1] progress cannot
// span infinitely many iterations, so it scrubs the first). A non-finite or negative result
// (a poisoned timing) collapses to 0, the first active frame; a negative delay produces an
// effect total that can go negative, which clamps to 0, so progress stays pinned at the start
// until the raw total turns positive. Never NaN.
[[nodiscard]] double scroll_elapsed(const KeyframeTiming& timing, double progress) noexcept;

// Derives a timeline-driven entry's elapsed time from its bound timeline's current progress and
// records whether the progress changed (`entry.timeline_moved`), the sampled progress
// (`entry.timeline_progress`, narrowed by the entry's range) and the sampling epoch
// (`entry.timeline_epoch`), so the tick can tell a moved scrub from a settled one. No-op for an
// unbound entry. The progress is read here, once per tick per entry, never from a clock and never
// accumulated from `dt`.
void derive_scroll_elapsed(AnimationEntry& entry) noexcept;

} // namespace tessera::ui::animation
