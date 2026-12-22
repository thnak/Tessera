// SPDX-License-Identifier: MIT
// Developer-owned: written once by tessera_codegen and never rewritten. Edit freely.
// The generated base is OrderLine.g.hpp (regenerated, never edited).
#pragma once

#include "OrderLine.g.hpp"

namespace guibench {

class OrderLine final : public gen::OrderLineBase<OrderLine> {
  private:
    friend struct gen::OrderLineBase<OrderLine>;
};

// The base's member bodies are compiled once, in OrderLine.cpp.
extern template struct gen::OrderLineBase<OrderLine>;

} // namespace guibench
