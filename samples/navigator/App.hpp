// SPDX-License-Identifier: MIT
// Developer-owned half of the navigator sample (ADR-040): the TSX has only inline handlers, so the
// class exists to be the `Self` of the generated base `App.g.hpp`.
#pragma once

#include "App.g.hpp"

namespace nav_sample {

class App final : public gen::AppBase<App> {
private:
    friend struct gen::AppBase<App>;
};

} // namespace nav_sample
