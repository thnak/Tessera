// SPDX-License-Identifier: MIT
//
// The private constants of the window driver (issue #1251): frame slots, event batch and the
// teardown/recovery budgets. Split out of window_impl.hpp when the prepared-sheet Impl member
// pushed that header past its size budget; values and meanings are unchanged.

#pragma once

#include <cstddef>
#include <cstdint>

namespace tessera::app::detail {

// Two frames in flight: the render path never waits on the GPU, it skips a slot that is still busy
// and retries on the next tick (docs/design/window-resize.md section 0).
inline constexpr std::size_t kFramesInFlight = 2;
inline constexpr std::size_t kMaxWindowEvents = 16;
// One tick's drained process-level SystemEvents (matches hal::kMaxSystemEvents, the platform ring).
inline constexpr std::size_t kMaxSystemEventsPerTick = 64;

// Teardown drain of the lists this loop submitted: a hard budget, so a wedged or lost device cannot
// stall shutdown, and the RHI owns the command resources until their fence signals.
inline constexpr double kDrainBudgetSeconds = 0.25;
inline constexpr std::uint64_t kPollSliceMs = 1;

// Brief park between recovery attempts that are still waiting on the CPU side (an in-place recovery
// that has not reported yet). It is a retry yield on the platform event wait, never a spin.
inline constexpr double kRecoveryDrainBudgetSeconds = 0.05;

} // namespace tessera::app::detail
