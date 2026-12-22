// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). The generated base is Shell.g.hpp.
#pragma once

#include "Shell.g.hpp"

namespace notes {

class Shell final : public gen::ShellBase<Shell> {
  private:
    friend struct gen::ShellBase<Shell>;
};

// The base's member bodies are compiled once, in Shell.cpp.
extern template struct gen::ShellBase<Shell>;

} // namespace notes
