// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040).

#include "NoteEditor.hpp"

#include "NotesUiStore.store.hpp"
#include "notes_service.hpp"

namespace notes {

// bind::title_changed -- the field edits the draft that lives in the service.
void NoteEditor::title_changed(const tessera::ui::TextChangeEvent& e) {
    notes().edit_title(std::string(e.value));
}

// bind::body_changed
void NoteEditor::body_changed(const tessera::ui::TextChangeEvent& e) {
    notes().edit_body(std::string(e.value));
}

} // namespace notes
