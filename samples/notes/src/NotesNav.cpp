// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040).

#include "NotesNav.hpp"

#include "notes_service.hpp"

namespace notes {

void NotesNav::name_changed(const tessera::ui::TextChangeEvent& e) {
    notes().name_changed(std::string(e.value));
}

template struct gen::NotesNavBase<NotesNav>;

} // namespace notes
