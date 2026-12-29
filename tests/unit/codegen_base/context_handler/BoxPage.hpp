// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `BoxPage` component of the `codegen_context_handler` fixture. The TSX
// has only inline handlers, so there is nothing to define.

#pragma once

#include "BoxPage.g.hpp"

namespace context_handler {

class BoxPage final : public gen::BoxPageBase<BoxPage> {
private:
    friend struct gen::BoxPageBase<BoxPage>;
};

} // namespace context_handler
