// SPDX-License-Identifier: MIT

#include "icc_profile.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <utility>

namespace tessera::rendering::image::detail {
namespace {

constexpr std::size_t kMaxTags = 128U;
constexpr std::size_t kMaxCurveEntries = 4096U;

[[nodiscard]] std::uint16_t read_u16_be(std::span<const std::uint8_t> bytes,
                                        std::size_t offset) noexcept {
    if (offset + 2U > bytes.size()) {
        return 0;
    }
    return static_cast<std::uint16_t>((bytes[offset] << 8U) | bytes[offset + 1U]);
}

[[nodiscard]] std::uint32_t read_u32_be(std::span<const std::uint8_t> bytes,
                                        std::size_t offset) noexcept {
    if (offset + 4U > bytes.size()) {
        return 0;
    }
    return (static_cast<std::uint32_t>(bytes[offset]) << 24U) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 2U]) << 8U) |
           static_cast<std::uint32_t>(bytes[offset + 3U]);
}

[[nodiscard]] double s15_fixed16(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    const auto raw = static_cast<std::int32_t>(read_u32_be(bytes, offset));
    return static_cast<double>(raw) / 65536.0;
}

[[nodiscard]] bool tag_is(std::span<const std::uint8_t> bytes, std::size_t offset,
                          std::string_view name) noexcept {
    return offset + 4U <= bytes.size() &&
           std::memcmp(bytes.data() + offset, name.data(), 4U) == 0;
}

struct Tag {
    std::size_t offset = 0;
    std::size_t size = 0;
    bool found = false;
};

[[nodiscard]] std::array<double, 9> multiply(const std::array<double, 9>& a,
                                              const std::array<double, 9>& b) noexcept {
    std::array<double, 9> out{};
    for (std::size_t row = 0; row < 3U; ++row) {
        for (std::size_t col = 0; col < 3U; ++col) {
            double value = 0.0;
            for (std::size_t k = 0; k < 3U; ++k) {
                value += a[row * 3U + k] * b[k * 3U + col];
            }
            out[row * 3U + col] = value;
        }
    }
    return out;
}

[[nodiscard]] std::array<double, 9> bradford_d50_to_d65() noexcept {
    constexpr std::array<double, 9> kBradford = {0.8951, 0.2664, -0.1614,
                                                 -0.7502, 1.7135, 0.0367,
                                                 0.0389, -0.0685, 1.0296};
    constexpr std::array<double, 9> kBradfordInverse = {0.9869929, -0.1470543, 0.1599627,
                                                        0.4323053, 0.5183603, 0.0492912,
                                                        -0.0085287, 0.0400428, 0.9684867};
    constexpr double kD50[3] = {0.9642, 1.0, 0.8249};
    constexpr double kD65[3] = {0.95047, 1.0, 1.08883};
    std::array<double, 3> cone_d50{};
    std::array<double, 3> cone_d65{};
    for (std::size_t row = 0; row < 3U; ++row) {
        for (std::size_t col = 0; col < 3U; ++col) {
            cone_d50[row] += kBradford[row * 3U + col] * kD50[col];
            cone_d65[row] += kBradford[row * 3U + col] * kD65[col];
        }
    }
    std::array<double, 9> scale{};
    for (std::size_t row = 0; row < 3U; ++row) {
        scale[row * 3U + row] = cone_d65[row] / cone_d50[row];
    }
    return multiply(kBradfordInverse, multiply(scale, kBradford));
}

// sRGB (linear D65 RGB) -> XYZ D65 inverse, i.e. XYZ D65 -> linear sRGB.
constexpr std::array<double, 9> kXyzD65ToSrgb = {3.2404542, -1.5371385, -0.4985314,
                                                 -0.9692660, 1.8760108, 0.0415560,
                                                 0.0556434, -0.2040259, 1.0572252};

[[nodiscard]] std::expected<IccProfile::Curve, ImageError>
parse_curve(std::span<const std::uint8_t> tag) {
    IccProfile::Curve curve;
    if (tag.size() < 12U) {
        return std::unexpected(ImageError::malformed);
    }
    if (tag_is(tag, 0U, "curv")) {
        const std::uint32_t count = read_u32_be(tag, 8U);
        if (count == 0U) {
            curve.kind = IccProfile::Curve::Kind::identity;
            return curve;
        }
        if (count == 1U) {
            if (tag.size() < 14U) {
                return std::unexpected(ImageError::malformed);
            }
            const double gamma = static_cast<double>(read_u16_be(tag, 12U)) / 256.0;
            if (!(gamma > 0.0)) {
                return std::unexpected(ImageError::malformed);
            }
            curve.kind = IccProfile::Curve::Kind::gamma;
            curve.gamma = gamma;
            return curve;
        }
        if (count > kMaxCurveEntries || tag.size() < 12U + static_cast<std::size_t>(count) * 2U) {
            return std::unexpected(ImageError::malformed);
        }
        curve.kind = IccProfile::Curve::Kind::table;
        curve.table.resize(count);
        for (std::uint32_t index = 0; index < count; ++index) {
            curve.table[index] =
                static_cast<double>(read_u16_be(tag, 12U + static_cast<std::size_t>(index) * 2U)) /
                65535.0;
        }
        return curve;
    }
    if (tag_is(tag, 0U, "para")) {
        if (tag.size() < 16U) {
            return std::unexpected(ImageError::malformed);
        }
        const std::uint16_t function = read_u16_be(tag, 8U);
        static constexpr std::array<std::size_t, 5> kParamCounts = {1, 3, 4, 5, 7};
        if (function >= kParamCounts.size()) {
            return std::unexpected(ImageError::unsupported_format);
        }
        const std::size_t needed = kParamCounts[function];
        if (tag.size() < 12U + needed * 4U) {
            return std::unexpected(ImageError::malformed);
        }
        curve.kind = IccProfile::Curve::Kind::parametric;
        curve.function = function;
        for (std::size_t index = 0; index < needed; ++index) {
            curve.params[index] = s15_fixed16(tag, 12U + index * 4U);
            if (!std::isfinite(curve.params[index])) {
                return std::unexpected(ImageError::malformed);
            }
        }
        return curve;
    }
    return std::unexpected(ImageError::unsupported_format);
}

