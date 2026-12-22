// SPDX-License-Identifier: MIT
//
// Developer half of the `codegen_state_updates_tsx` fixture: the `Self` of the generated base.

#pragma once

#include "Updates.g.hpp"

namespace demo {

class Updates final : public gen::UpdatesBase<Updates> {
private:
    friend struct gen::UpdatesBase<Updates>;
};

} // namespace demo
