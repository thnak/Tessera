// SPDX-License-Identifier: MIT
//
// Developer-owned half of `App` in the `codegen_svg_map` fixture: it changes the list and the flag
// the `<svg>` draws from, as a handler would.

#pragma once

#include "App.g.hpp"

#include <utility>
#include <vector>

namespace demo {

class App final : public gen::AppBase<App> {
public:
    void show(std::vector<gen::Leg> legs, bool arrived) {
        set_legs(std::move(legs));
        set_arrived(arrived);
        apply_state();
    }

private:
    friend struct gen::AppBase<App>;
};

} // namespace demo
