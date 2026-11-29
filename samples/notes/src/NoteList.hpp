// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). The generated base is NoteList.g.hpp.
#pragma once

#include "NoteList.g.hpp"

namespace notes {

class NoteList final : public gen::NoteListBase<NoteList> {
  public:
  private:
    friend struct gen::NoteListBase<NoteList>;

    // bind::search_changed (ui/NoteList.tsx)
    void search_changed(const tessera::ui::TextChangeEvent& e);
};

} // namespace notes
