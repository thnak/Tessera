// SPDX-License-Identifier: MIT

#pragma once

#include "common.hpp"
#include "tessera/harness/json_value.hpp"

#include <cstdint>
#include <string>
#include <vector>

// The optional `package` table of tessera.json (docs/specs/packaging-v1.md section 3). Every value
// is untrusted project input that reaches shell scripts and XML, so it is validated here once.
namespace tessera::packaging {

enum class DataKind : std::uint8_t { Cache, Settings, Documents };

struct DataEntry {
    DataKind kind = DataKind::Cache;
    std::string path; // relative to the platform base directory of the kind
};

struct FileAssociation {
    std::string extension; // "note" (no dot)
    std::string mime;      // "application/x-note"
    std::string name;      // shown to people
};

// The `updates` table of tessera.json (updates-and-distribution-v1.md section 6.6).
struct UpdatesConfig {
    bool enabled = false;
    std::string channel = "stable";
    std::string source;     // https URL or folder
    std::string public_key; // 64 hex characters
    std::uint64_t key_sequence = 0;
    bool auto_apply = false;
};

struct PackageConfig {
    UpdatesConfig updates;
    std::vector<std::string> include; // extra project-relative files or directories
    std::vector<DataEntry> data;      // empty: the defaults for the app
    std::vector<std::string> protocols;
    std::vector<FileAssociation> associations;
    std::string msix_publisher; // the certificate subject, "CN=..."
    bool per_machine = false;
    bool network = false;
};

[[nodiscard]] std::string_view to_string(DataKind kind) noexcept;
// Each segment is [A-Za-z0-9._ -]+ and not "." or "..": safe to quote in a script and to delete.
[[nodiscard]] bool is_safe_relative_path(std::string_view path) noexcept;
[[nodiscard]] Result<PackageConfig> read_package_config(const harness::JsonValue& root);

} // namespace tessera::packaging
