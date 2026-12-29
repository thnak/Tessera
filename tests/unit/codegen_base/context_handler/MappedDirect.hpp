// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `MappedDirect` component of the `codegen_context_handler` fixture.
// The TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "MappedDirect.g.hpp"

namespace context_handler {

class MappedDirect final : public gen::MappedDirectBase<MappedDirect> {
private:
    friend struct gen::MappedDirectBase<MappedDirect>;
};

} // namespace context_handler
