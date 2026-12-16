// SPDX-License-Identifier: MIT
//
// Snapshot files of the layout parity corpus: compare against the committed text, or rewrite it
// when the harness runs with --update.

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace tessera::layout_parity {

struct SnapshotOptions {
    std::string directory; // tests/golden/layout
    bool update = false;
};

// Returns true when `text` equals the committed `<directory>/<file>` (line endings ignored), or
// when it was rewritten. Otherwise appends a description of the first difference to `problems`.
bool check_snapshot(const SnapshotOptions& options, const std::string& file, std::string_view text,
                    std::vector<std::string>& problems);

// The whole file, or false when it cannot be read.
bool read_text_file(const std::string& path, std::string& out);

// The same for any path (the baseline file).
bool check_text_file(const std::string& path, bool update, std::string_view text,
                     std::vector<std::string>& problems);

} // namespace tessera::layout_parity
