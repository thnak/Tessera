// SPDX-License-Identifier: MIT
// Developer-owned half of the view-transition sample (ADR-040): the TSX has only inline handlers,
// so the class exists to be the `Self` of the generated base `ThemeSwitch.g.hpp`.
#pragma once

#include "ThemeSwitch.g.hpp"

namespace vt_sample {

class ThemeSwitch final : public gen::ThemeSwitchBase<ThemeSwitch> {
private:
    friend struct gen::ThemeSwitchBase<ThemeSwitch>;
};

} // namespace vt_sample
