// SPDX-License-Identifier: MIT

#pragma once

#include "package_version.hpp"

#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The add-on fields of `tessera-package.json` (ADR-082 section 2,
// docs/specs/add-on-manifest-v1.md): `requires`, `contributes`, and the reserved `native` and
// `capabilities`. This unit only reads and validates one manifest into a typed struct; it touches
// no file and no compiler registry. Merging the contributions into the registries is a later slice
// (ADR-082 slices 3 and 4).
namespace tessera::compiler::codegen::cli::internal {

// What an add-on contributes, one member per kind of docs/specs/add-on-manifest-v1.md section 3.
// Paths are package-root-relative POSIX paths in their normalized form (no `./` segments, a
// trailing `/` kept), so two spellings of one path compare equal. An empty string means "absent"
// for the single-file kinds.
struct AddOnContributions {
    std::vector<std::string> components;  // files or directories of TSX
    std::vector<std::string> stylesheets; // CSS files
    std::vector<std::string> assets;      // files or directories (icons, fonts)
    std::string elements;                 // an ADR-028 `elements.json`
    std::string services;                 // an ADR-050 `services.json`
    std::string shaders;                  // an ADR-049 shader manifest
};

// Reserved by ADR-082 section 2 and read but not acted on in this slice.
struct AddOnNative {
    std::vector<std::string> sources; // may end in a `*` glob, e.g. `native/*.cpp`
    std::vector<std::string> include;
};

struct AddOnManifest {
    std::string name;
    SemVer version;
    std::optional<VersionRequirement> requires_tessera;
    std::optional<VersionRequirement> requires_extension_api;
    AddOnContributions contributes;
    AddOnNative native;
    std::vector<std::string> capabilities;
    // True when the manifest carries `requires`, `contributes`, `native` or `capabilities`: it is
    // an add-on and not only a versioned package.
    bool is_add_on = false;
};

// The first problem of a manifest: a stable `TESSERA_PACKAGE_*` code and a message that starts with
// the manifest path, so a driver can print it without adding context.
struct ManifestError {
    std::string code;
    std::string message;
};

// Parses `text`, the content of the manifest at the project-relative `path` (used in messages
// only). Fields this spec does not define are ignored at the top level, as package-manifest-v1
// allows; inside `requires`, `contributes` and `native` an unknown key is an error.
[[nodiscard]] std::expected<AddOnManifest, ManifestError>
parse_add_on_manifest(std::string_view text, std::string_view path);

// Normalizes one package-relative path of a manifest; the reason when it is not acceptable
// (absolute, a backslash, a drive, a `..` segment, an empty segment, a control character, or no
// segment at all). `allow_glob` permits a `*` in the last segment.
[[nodiscard]] std::expected<std::string, std::string> normalize_package_path(std::string_view path,
                                                                             bool allow_glob);

} // namespace tessera::compiler::codegen::cli::internal
