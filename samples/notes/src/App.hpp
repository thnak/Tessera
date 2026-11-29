// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). The generated base is App.g.hpp: its mount(context) hands the services
// to every screen below it, so the root has nothing to add.
#pragma once

#include "App.g.hpp"

namespace notes {

class App final : public gen::AppBase<App> {
  private:
    friend struct gen::AppBase<App>;
};

} // namespace notes
