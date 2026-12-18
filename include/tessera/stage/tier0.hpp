// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/stage/scene.hpp"
#include "tessera/stage/tier.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace tessera::diagnostics {
class TraceRecorder;
}

// Tier 0 (ADR-126 slice 2, docs/design/stage/tiers-and-resources.md section 6.4): a CPU projection
// of the scene, flat shaded per face, painter's order by view depth, rasterized with integer edge
// functions so the result is bit-identical on every compiler and machine. No GPU, no allocation
// beyond the caller's buffers growing once.

namespace tessera::stage {

struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba; // width * height * 4, row 0 at the top

    [[nodiscard]] std::array<std::uint8_t, 4> pixel(int x, int y) const noexcept {
        const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                               static_cast<std::size_t>(x)) *
                              4;
        return {rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]};
    }
    // FNV-1a over the pixel bytes: the compact exact-equality fingerprint the goldens pin.
    [[nodiscard]] std::uint64_t hash() const noexcept;
};

enum class Tier0Status : std::uint8_t {
    projected,   // the image holds the projection
    over_budget, // more than tier_budget(Tier::poster).triangles after culling: the caller shows
                 // the poster or the labelled placeholder; the image holds only the background
    invalid_size,
};

struct Tier0Stats {
    std::uint32_t meshes_drawn = 0;
    std::uint32_t triangles_submitted = 0; // after frustum culling, before facing rejection
    std::uint32_t triangles_drawn = 0;     // facing the camera and fully in front of it
};

// Renders `scene` (already update()d) with its camera into `out`. Triangles with a vertex at or
// behind the near plane are skipped rather than clipped: Tier 0 is a poster-quality stand-in, and
// the camera of a scene that fits the budget keeps its objects in front of it.
Tier0Status render_tier0(const StageScene& scene, int width, int height, Image& out,
                         Tier0Stats* stats = nullptr, diagnostics::TraceRecorder* trace = nullptr);

// Text alternative: the `alt` plus an automatic summary of the scene, what a screen reader reads
// and what the labelled placeholder shows. Deterministic.
[[nodiscard]] std::string describe_scene(const StageScene& scene, std::string_view alt);

} // namespace tessera::stage
