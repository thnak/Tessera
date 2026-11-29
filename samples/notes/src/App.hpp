// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). The generated base is App.g.hpp.
//
// One workaround lives here. The generated `mount(context)` resolves the services of the component
// it is called on, but it mounts its child components with the zero-argument `mount()`, so a child
// that declares `useService` (here Shell, NoteList, NoteEditor and SettingsPage, every screen of
// the route table) would never get its services and would render visible i18n keys and dereference
// a null service. Until the generator forwards the context (docs/guides/native-app.md, "What a
// complete app still cannot do"), the root hands it to each child before the base mounts them.
#pragma once

#include "App.g.hpp"

namespace notes {

class App final : public gen::AppBase<App> {
  public:
    using gen::AppBase<App>::mount;

    void mount(const tessera::appfw::ServiceContext& context) {
        child_2().attach_services(context); // Shell
        child_3().attach_services(context); // NoteList
        child_4().attach_services(context); // NoteEditor
        child_5().attach_services(context); // SettingsPage
        gen::AppBase<App>::mount(context);
        // Their first render ran in build(), before any service existed: render them again now.
        child_2().update();
        child_3().update();
        child_4().update();
        child_5().update();
    }

  private:
    friend struct gen::AppBase<App>;
};

} // namespace notes
