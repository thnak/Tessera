// SPDX-License-Identifier: MIT
// Developer class of the `Live` fixture (ADR-040, issue #1533).
#pragma once

#include "Live.g.hpp"

namespace demo {

class Live final : public gen::LiveBase<Live> {
private:
    friend struct gen::LiveBase<Live>;
};

} // namespace demo
