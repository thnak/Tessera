// SPDX-License-Identifier: MIT
//
// Node/scene half of gltf_validate (see gltf_validate.hpp): finite transforms, mesh references,
// scene roots, and the depth/cycle walk. Kept separate so each file stays under the size gate.

#pragma once

#include "tessera/ui/viewer3d/gltf_loader.hpp"

#include <expected>
#include <vector>

struct cgltf_data;

namespace tessera::ui::viewer3d {

[[nodiscard]] std::expected<void, LoadError>
gltf_validate_nodes(const cgltf_data* data, const LoadLimits& limits,
                    std::vector<Diagnostic>& diagnostics);

} // namespace tessera::ui::viewer3d
