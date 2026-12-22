// SPDX-License-Identifier: MIT
// Developer-owned: written once by tessera_codegen and never rewritten. Edit freely.
// The generated base is NoteEditor.g.hpp (regenerated, never edited).
#pragma once

#include "NoteEditor.g.hpp"

namespace notes {

class NoteEditor final : public gen::NoteEditorBase<NoteEditor> {
  private:
    friend struct gen::NoteEditorBase<NoteEditor>;

    // bind::title_changed (ui/NoteEditor.tsx)
    void title_changed(const tessera::ui::TextChangeEvent& e);

    // bind::body_changed (ui/NoteEditor.tsx)
    void body_changed(const tessera::ui::TextChangeEvent& e);

    // bind::tags_changed (ui/NoteEditor.tsx)
    void tags_changed(const tessera::ui::TextChangeEvent& e);
};

// The base's member bodies are compiled once, in NoteEditor.cpp.
extern template struct gen::NoteEditorBase<NoteEditor>;

} // namespace notes
