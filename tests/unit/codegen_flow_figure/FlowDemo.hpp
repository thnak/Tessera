// SPDX-License-Identifier: MIT
// Developer class of the `FlowDemo` fixture (ADR-040, ADR-134): a page whose `<FlowFigure>` is
// compiled into a figure by the generated base.
#pragma once

#include "FlowDemo.g.hpp"

namespace demo {

class FlowDemo final : public gen::FlowDemoBase<FlowDemo> {
private:
    friend struct gen::FlowDemoBase<FlowDemo>;
};

} // namespace demo
