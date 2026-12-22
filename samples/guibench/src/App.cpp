// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040).

#include "App.hpp"

#include "dashboard_service.hpp"

namespace guibench {

// A service call cannot take the event payload from TSX (#1221), so the field's text goes through a
// member: the service filters the orders by customer name.
void App::search_changed(const tessera::ui::TextChangeEvent& e) {
    svc().search(std::string(e.value));
}

template struct gen::AppBase<App>;

} // namespace guibench
