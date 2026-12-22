// SPDX-License-Identifier: MIT
// Developer-owned: written once by tessera_codegen and never rewritten. Edit freely.
// The generated base is NotesNav.g.hpp (regenerated, never edited).
#pragma once

#include "NotesNav.g.hpp"

namespace notes {

class NotesNav final : public gen::NotesNavBase<NotesNav> {
  private:
    friend struct gen::NotesNavBase<NotesNav>;

    // bind::name_changed (ui/NotesNav.tsx): the text of the new-notebook field.
    void name_changed(const tessera::ui::TextChangeEvent& e);
};

// The base's member bodies are compiled once, in NotesNav.cpp.
extern template struct gen::NotesNavBase<NotesNav>;

} // namespace notes
