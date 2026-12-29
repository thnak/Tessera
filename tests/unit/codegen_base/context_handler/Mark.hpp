// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Mark` component of the `codegen_context_handler` fixture. The TSX
// has only inline handlers, so there is nothing to define.

#pragma once

#include "Mark.g.hpp"

namespace context_handler {

class Mark final : public gen::MarkBase<Mark> {
private:
    friend struct gen::MarkBase<Mark>;
};

} // namespace context_handler
