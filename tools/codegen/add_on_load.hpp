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
// each declared contribution path exists. `out` receives the manifests that declare an add-on
// field, in `packages` order; a package without a manifest, or with a plain `name`/`version`
// manifest, is not an add-on and is skipped. On the first problem it reports one
// `<manifest path>: TESSERA_PACKAGE_*: ...` message, sets exit code 1 and returns false.
[[nodiscard]] bool load_add_on_manifests(const ProjectIdentity& identity, Outcome& outcome,
                                         std::vector<LoadedAddOn>& out);

} // namespace tessera::compiler::codegen::cli::internal
