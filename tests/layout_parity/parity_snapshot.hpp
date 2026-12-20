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

// The same, after removing the named cases from the committed text. The context engine's slice
// gate uses it for corpus cases that pin a behavior the ADR marks as an intended delta (D1/D2):
// those wait for an owner decision instead of being silently re-baselined. `text` must already
// contain only the kept cases.
bool check_snapshot_without_cases(const SnapshotOptions& options, const std::string& file,
                                  std::string_view text, const std::vector<std::string>& cases,
                                  std::vector<std::string>& problems);

// The whole file, or false when it cannot be read.
bool read_text_file(const std::string& path, std::string& out);

// The same for any path (the baseline file).
bool check_text_file(const std::string& path, bool update, std::string_view text,
                     std::vector<std::string>& problems);

} // namespace tessera::layout_parity
