// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `RecordLink` component of the `codegen_context_handler` fixture
// (#1612). The TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "RecordLink.g.hpp"

namespace context_handler {

class RecordLink final : public gen::RecordLinkBase<RecordLink> {
private:
    friend struct gen::RecordLinkBase<RecordLink>;
};

} // namespace context_handler
