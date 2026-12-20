// SPDX-License-Identifier: MIT

#pragma once

#include "add_on_resources.hpp"
#include "elements_manifest.hpp"
#include "project_identity.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <optional>
#include <string_view>
#include <vector>

// The registries one run compiles against: the project's own manifests plus what the add-ons of
// `tessera.json` `packages` contribute (ADR-082 section 3, docs/specs/add-on-manifest-v1.md).
namespace tessera::compiler::codegen::cli::internal {

struct ProjectContributions {
    // `ui/services.json` followed by each add-on's `contributes.services`; empty when the project
    // and its add-ons declare no services file at all.
    std::optional<tessera::compiler::services::ServicesManifest> services;
    // `ui/elements.json` followed by each add-on's `contributes.elements`, in `packages` order.
    std::vector<ElementEntry> elements;
    // Parallel to `elements`: the package that contributed the entry (empty for the application)
    // and the project-relative manifest it came from. The shader-reference check (issue #1137)
    // uses the owner to reject an element referencing a shader from another add-on, and the path
    // to name the offending file in the diagnostic.
    std::vector<std::string> element_owner;
    std::vector<std::string> element_path;
    // True when `ui/elements.json` exists (even with an empty `elements` array): the generated
    // `elements.g.hpp`/`.g.cpp` registry and typings are emitted for it (the new-project template
    // writes the file empty, so the CMake rule's outputs always exist).
    bool elements_manifest = false;
    // The stylesheets, assets, shaders and native paths of the add-ons (ADR-082 slice 4).
    AddOnResources resources;
};

// Reads the add-on manifests (load_add_on_manifests) and merges their services and elements with
// the project's, then the add-ons' stylesheets, assets and shaders (merge_add_on_resources). Ids
// are unique across the project: a repeated service id or name, or element id, is
// `TESSERA_PACKAGE_COLLISION` naming both providers, and an add-on service id under `tessera.` is
// `TESSERA_PACKAGE_RESERVED_ID`. A manifest that does not parse reports the reader's own code. On
// the first problem it reports one message, sets exit code 1 and returns false.
//
// `app_asset_manifest` is the application's own `tessera_embed_assets` manifest (`name = path`,
// empty when the build passes none): an add-on asset with one of its normalized names is
// `TESSERA_PACKAGE_COLLISION` naming the manifest (docs/specs/add-on-manifest-v1.md).
[[nodiscard]] bool load_project_contributions(const ProjectIdentity& identity, Outcome& outcome,
                                              ProjectContributions& out,
                                              std::string_view app_asset_manifest = {});

} // namespace tessera::compiler::codegen::cli::internal
