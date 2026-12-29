// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `MappedLinks` component of the `codegen_context_handler` fixture. The
// TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "MappedLinks.g.hpp"

namespace context_handler {

class MappedLinks final : public gen::MappedLinksBase<MappedLinks> {
private:
    friend struct gen::MappedLinksBase<MappedLinks>;
};

} // namespace context_handler