[[nodiscard]] std::expected<std::array<double, 3>, ImageError>
parse_xyz(std::span<const std::uint8_t> tag) {
    if (tag.size() < 20U || !tag_is(tag, 0U, "XYZ ")) {
        return std::unexpected(ImageError::malformed);
    }
    std::array<double, 3> xyz = {s15_fixed16(tag, 8U), s15_fixed16(tag, 12U),
                                  s15_fixed16(tag, 16U)};
    for (const double value : xyz) {
        if (!std::isfinite(value) || std::abs(value) > 100.0) {
            return std::unexpected(ImageError::malformed);
        }
    }
    return xyz;
}

[[nodiscard]] Tag find_tag(std::span<const std::uint8_t> profile, std::size_t count,
                           std::string_view name, bool& malformed) {
    Tag tag;
    const std::size_t table = 132U;
    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t entry = table + index * 12U;
        if (!tag_is(profile, entry, name)) {
            continue;
        }
        const std::uint32_t offset = read_u32_be(profile, entry + 4U);
        const std::uint32_t size = read_u32_be(profile, entry + 8U);
        if (offset > profile.size() || size > profile.size() - offset) {
            malformed = true;
            return {};
        }
        tag.offset = offset;
        tag.size = size;
        tag.found = true;
        return tag;
    }
    return tag;
}

} // namespace

double IccProfile::Curve::evaluate(double value) const noexcept {
    value = std::clamp(value, 0.0, 1.0);
    double result = 0.0;
    switch (kind) {
    case Kind::identity:
        return value;
    case Kind::gamma:
        return std::pow(value, gamma);
    case Kind::table: {
        if (table.empty()) {
            return value;
        }
        const double position = value * static_cast<double>(table.size() - 1U);
        const auto lower = static_cast<std::size_t>(position);
        const std::size_t upper = std::min(lower + 1U, table.size() - 1U);
        const double fraction = position - static_cast<double>(lower);
        result = table[lower] + (table[upper] - table[lower]) * fraction;
        return result;
    }
    case Kind::parametric: {
        const double g = params[0];
        const double a = params[1];
        const double b = params[2];
        const double c = params[3];
        const double d = params[4];
        const double e = params[5];
        const double f = params[6];
        const double base = a * value + b;
        const auto gamma_of = [g](double x) {
            return x <= 0.0 ? 0.0 : std::pow(x, g);
        };
        switch (function) {
        case 0:
            return gamma_of(value);
        case 1:
            return gamma_of(base);
        case 2:
            return base <= 0.0 ? c : gamma_of(base) + c;
        case 3:
            return value >= d ? gamma_of(base) : c * value;
        case 4:
            return value >= d ? gamma_of(base) + e : c * value + f;
        default:
            return value;
        }
    }
    }
    return result;
}

