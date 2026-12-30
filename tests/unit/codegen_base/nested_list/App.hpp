// SPDX-License-Identifier: MIT
//
// Developer-owned half of `App` in the `codegen_nested_list` fixture.

#pragma once

#include "App.g.hpp"

namespace demo {

class App final : public gen::AppBase<App> {
private:
    friend struct gen::AppBase<App>;
};

} // namespace demo
