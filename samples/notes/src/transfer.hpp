// SPDX-License-Identifier: MIT
//
// The JSON form of a library: what an export writes, what an import reads and what the saved
// `notes` entry holds (one format, so a backup is also a valid import). The reader is a small
// strict JSON parser: objects, arrays, strings (with \uXXXX escapes), integers and booleans.
//
//   {"format":"tessera-notes","version":2,"notebooks":[{"id":1,"name":"Inbox","parent":0}],
//    "notes":[{"id":1,"title":"..","body":"..","notebook":1,"tags":["a"],"pinned":false,
//              "trashed":false,"created":"..","updated":".."}]}
#pragma once

#include "model.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace notes {

[[nodiscard]] std::string library_to_json(const Library& library);
// The exact library the text describes (ids kept). A foreign or malformed document is an error that
// names what is wrong; unknown keys are ignored so a newer export still imports.
[[nodiscard]] std::expected<Library, std::string> library_from_json(std::string_view text);

struct ImportReport {
    int notes = 0;     // entries added
    int notebooks = 0; // notebooks created
};

// Adds the entries of `incoming` to `into` under new ids; a notebook is matched by name (and
// created when missing), so importing the same file twice duplicates the notes, not the notebooks.
ImportReport merge_library(Library& into, const Library& incoming);

} // namespace notes
