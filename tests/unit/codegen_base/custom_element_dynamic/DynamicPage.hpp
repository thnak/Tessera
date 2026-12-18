// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_custom_element_dynamic` fixture (issue #1432). The TSX
// has only inline handlers, so the class exists to be the `Self` the generated base is
// instantiated with.

#pragma once

#include "DynamicPage.g.hpp"

namespace demo {

class DynamicPage final : public gen::DynamicPageBase<DynamicPage> {
private:
    friend struct gen::DynamicPageBase<DynamicPage>;
};

} // namespace demo
