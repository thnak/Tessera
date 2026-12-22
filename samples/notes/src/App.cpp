// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040).

#include "App.hpp"

#include "notes_service.hpp"

namespace notes {

// A service call cannot take the event payload from TSX (#1221), so the field's text goes through a
// member: the service filters, and navigates to the results (or back when the field is cleared).
void App::search_changed(const tessera::ui::TextChangeEvent& e) {
    notes().search(std::string(e.value));
}

template struct gen::AppBase<App>;

} // namespace notes
