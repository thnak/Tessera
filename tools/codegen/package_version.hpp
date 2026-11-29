// SPDX-License-Identifier: MIT

#pragma once

#include <optional>
#include <string>
#include <string_view>

// `MAJOR.MINOR.PATCH` versions and the two requirement forms of docs/specs/package-manifest-v1.md,
// shared by the package version check (package_manifest.hpp) and the add-on manifest parser
// (add_on_manifest.hpp), which reads `requires` ranges with the same grammar.
namespace tessera::compiler::codegen::cli::internal {

// Pre-release and build metadata are not part of V1: a library ships plain releases.
struct SemVer {
    unsigned major = 0;
    unsigned minor = 0;
    unsigned patch = 0;

    friend bool operator==(const SemVer&, const SemVer&) = default;
};

// What a manifest asks of a version: the exact version, or `^X.Y.Z` (same major, at least X.Y.Z).
struct VersionRequirement {
    SemVer version;
    bool caret = false;

    friend bool operator==(const VersionRequirement&, const VersionRequirement&) = default;
};

[[nodiscard]] std::optional<SemVer> parse_semver(std::string_view text);
[[nodiscard]] std::optional<VersionRequirement> parse_requirement(std::string_view text);

// Whether `installed` satisfies `required`.
[[nodiscard]] bool satisfies(const SemVer& installed, const VersionRequirement& required);

[[nodiscard]] std::string format(const SemVer& version);
[[nodiscard]] std::string format(const VersionRequirement& requirement);

} // namespace tessera::compiler::codegen::cli::internal
