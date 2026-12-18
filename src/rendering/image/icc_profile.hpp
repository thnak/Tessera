// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_metadata.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace tessera::rendering::image::detail {

// Parsed matrix/TRC RGB ICC profile reduced to a single RGB -> linear sRGB matrix and one tone
// curve per channel. Parsing is bounded (tag count, curve table length) and allocation happens only
// for LUT curves; applying the transform to pixels does not allocate.
class IccProfile {
public:
    [[nodiscard]] static std::expected<IccProfile, ImageError>
    parse(std::span<const std::uint8_t> profile);

    [[nodiscard]] std::expected<void, ImageError> apply(DecodedImage& image) const;

    struct Curve {
        enum class Kind : std::uint8_t { identity, gamma, table, parametric };
        Kind kind = Kind::identity;
        double gamma = 1.0;
        std::vector<double> table;
        std::uint16_t function = 0;
        std::array<double, 7> params{};

        [[nodiscard]] double evaluate(double value) const noexcept;
    };

private:
    std::array<double, 9> to_linear_srgb_{}; // row-major 3x3
    std::array<Curve, 3> curves_{};
};

} // namespace tessera::rendering::image::detail
