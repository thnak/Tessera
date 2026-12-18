// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_custom_element_tsx` fixture (issue #1432 slice 6). The TSX
// has only inline handlers, so the class exists to be the `Self` the generated base is
// instantiated with.

#pragma once

#include "ElementPage.g.hpp"

namespace demo {

class ElementPage final : public gen::ElementPageBase<ElementPage> {
private:
    friend struct gen::ElementPageBase<ElementPage>;
};

} // namespace demo
