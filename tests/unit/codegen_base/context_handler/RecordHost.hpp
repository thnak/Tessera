// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `RecordHost` component of the `codegen_context_handler` fixture
// (#1612). The TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "RecordHost.g.hpp"

namespace context_handler {

class RecordHost final : public gen::RecordHostBase<RecordHost> {
private:
    friend struct gen::RecordHostBase<RecordHost>;
};

} // namespace context_handler
