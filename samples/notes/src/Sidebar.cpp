// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040).

#include "Sidebar.hpp"

#include "notes_service.hpp"

namespace notes {

void Sidebar::name_changed(const tessera::ui::TextChangeEvent& e) {
    notes().name_changed(std::string(e.value));
}

} // namespace notes
