// SPDX-License-Identifier: MIT
// Developer-owned: written once by tessera_codegen and never rewritten. Edit freely.
// The generated base is SparkTick.g.hpp (regenerated, never edited).
#pragma once

#include "SparkTick.g.hpp"

namespace guibench {

class SparkTick final : public gen::SparkTickBase<SparkTick> {
  private:
    friend struct gen::SparkTickBase<SparkTick>;
};

// The base's member bodies are compiled once, in SparkTick.cpp.
extern template struct gen::SparkTickBase<SparkTick>;

} // namespace guibench
