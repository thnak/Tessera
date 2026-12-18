// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `NavLayout` component of the `codegen_context_handler` fixture
// (#1612). The TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "NavLayout.g.hpp"

namespace context_handler {

class NavLayout final : public gen::NavLayoutBase<NavLayout> {
private:
    friend struct gen::NavLayoutBase<NavLayout>;
};

} // namespace context_handler
