// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_dash_tsx` fixture: it moves the state the route is drawn
// from, as a scroll handler would.

#pragma once

#include "RoutePage.g.hpp"

namespace demo {

class RoutePage final : public gen::RoutePageBase<RoutePage> {
public:
    void scrolled_to(float progress) {
        set_progress(progress);
        apply_state();
    }

private:
    friend struct gen::RoutePageBase<RoutePage>;
};

} // namespace demo
