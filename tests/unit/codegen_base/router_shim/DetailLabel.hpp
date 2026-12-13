// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `DetailLabel` leaf of the `codegen_router_shim` fixture (issue
// #1187 item 2): it reads the layout's outlet context from below two intermediates. The TSX has
// no `bind::` member, so the class only exists to be the `Self` the generated base is
// instantiated with.

#pragma once

#include "DetailLabel.g.hpp"

namespace demo {

class DetailLabel final : public gen::DetailLabelBase<DetailLabel> {
private:
    friend struct gen::DetailLabelBase<DetailLabel>;
};

} // namespace demo
