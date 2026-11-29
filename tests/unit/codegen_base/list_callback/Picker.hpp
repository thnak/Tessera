// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Picker` component of the `codegen_list_callback` fixture (#1196).
// The TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "Picker.g.hpp"

namespace list_callback {

class Picker final : public gen::PickerBase<Picker> {
private:
    friend struct gen::PickerBase<Picker>;
};

} // namespace list_callback
