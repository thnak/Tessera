// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Checkbox` in the `library_toggle_uncontrolled` fixture (#1048). The TSX
// has only inline handlers, so there is nothing to define.

#pragma once

#include "Checkbox.g.hpp"

namespace toggle_uncontrolled {

class Checkbox final : public gen::CheckboxBase<Checkbox> {
private:
    friend struct gen::CheckboxBase<Checkbox>;
};

} // namespace toggle_uncontrolled
