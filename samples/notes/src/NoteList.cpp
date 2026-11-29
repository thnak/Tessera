// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040).

#include "NoteList.hpp"

#include "NotesUiStore.store.hpp"
#include "notes_service.hpp"

namespace notes {
// bind::search_changed -- the text goes to the store (so it survives a restart) and to the service,
// which filters. A service call cannot take an event payload in a TSX handler, hence this member.
void NoteList::search_changed(const tessera::ui::TextChangeEvent& e) {
    const std::string text(e.value);
    store_notesUi().setQuery(text);
    notes().search(text);
}

} // namespace notes
