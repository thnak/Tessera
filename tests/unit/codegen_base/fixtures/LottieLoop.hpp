// SPDX-License-Identifier: MIT
// Developer class of the `LottieLoop` fixture (ADR-040, #1323): `codegen_lottie_tsx_runtime_tests`
// compiles the base `codegen_lottie_tsx_emit` generates at build time.
#pragma once

#include "LottieLoop.g.hpp"

namespace demo {

class LottieLoop final : public gen::LottieLoopBase<LottieLoop> {
private:
    friend struct gen::LottieLoopBase<LottieLoop>;
};

} // namespace demo
