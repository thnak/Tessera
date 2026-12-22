// SPDX-License-Identifier: MIT
// Developer-owned half of the handler loop-control parity sample (ADR-040, issue #1533). The
// generated base Control.g.hpp is written into the build directory from Control.tsx by
// tessera_codegen --write.
#pragma once

#include "Control.g.hpp"

namespace parity_handler_control {

class Control final : public gen::ControlBase<Control> {
private:
    friend struct gen::ControlBase<Control>;

    // bind::run (Control.tsx): the C++ twin of the preview body.
    void run(const tessera::ui::Event& event);
};

// The base's member bodies are compiled once, in Control.cpp.
extern template struct gen::ControlBase<Control>;

} // namespace parity_handler_control
