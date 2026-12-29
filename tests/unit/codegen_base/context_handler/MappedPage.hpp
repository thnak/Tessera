// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `MappedPage` component of the `codegen_context_handler` fixture. The
// TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "MappedPage.g.hpp"

namespace context_handler {

class MappedPage final : public gen::MappedPageBase<MappedPage> {
private:
    friend struct gen::MappedPageBase<MappedPage>;
};

} // namespace context_handler
