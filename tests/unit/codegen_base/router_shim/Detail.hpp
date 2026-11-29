// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Detail` screen of the `codegen_router_shim` fixture (issue #1170):
// it reads the layout's outlet context. The TSX has no `bind::` member, so the class only exists to
// be the `Self` the generated base is instantiated with.

#pragma once

#include "Detail.g.hpp"

namespace demo {

class Detail final : public gen::DetailBase<Detail> {
private:
    friend struct gen::DetailBase<Detail>;
};

} // namespace demo