std::expected<IccProfile, ImageError>
IccProfile::parse(std::span<const std::uint8_t> profile) {
    if (profile.size() < 132U) {
        return std::unexpected(ImageError::malformed);
    }
    if (!tag_is(profile, 36U, "acsp")) {
        return std::unexpected(ImageError::malformed);
    }
    if (!tag_is(profile, 16U, "RGB ") || !tag_is(profile, 20U, "XYZ ")) {
        return std::unexpected(ImageError::unsupported_format);
    }
    const std::uint32_t count = read_u32_be(profile, 128U);
    if (count == 0U || count > kMaxTags ||
        132U + static_cast<std::size_t>(count) * 12U > profile.size()) {
        return std::unexpected(ImageError::malformed);
    }
    bool malformed = false;
    const Tag r_xyz = find_tag(profile, count, "rXYZ", malformed);
    const Tag g_xyz = find_tag(profile, count, "gXYZ", malformed);
    const Tag b_xyz = find_tag(profile, count, "bXYZ", malformed);
    const Tag r_trc = find_tag(profile, count, "rTRC", malformed);
    const Tag g_trc = find_tag(profile, count, "gTRC", malformed);
    const Tag b_trc = find_tag(profile, count, "bTRC", malformed);
    if (malformed) {
        return std::unexpected(ImageError::malformed);
    }
    if (!r_xyz.found || !g_xyz.found || !b_xyz.found || !r_trc.found || !g_trc.found ||
        !b_trc.found) {
        return std::unexpected(ImageError::unsupported_format);
    }
    const auto red = parse_xyz(profile.subspan(r_xyz.offset, r_xyz.size));
    const auto green = parse_xyz(profile.subspan(g_xyz.offset, g_xyz.size));
    const auto blue = parse_xyz(profile.subspan(b_xyz.offset, b_xyz.size));
    if (!red.has_value() || !green.has_value() || !blue.has_value()) {
        return std::unexpected(ImageError::malformed);
    }
    auto red_curve = parse_curve(profile.subspan(r_trc.offset, r_trc.size));
    auto green_curve = parse_curve(profile.subspan(g_trc.offset, g_trc.size));
    auto blue_curve = parse_curve(profile.subspan(b_trc.offset, b_trc.size));
    if (!red_curve.has_value() || !green_curve.has_value() || !blue_curve.has_value()) {
        const ImageError error = !red_curve ? red_curve.error()
                                            : (!green_curve ? green_curve.error()
                                                            : blue_curve.error());
        return std::unexpected(error);
    }
    const std::array<double, 9> primaries = {
        red->at(0), green->at(0), blue->at(0), red->at(1), green->at(1), blue->at(1),
        red->at(2), green->at(2), blue->at(2)};
    IccProfile parsed;
    parsed.to_linear_srgb_ =
        multiply(kXyzD65ToSrgb, multiply(bradford_d50_to_d65(), primaries));
    for (double& value : parsed.to_linear_srgb_) {
        if (!std::isfinite(value)) {
            return std::unexpected(ImageError::malformed);
        }
    }
    parsed.curves_[0] = std::move(*red_curve);
    parsed.curves_[1] = std::move(*green_curve);
    parsed.curves_[2] = std::move(*blue_curve);
    return parsed;
}

std::expected<void, ImageError> IccProfile::apply(DecodedImage& image) const {
    const std::uint64_t expected = static_cast<std::uint64_t>(image.width) *
                                   static_cast<std::uint64_t>(image.height) * 4U;
    if (image.width == 0U || image.height == 0U || image.rgba.size() != expected) {
        return std::unexpected(ImageError::malformed);
    }
    constexpr std::size_t kLutSize = 4096U;
    std::array<std::uint8_t, kLutSize> encode{};
    for (std::size_t index = 0; index < kLutSize; ++index) {
        const double linear = static_cast<double>(index) / static_cast<double>(kLutSize - 1U);
        double encoded = linear <= 0.0031308 ? 12.92 * linear
                                             : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
        encoded = std::clamp(encoded, 0.0, 1.0);
        encode[index] = static_cast<std::uint8_t>(
            std::clamp<long>(std::lround(encoded * 255.0), 0L, 255L));
    }
    const auto encode_linear = [&encode](double linear) {
        const double clamped = std::clamp(linear, 0.0, 1.0);
        const auto index = static_cast<std::size_t>(
            std::min(static_cast<double>(kLutSize - 1U),
                     std::floor(clamped * static_cast<double>(kLutSize - 1U) + 0.5)));
        return encode[index];
    };
    const std::size_t pixels = static_cast<std::size_t>(image.width) * image.height;
    for (std::size_t pixel = 0; pixel < pixels; ++pixel) {
        const std::size_t offset = pixel * 4U;
        const double linear_in[3] = {
            std::clamp(curves_[0].evaluate(image.rgba[offset] / 255.0), 0.0, 1.0),
            std::clamp(curves_[1].evaluate(image.rgba[offset + 1U] / 255.0), 0.0, 1.0),
            std::clamp(curves_[2].evaluate(image.rgba[offset + 2U] / 255.0), 0.0, 1.0)};
        for (std::size_t channel = 0; channel < 3U; ++channel) {
            const double linear =
                to_linear_srgb_[channel * 3U] * linear_in[0] +
                to_linear_srgb_[channel * 3U + 1U] * linear_in[1] +
                to_linear_srgb_[channel * 3U + 2U] * linear_in[2];
            image.rgba[offset + channel] = encode_linear(linear);
        }
    }
    return {};
}

} // namespace tessera::rendering::image::detail

namespace tessera::rendering::image {

std::expected<DecodedImage, ImageError>
apply_icc_to_srgb(const DecodedImage& image, std::span<const std::uint8_t> icc_profile) {
    const auto parsed = detail::IccProfile::parse(icc_profile);
    if (!parsed.has_value()) {
        return std::unexpected(parsed.error());
    }
    DecodedImage converted = image;
    const auto applied = parsed->apply(converted);
    if (!applied.has_value()) {
        return std::unexpected(applied.error());
    }
    return converted;
}

} // namespace tessera::rendering::image
