// SPDX-License-Identifier: MIT
//
// The hash of PathTextureCache's index; not a public header.

#pragma once

#include "tessera/rendering/path/path_texture_key.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::rendering::path {

// FNV-1a over the key fields, mixed explicitly so struct padding never enters the hash (the hash
// only affects bucket placement, but a padding-dependent hash would be non-deterministic).
[[nodiscard]] inline std::size_t hash_key(const PathTextureKey& key) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::uint64_t value) { hash = (hash ^ value) * 1099511628211ULL; };
    mix(key.path_id);
    mix(key.path_version);
    mix(key.width);
    mix(key.scale_milli);
    mix(key.height);
    mix(static_cast<std::uint64_t>(key.fill_rule));
    mix(key.fill.present ? 1U : 0U);
    mix(key.fill.rgba);
    mix(key.fill.gradient_hash);
    mix(key.stroke.present ? 1U : 0U);
    mix(key.stroke.rgba);
    mix(key.stroke.gradient_hash);
    mix(key.stroke.width_milli);
    mix(key.stroke.miter_milli);
    mix(static_cast<std::uint64_t>(key.stroke.cap));
    mix(static_cast<std::uint64_t>(key.stroke.join));
    mix(key.document ? 1U : 0U);
    mix(key.document_geometry_id);
    mix(key.document_geometry_version);
    return static_cast<std::size_t>(hash);
}

struct PathTextureKeyHash {
    [[nodiscard]] std::size_t operator()(const PathTextureKey& key) const noexcept {
        return hash_key(key);
    }
};

} // namespace tessera::rendering::path
