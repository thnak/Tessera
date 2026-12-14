// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/viewer3d/gltf_loader.hpp"

#include <expected>

struct cgltf_data;

namespace tessera::ui::viewer3d {

// Flattens a validated cgltf parse into a CPU Model: world transforms composed once, primitives
// appended to shared arrays, materials/images mapped. Caller must have run gltf_validate first;
// every pointer/count read here was range-checked there.
[[nodiscard]] std::expected<Model, LoadError> gltf_flatten(const cgltf_data* data,
                                                           const LoadLimits& limits,
                                                           std::vector<Diagnostic>& diagnostics);

} // namespace tessera::ui::viewer3d
