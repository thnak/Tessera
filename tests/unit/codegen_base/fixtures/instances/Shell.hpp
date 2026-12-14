// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Shell` slot fixture (ADR-040, #1162): the caller that puts a
// conditional component instance directly in the slot of a static `Frame` instance. Never
// regenerated.

#pragma once

#include "Shell.g.hpp"

namespace demo {

class Shell final : public gen::ShellBase<Shell> {
public:
private:
    friend struct gen::ShellBase<Shell>;
};

} // namespace demo
