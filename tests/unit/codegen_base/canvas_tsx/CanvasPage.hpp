// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_canvas_tsx` fixture (P18). The TSX has only an inline
// click handler, so there is no `bind::` member to define: the class exists to be the `Self`
// the generated base is instantiated with.

#pragma once

#include "CanvasPage.g.hpp"

namespace demo {

class CanvasPage final : public gen::CanvasPageBase<CanvasPage> {
private:
    friend struct gen::CanvasPageBase<CanvasPage>;
};

} // namespace demo
