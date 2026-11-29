// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Frame` slot fixture (ADR-040, #1171): a callee that declares
// `children` and places its Slot after its own text. Never regenerated.

#pragma once

#include "Frame.g.hpp"

namespace demo {

class Frame final : public gen::FrameBase<Frame> {
public:
private:
    friend struct gen::FrameBase<Frame>;
};

} // namespace demo
