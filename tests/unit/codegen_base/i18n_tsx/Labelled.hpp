// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Labelled` screen of the `codegen_i18n_tsx` fixture (ADR-116). The
// TSX has no `bind::` member, so the class only exists to be the `Self` the generated base is
// instantiated with.

#pragma once

#include "Labelled.g.hpp"

namespace demo {

class Labelled final : public gen::LabelledBase<Labelled> {
private:
    friend struct gen::LabelledBase<Labelled>;
};

} // namespace demo