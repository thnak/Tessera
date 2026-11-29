// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Icon` in the `library_toggle_uncontrolled` fixture (#1048). The TSX has
// only inline handlers, so there is nothing to define.

#pragma once

#include "Icon.g.hpp"

namespace toggle_uncontrolled {

class Icon final : public gen::IconBase<Icon> {
private:
    friend struct gen::IconBase<Icon>;
};

} // namespace toggle_uncontrolled
