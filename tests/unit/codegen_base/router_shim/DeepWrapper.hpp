// SPDX-License-Identifier: MIT
//
// Developer-owned half of the two-deep intermediate of the `codegen_router_shim` fixture (issue
// #1187 item 2): it renders `Wrapper`, so the layout's provider value must chain through two
// intermediates to reach the consumer. The TSX has no `bind::` member, so the class only exists
// to be the `Self` the generated base is instantiated with.

#pragma once

#include "DeepWrapper.g.hpp"

namespace demo {

class DeepWrapper final : public gen::DeepWrapperBase<DeepWrapper> {
private:
    friend struct gen::DeepWrapperBase<DeepWrapper>;
};

} // namespace demo
