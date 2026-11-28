// SPDX-License-Identifier: MIT
//
// Developer-owned half of the library `Range` in the `library_range_controlled` fixture (#1069).
// The TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "Range.g.hpp"

namespace range_controlled {

class Range final : public gen::RangeBase<Range> {
private:
    friend struct gen::RangeBase<Range>;
};

} // namespace range_controlled
