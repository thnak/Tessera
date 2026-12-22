// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Icon` in the `library_thumbnail_states` fixture. The TSX has only
// inline handlers, so there is nothing to define.

#pragma once

#include "Icon.g.hpp"

namespace thumbnail_states {

class Icon final : public gen::IconBase<Icon> {
private:
    friend struct gen::IconBase<Icon>;
};

} // namespace thumbnail_states
