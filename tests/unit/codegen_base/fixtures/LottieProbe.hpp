// SPDX-License-Identifier: MIT
// Developer class of the `LottieProbe` fixture (ADR-040, #1323): `codegen_lottie_tsx_runtime_tests`
// compiles the base `codegen_lottie_tsx_emit` generates at build time.
#pragma once

#include "LottieProbe.g.hpp"

namespace demo {

class LottieProbe final : public gen::LottieProbeBase<LottieProbe> {
private:
    friend struct gen::LottieProbeBase<LottieProbe>;
};

} // namespace demo
