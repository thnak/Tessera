// SPDX-License-Identifier: MIT
// Developer-owned half of the minimal consumer (ADR-040).
#pragma once

#include "App.g.hpp"

namespace minimal {

class App final : public gen::AppBase<App> {
private:
    friend struct gen::AppBase<App>;
};

} // namespace minimal
