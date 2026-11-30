// SPDX-License-Identifier: MIT
//
// The run-time loader for `locales/<tag>.json` (issue #1226): the flat `{ "id": "ICU pattern" }`
// files `tessera_codegen` checks `t("key")` against, turned into the `MessageEntry` table
// `MessageCatalog::create` takes, so the catalog the compiler checked is the catalog that runs.
//
// This is a parser of text the caller already read. Reading the file is blocking I/O and belongs to
// startup code (or a Storage/asset read), not to this header. `LoadedMessages` owns every string
// the entries view, so it must outlive the `MessageCatalog::create` call it feeds (the catalog
// copies what it needs there, so afterwards it may be dropped).
//
// Accepted: one JSON object whose values are all strings, a UTF-8 byte order mark, the escapes
// \" \\ \/ \b \f \n \r \t and \uXXXX including surrogate pairs. Rejected with the byte offset:
// anything else (nested values, numbers, trailing text, raw control characters, a bad escape, an
// unpaired surrogate, a duplicate key).

#pragma once

#include "tessera/appfw/i18n_catalog.hpp"

#include <cstddef>
#include <deque>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

struct CatalogJsonError {
    std::string message;
    std::size_t offset = 0;
};

class LoadedMessages {
public:
    LoadedMessages() = default;
    LoadedMessages(LoadedMessages&&) noexcept = default;
    LoadedMessages& operator=(LoadedMessages&&) noexcept = default;
    LoadedMessages(const LoadedMessages&) = delete;
    LoadedMessages& operator=(const LoadedMessages&) = delete;

    // Appends the messages of one catalog file's text for `locale`. On an error nothing from this
    // file is kept.
    [[nodiscard]] std::expected<void, CatalogJsonError> add_json(std::string_view locale,
                                                                 std::string_view json);

    [[nodiscard]] std::span<const MessageEntry> entries() const noexcept {
        return entries_;
    }
    // The locale tags added so far, in order, each once.
    [[nodiscard]] std::span<const std::string> locales() const noexcept {
        return locales_;
    }

private:
    // A deque keeps every element's address through growth and through a move of this object,
    // which the entries' `string_view`s rely on.
    std::deque<std::string> strings_;
    std::vector<MessageEntry> entries_;
    std::vector<std::string> locales_;
};

} // namespace tessera::appfw
