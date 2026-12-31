// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Pair` component of the `codegen_fetch_tsx` fixture: a
// `Promise.all` of two `fetch` calls (ADR-124).

#pragma once

#include "Pair.g.hpp"

namespace demo {

class Pair final : public gen::PairBase<Pair> {
    friend struct gen::PairBase<Pair>;
};

} // namespace demo
