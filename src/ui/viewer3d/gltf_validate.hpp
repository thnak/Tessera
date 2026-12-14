// SPDX-License-Identifier: MIT
//
// Internal validation of a cgltf parse (docs/design/viewer3d.md section 11). Everything cgltf
// returns is untrusted: this layer re-checks bufferView/accessor ranges, index bounds, node-graph
// acyclicity and depth, material/texture/image references and the section 9 counts before the
// flatten pass reads a byte. No public header includes this file.

#pragma once

#include "tessera/ui/viewer3d/gltf_loader.hpp"

#include <cstddef>

struct cgltf_data;

namespace tessera::ui::viewer3d {

// Validates `data` (already buffer-loaded) against `limits`. Appends non-fatal findings to
// `diagnostics`; on failure returns the error and leaves them in place.
[[nodiscard]] std::expected<void, LoadError> gltf_validate(const cgltf_data* data,
                                                           const LoadLimits& limits,
                                                           std::vector<Diagnostic>& diagnostics);

} // namespace tessera::ui::viewer3d
