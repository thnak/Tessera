// SPDX-License-Identifier: MIT

#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

// tessera_tsx's stage timings (`--profile`): wall time around the real
// preview stages, measured with a monotonic clock, never a second
// implementation of the pipeline. A single run per stage plus the total;
// the numbers are labelled microseconds and sum (the total also covers the
// glue between stages, so it is at least their sum).
//
// What each stage includes, exactly:
//   * `frontend`: parse + analyse + lower + identity over the whole
//     project (`evaluate_project`: the walk, the lowering, id assignment);
//   * `session`: stylesheet preparation and resolution, then session
//     construction — scope seeding (the initializers), the scene walk,
//     handler binding, the first layout and its settle. The preview
//     session builds and lays out in one construction, so this stage is
//     the build and the first layout together, and it is labelled
//     `session`, not split into a false precision;
//   * `steps`: executing the script steps, one dispatch each (zero when
//     no script was given).
namespace tessera::compiler::codegen::cli {

struct TsxStageTime {
    std::string stage;
    std::uint64_t microseconds = 0;
};

struct TsxProfile {
    std::vector<TsxStageTime> stages;
    std::uint64_t total_microseconds = 0;
};

// The monotonic clock the profile reads: nanoseconds since an unspecified
// epoch, from `std::chrono::steady_clock`. Injected so a test can fake it.
struct TsxClock {
    std::uint64_t (*now_ns)() = nullptr; // null reads the steady clock
};

inline std::uint64_t tsx_now_ns(const TsxClock& clock) {
    if (clock.now_ns != nullptr) {
        return clock.now_ns();
    }
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

// The real clock. Never null in a profiled run.
[[nodiscard]] inline TsxClock tsx_steady_clock() noexcept {
    return TsxClock{};
}

} // namespace tessera::compiler::codegen::cli
