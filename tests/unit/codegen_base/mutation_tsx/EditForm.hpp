// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_mutation_tsx` fixture (ADR-115, issue #1525). The TSX has
// only inline handlers, so there is no `bind::` member: the class is the `Self` the generated base
// is instantiated with.

#pragma once

#include "EditForm.g.hpp"

namespace mutdemo {

class EditForm final : public gen::EditFormBase<EditForm> {
private:
    friend struct gen::EditFormBase<EditForm>;
};

} // namespace mutdemo
