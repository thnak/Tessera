// SPDX-License-Identifier: MIT
// Developer class of the `Early` fixture (ADR-040, issue #1533).
#pragma once

#include "Early.g.hpp"

namespace demo {

class Early final : public gen::EarlyBase<Early> {
private:
    friend struct gen::EarlyBase<Early>;
};

} // namespace demo
