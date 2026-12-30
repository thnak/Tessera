// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Fading` in the `codegen_nested_list` fixture.

#pragma once

#include "Fading.g.hpp"

namespace demo {

class Fading final : public gen::FadingBase<Fading> {
private:
    friend struct gen::FadingBase<Fading>;
};

} // namespace demo
