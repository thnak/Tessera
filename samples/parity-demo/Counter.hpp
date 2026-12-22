// SPDX-License-Identifier: MIT
// Developer-owned half of the preview-parity sample (ADR-040). The generated base Counter.g.hpp is
// written into the build directory from Counter.tsx by tessera_codegen --write.
#pragma once

#include "Counter.g.hpp"

namespace parity_sample {

class Counter final : public gen::CounterBase<Counter> {
private:
    friend struct gen::CounterBase<Counter>;

    // bind::add (Counter.tsx): the C++ twin of the preview body.
    void add(const tessera::ui::Event& event);
};

// The base's member bodies are compiled once, in Counter.cpp.
extern template struct gen::CounterBase<Counter>;

} // namespace parity_sample
