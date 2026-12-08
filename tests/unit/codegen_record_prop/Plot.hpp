// SPDX-License-Identifier: MIT
// Developer class of the `Plot` fixture (ADR-040, ADR-103): the record-typed props `options` and
// `series` are read through the generated accessors. Developer code goes here; the base is
// regenerated wholesale.
#pragma once

#include "Plot.g.hpp"

namespace demo {

class Plot final : public gen::PlotBase<Plot> {
private:
    friend struct gen::PlotBase<Plot>;
};

} // namespace demo
