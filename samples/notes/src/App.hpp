// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). The generated base is App.g.hpp: its mount(context) hands the services
// to every screen and component below it, so the root has nothing to add.
#pragma once

#include "App.g.hpp"

namespace notes {

class App final : public gen::AppBase<App> {
  private:
    friend struct gen::AppBase<App>;

    // bind::search_changed (ui/App.tsx): the text of the search field.
    void search_changed(const tessera::ui::TextChangeEvent& e);
};

// The base's member bodies are compiled once, in App.cpp.
extern template struct gen::AppBase<App>;

} // namespace notes
