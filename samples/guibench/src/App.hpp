// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). The generated base is App.g.hpp.
#pragma once

#include "App.g.hpp"

namespace guibench {

class App final : public gen::AppBase<App> {
  private:
    friend struct gen::AppBase<App>;

    // bind::search_changed (ui/App.tsx): the text of the search field.
    void search_changed(const tessera::ui::TextChangeEvent& e);
};

// The base's member bodies are compiled once, in App.cpp.
extern template struct gen::AppBase<App>;

} // namespace guibench
