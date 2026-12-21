// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_view_transition_tsx` fixture (ADR-151). The TSX has only an
// inline handler, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Fader.g.hpp"

namespace demo {

class Fader final : public gen::FaderBase<Fader> {
private:
    friend struct gen::FaderBase<Fader>;
};

} // namespace demo
