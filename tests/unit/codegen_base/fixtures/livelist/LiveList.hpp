// SPDX-License-Identifier: MIT
//
// Developer-owned class of the nested-behavior list fixture (ADR-040). Never regenerated.

#pragma once

#include "LiveList.g.hpp"

namespace livelist {

class LiveList final : public gen::LiveListBase<LiveList> {
public:
private:
    friend struct gen::LiveListBase<LiveList>;
};

} // namespace livelist
