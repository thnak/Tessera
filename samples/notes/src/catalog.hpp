// SPDX-License-Identifier: MIT
//
// Loads the project's `locales/<tag>.json` catalogs (the flat `{ "id": "ICU pattern" }` files
// tessera_codegen checks `t("key")` against) into the `MessageEntry` table the appfw MessageCatalog
// is built from. The runtime catalog takes compiled-in data and parses no JSON itself, so this
// reader is the app's: a flat object of strings, nothing else.
#pragma once

#include "tessera/appfw/i18n_catalog.hpp"

#include <deque>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace notes {

// Owns every string the entries view, so it must outlive the MessageCatalog built from it.
struct LoadedCatalog {
    std::deque<std::string> strings;
    std::vector<tessera::appfw::MessageEntry> entries;

    LoadedCatalog() = default;
    LoadedCatalog(const LoadedCatalog&) = delete;
    LoadedCatalog& operator=(const LoadedCatalog&) = delete;
};

// Appends the messages of one catalog file's text for `locale`. The error names what is wrong.
[[nodiscard]] std::expected<void, std::string>
add_catalog(LoadedCatalog& into, std::string_view locale, std::string_view json);

} // namespace notes
