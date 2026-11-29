// SPDX-License-Identifier: MIT
// Developer-owned: written once by tessera_codegen and never rewritten. Edit freely.
// The generated base is NoteEditor.g.hpp (regenerated, never edited).
#pragma once

#include "NoteEditor.g.hpp"

namespace notes {

class NoteEditor final : public gen::NoteEditorBase<NoteEditor> {
  private:
    friend struct gen::NoteEditorBase<NoteEditor>;

    // bind::body_changed (ui/NoteEditor.tsx:25:3)
    void body_changed(const tessera::ui::TextChangeEvent& e);

    // bind::title_changed (ui/NoteEditor.tsx:23:3)
    void title_changed(const tessera::ui::TextChangeEvent& e);
};

} // namespace notes
