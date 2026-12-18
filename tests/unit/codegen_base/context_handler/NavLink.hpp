// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `NavLink` component of the `codegen_context_handler` fixture
// (#1612). The TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "NavLink.g.hpp"

namespace context_handler {

class NavLink final : public gen::NavLinkBase<NavLink> {
private:
    friend struct gen::NavLinkBase<NavLink>;
};

} // namespace context_handler
