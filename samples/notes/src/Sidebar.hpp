// SPDX-License-Identifier: MIT
// Developer-owned: written once by tessera_codegen and never rewritten. Edit freely.
// The generated base is Sidebar.g.hpp (regenerated, never edited).
#pragma once

#include "Sidebar.g.hpp"

namespace notes {

class Sidebar final : public gen::SidebarBase<Sidebar> {
  private:
    friend struct gen::SidebarBase<Sidebar>;

    // bind::name_changed (ui/Sidebar.tsx): the text of the new-notebook field.
    void name_changed(const tessera::ui::TextChangeEvent& e);
};

} // namespace notes
