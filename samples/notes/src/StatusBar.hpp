// SPDX-License-Identifier: MIT
// Developer-owned: written once by tessera_codegen and never rewritten. Edit freely.
// The generated base is StatusBar.g.hpp (regenerated, never edited).
#pragma once

#include "StatusBar.g.hpp"

namespace notes {

class StatusBar final : public gen::StatusBarBase<StatusBar> {
  private:
    friend struct gen::StatusBarBase<StatusBar>;
};

// The base's member bodies are compiled once, in StatusBar.cpp.
extern template struct gen::StatusBarBase<StatusBar>;

} // namespace notes
