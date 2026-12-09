// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_handler_lang` fixture (ADR-111). The TSX has only inline
// handlers, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Picker.g.hpp"

namespace demo {

class Picker final : public gen::PickerBase<Picker> {
private:
    friend struct gen::PickerBase<Picker>;
};

} // namespace demo
