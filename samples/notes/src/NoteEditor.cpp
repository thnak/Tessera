// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). The fields edit the draft that lives in the service: a service call
// cannot take the event payload from TSX (#1221), so each handler is a member.

#include "NoteEditor.hpp"

#include "notes_service.hpp"

namespace notes {

void NoteEditor::title_changed(const tessera::ui::TextChangeEvent& e) {
    notes().edit_title(std::string(e.value));
}

void NoteEditor::body_changed(const tessera::ui::TextChangeEvent& e) {
    notes().edit_body(std::string(e.value));
}

void NoteEditor::tags_changed(const tessera::ui::TextChangeEvent& e) {
    notes().edit_tags(std::string(e.value));
}

template struct gen::NoteEditorBase<NoteEditor>;

} // namespace notes
