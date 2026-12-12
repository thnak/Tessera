// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library ScrollSpy component fixture (issue #1653, ADR-040):
// the generated base carries the scroll-spy state and handlers. Never regenerated.

#pragma once

#include "ScrollSpy.g.hpp"

namespace scrollspy_demo {

class ScrollSpy final : public gen::ScrollSpyBase<ScrollSpy> {
public:
private:
    friend struct gen::ScrollSpyBase<ScrollSpy>;
};

} // namespace scrollspy_demo
