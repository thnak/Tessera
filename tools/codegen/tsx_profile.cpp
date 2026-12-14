// SPDX-License-Identifier: MIT

// tessera_tsx's stage timings live in `tsx_profile.hpp` (the clock is a
// free inline over `std::chrono::steady_clock`, and the runner's
// `StageTimer` in `tsx_run.cpp` does the stamp arithmetic). This unit
// exists so the runner library's source list names the profile's home:
// one responsibility per file, including the one that has no code of its
// own today.

#include "tsx_profile.hpp"
