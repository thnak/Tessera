// SPDX-License-Identifier: MIT

#pragma once

#include "add_on_manifest.hpp"
#include "project_identity.hpp"

#include <string>
#include <vector>

// Reads the add-on fields of every configured package (ADR-082, docs/specs/add-on-manifest-v1.md).
namespace tessera::compiler::codegen::cli::internal {

// One package of the project whose manifest was read.
struct LoadedAddOn {
    std::string package; // the `tessera.json` `packages` name
    std::string root;    // project-relative POSIX package root
    AddOnManifest manifest;
};

// Reads and validates the `tessera-package.json` of every package that has one, and checks that
// each declared contribution path exists. A `requires.tessera` or `requires.extensionApi` range the
// running compiler does not satisfy is a TESSERA_PACKAGE_REQUIRES failure, reported before the
// contribution paths are looked at. `out` receives the manifests that declare an add-on
// field, in `packages` order; a package without a manifest, or with a plain `name`/`version`
// manifest, is not an add-on and is skipped. On the first problem it reports one
// `<manifest path>: TESSERA_PACKAGE_*: ...` message, sets exit code 1 and returns false.
[[nodiscard]] bool load_add_on_manifests(const ProjectIdentity& identity, Outcome& outcome,
                                         std::vector<LoadedAddOn>& out);

// The `requires` check alone: the first unmet range as a message naming the package and both
// versions, or an empty string. `framework` and `extension_api` are the versions to compare with.
[[nodiscard]] std::string unmet_requirement(const LoadedAddOn& add_on, const SemVer& framework,
                                            const SemVer& extension_api);

} // namespace tessera::compiler::codegen::cli::internal
