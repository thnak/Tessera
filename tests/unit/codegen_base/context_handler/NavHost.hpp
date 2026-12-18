// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `NavHost` component of the `codegen_context_handler` fixture
// (#1612). The TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "NavHost.g.hpp"

namespace context_handler {

class NavHost final : public gen::NavHostBase<NavHost> {
private:
    friend struct gen::NavHostBase<NavHost>;
};

} // namespace context_handler
