// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Routed` in the `codegen_late_mount` fixture: no `bind::` member.

#pragma once

#include "Routed.g.hpp"

namespace demo {

class Routed final : public gen::RoutedBase<Routed> {
private:
    friend struct gen::RoutedBase<Routed>;
};

} // namespace demo
