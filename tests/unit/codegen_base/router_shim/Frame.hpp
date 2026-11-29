// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Frame` layout of the `codegen_router_shim` fixture (issue #1118).
// The TSX has no `bind::` member, so the class only exists to be the `Self` the generated base is
// instantiated with.

#pragma once

#include "Frame.g.hpp"

namespace demo {

class Frame final : public gen::FrameBase<Frame> {
private:
    friend struct gen::FrameBase<Frame>;
};

} // namespace demo
