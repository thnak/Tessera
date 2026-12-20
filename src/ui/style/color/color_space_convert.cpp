// SPDX-License-Identifier: MIT

// The forward (sRGB -> space) half of the colour conversions, for CSS Color 5 relative colour
// syntax (`oklch(from red l c h)` takes red's channels in `oklch`'s space) and for the
// non-sRGB `color-mix()` interpolation spaces. The matrices are the CSS Color 4 sample code,
// the inverses of the ones `color_spaces.cpp` maps a space value back to sRGB with, so a round
// trip through a space returns the colour it started from.

#include "color_space_convert.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/color/color_oklch.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace tessera::ui::style::detail {
namespace {

using Vec3 = std::array<double, 3>;
using Mat3 = std::array<Vec3, 3>;

constexpr double kPi = 3.14159265358979323846;

Vec3 multiply(const Mat3& matrix, const Vec3& v) {
    return {matrix[0][0] * v[0] + matrix[0][1] * v[1] + matrix[0][2] * v[2],
            matrix[1][0] * v[0] + matrix[1][1] * v[1] + matrix[1][2] * v[2],
            matrix[2][0] * v[0] + matrix[2][1] * v[1] + matrix[2][2] * v[2]};
}

// The inverses of the space -> sRGB matrices in `color_spaces.cpp`: linear sRGB -> XYZ D65, and
// the reverse of its Bradford D50 -> D65 adaptation (`lab()` is D50 native).
constexpr Mat3 kSrgbToXyzD65 = {{{0.4123907992659593, 0.357584339383878, 0.1804807884018343},
                                 {0.2126390058715103, 0.715168678767756, 0.0721923153607337},
                                 {0.0193308187155918, 0.119194779794626, 0.9505321522496607}}};
constexpr Mat3 kD65ToD50 = {{{1.047929760567796, 0.022946950150051, -0.050192316470654},
                             {0.029627803023954, 0.990434370100120, -0.017073767783173},
                             {-0.009243028938202, 0.015055225081509, 0.751874275414318}}};
constexpr Vec3 kD50White = {0.3457 / 0.3585, 1.0, (1.0 - 0.3457 - 0.3585) / 0.3585};

double gamma_to_linear(double v, double gamma) {
    return std::copysign(std::pow(std::abs(v), gamma), v);
}

// The display-referred sRGB encoding of a signed linear channel: P3 stores its primaries with the
// sRGB transfer function, and `color_spaces.cpp` reads them back through the signed form.
double linear_to_srgb_signed(double linear) {
    const double magnitude = std::abs(linear);
    const double encoded =
        magnitude <= 0.0031308 ? magnitude * 12.92 : 1.055 * std::pow(magnitude, 1.0 / 2.4) - 0.055;
    return std::copysign(encoded, linear);
}

double linear_to_rec2020(double v) {
    constexpr double alpha = 1.09929682680944;
    constexpr double beta = 0.018053968510807;
    const double magnitude = std::abs(v);
    const double encoded = magnitude <= beta * 4.5
                               ? magnitude * 4.5
                               : alpha * std::pow(magnitude, 0.45) - (alpha - 1.0);
    return std::copysign(encoded, v);
}

// `hwb()` saturation and lightness of an sRGB colour: whiteness is the smallest channel, blackness
// one minus the largest, and the hue is the HSL hue. An achromatic colour took hue 0 in the
// reverse direction of `hwb_to_rgb`, so 0 is what it converts back to.
Vec3 srgb_to_hwb(const ColorRgba& color) {
    const double r = color.r;
    const double g = color.g;
    const double b = color.b;
    const double highest = std::max({r, g, b});
    const double lowest = std::min({r, g, b});
    double hue = 0.0;
    if (highest != lowest) {
        const double span = highest - lowest;
        if (highest == r) {
            hue = std::fmod(60.0 * ((g - b) / span) + 360.0, 360.0);
        } else if (highest == g) {
            hue = 60.0 * ((b - r) / span) + 120.0;
        } else {
            hue = 60.0 * ((r - g) / span) + 240.0;
        }
    }
    return {hue, lowest * 100.0, (1.0 - highest) * 100.0};
}

} // namespace

std::optional<SpaceChannels> srgb_to_space_channels(const ColorRgba& color,
                                                    std::string_view space) {
    SpaceChannels channels;
    channels.alpha = color.a;
    if (space == "srgb") {
        channels.value = {color.r, color.g, color.b};
        return channels;
    }
    if (space == "srgb-linear") {
        channels.value = {srgb_to_linear(color.r), srgb_to_linear(color.g),
                          srgb_to_linear(color.b)};
        return channels;
    }
    if (space == "hwb") {
        channels.value = srgb_to_hwb(color);
        return channels;
    }
    if (space == "oklab" || space == "oklch") {
        const OklchColor oklch = to_oklch(color);
        if (space == "oklch") {
            channels.value = {oklch.lightness, std::max(oklch.chroma, 0.0),
                              oklch.chroma <= 0.0 ? 0.0 : oklch.hue};
        } else {
            const double radians = oklch.hue * kPi / 180.0;
            channels.value = {oklch.lightness, oklch.chroma * std::cos(radians),
                              oklch.chroma * std::sin(radians)};
        }
        return channels;
    }
    if (space == "lab" || space == "lch") {
        const Vec3 linear{srgb_to_linear(color.r), srgb_to_linear(color.g),
                          srgb_to_linear(color.b)};
        const Vec3 xyz_d50 = multiply(kD65ToD50, multiply(kSrgbToXyzD65, linear));
        const auto f = [](double ratio) {
            constexpr double kEpsilon = 216.0 / 24389.0;
            return ratio > kEpsilon ? std::cbrt(ratio) : (24389.0 / 27.0 * ratio + 16.0) / 116.0;
        };
        const double fx = f(xyz_d50[0] / kD50White[0]);
        const double fy = f(xyz_d50[1] / kD50White[1]);
        const double fz = f(xyz_d50[2] / kD50White[2]);
        const double lightness = 116.0 * fy - 16.0;
        const double a = 500.0 * (fx - fy);
        const double b = 200.0 * (fy - fz);
        if (space == "lab") {
            channels.value = {lightness, a, b};
        } else {
            channels.value = {lightness, std::hypot(a, b),
                              std::hypot(a, b) <= 0.0
                                  ? 0.0
                                  : std::fmod(std::atan2(b, a) * 180.0 / kPi + 360.0, 360.0)};
        }
        return channels;
    }
    // The remaining `color()` spaces: undo the transfer function `predefined` applied, then undo
    // its matrix. `xyz-d50` adapts the other way, so D65 first.
    const Vec3 linear{srgb_to_linear(color.r), srgb_to_linear(color.g), srgb_to_linear(color.b)};
    const Vec3 xyz = multiply(kSrgbToXyzD65, linear);
    if (space == "xyz" || space == "xyz-d65") {
        channels.value = xyz;
        return channels;
    }
    if (space == "xyz-d50") {
        channels.value = multiply(kD65ToD50, xyz);
        return channels;
    }
    // The inverses of the primaries matrices in `color_spaces.cpp`, so the trip out and back is
    // the identity for an in-gamut colour.
    constexpr Mat3 kXyzToP3 = {{{2.493496911941425, -0.9313836179191237, -0.4027107844507168},
                                {-0.8294889695615747, 1.7626640603183459, 0.023624685841943584},
                                {0.03584583024378436, -0.07617238926804176, 0.9568845240076871}}};
    constexpr Mat3 kXyzToA98 = {{{2.0415879038107465, -0.5650069742788597, -0.3447313507783296},
                                 {-0.9692436362808796, 1.8759675015077202, 0.04155505740717573},
                                 {0.013444280632031149, -0.11836239223101837, 1.0151749943912054}}};
    constexpr Mat3 kXyzToRec2020 = {
        {{1.7166511879712671, -0.3556707837763923, -0.2533662813736597},
         {-0.6666843518324891, 1.6164812366349393, 0.015768545813911145},
         {0.017639857445310863, -0.04277061325780853, 0.9421031212354736}}};
    constexpr Mat3 kXyzD50ToProPhoto = {
        {{1.345798973102828, -0.25558010007997534, -0.051106285067534},
         {-0.5446224939028346, 1.508232741313278, 0.020536032391479723},
         {0.0, 0.0, 1.2119675456389454}}};
    if (space == "display-p3") {
        const Vec3 p3 = multiply(kXyzToP3, xyz);
        channels.value = {linear_to_srgb_signed(p3[0]), linear_to_srgb_signed(p3[1]),
                          linear_to_srgb_signed(p3[2])};
        return channels;
    }
    if (space == "a98-rgb") {
        const Vec3 rgb = multiply(kXyzToA98, xyz);
        const auto encode = [](double channel) { return gamma_to_linear(channel, 256.0 / 563.0); };
        channels.value = {encode(rgb[0]), encode(rgb[1]), encode(rgb[2])};
        return channels;
    }
    if (space == "rec2020") {
        const Vec3 rgb = multiply(kXyzToRec2020, xyz);
        channels.value = {linear_to_rec2020(rgb[0]), linear_to_rec2020(rgb[1]),
                          linear_to_rec2020(rgb[2])};
        return channels;
    }
    if (space == "prophoto-rgb") {
        const Vec3 xyz_d50 = multiply(kD65ToD50, xyz);
        const Vec3 rgb = multiply(kXyzD50ToProPhoto, xyz_d50);
        const auto encode = [](double channel) { return gamma_to_linear(channel, 1.0 / 1.8); };
        channels.value = {encode(rgb[0]), encode(rgb[1]), encode(rgb[2])};
        return channels;
    }
    return std::nullopt;
}

std::optional<MixSpace> parse_mix_space(std::string_view text) {
    const std::string name = tessera::detail::lower(tessera::detail::trim(text));
    if (name == "srgb" || name == "srgb-linear" || name == "oklab" || name == "lab") {
        return MixSpace{name == "srgb"          ? "srgb"
                        : name == "srgb-linear" ? "srgb-linear"
                        : name == "oklab"       ? "oklab"
                                                : "lab",
                        false};
    }
    if (name == "oklch" || name == "lch" || name == "hwb") {
        return MixSpace{name == "oklch" ? "oklch" : (name == "lch" ? "lch" : "hwb"), true};
    }
    return std::nullopt;
}

namespace {

// The shorter-arc midpoint of two hues, with a powerless (achromatic) hue taking the other's.
// Powerless is not "hue 0": converting a grey through `srgb_to_space_channels` already reports
// hue 0 for it, so the caller passes the chroma/whiteness test in instead.
double mix_hue(double first_hue, bool first_powerless, double second_hue, bool second_powerless,
               double t) {
    if (first_powerless) {
        return second_hue;
    }
    if (second_powerless) {
        return first_hue;
    }
    double delta = std::fmod(second_hue - first_hue + 540.0, 360.0) - 180.0;
    if (delta == -180.0) {
        delta = 180.0; // an exact opposite is ambiguous; CSS takes the positive arc
    }
    return std::fmod(first_hue + delta * t + 360.0, 360.0);
}

} // namespace

ColorRgba mix_in_space(const ColorRgba& first, const ColorRgba& second, double t, MixSpace space) {
    const double alpha = first.a + (second.a - first.a) * t;
    if (alpha <= 0.0) {
        return ColorRgba{second.r, second.g, second.b, 0.0f};
    }
    const auto blend = [&](double a, double b) {
        return (a * first.a + (b * second.a - a * first.a) * t) / alpha;
    };
    const auto finish = [&](double r, double g, double b) {
        return ColorRgba{static_cast<float>(r), static_cast<float>(g), static_cast<float>(b),
                         static_cast<float>(alpha)};
    };

    if (space.name == "srgb") {
        return finish(blend(first.r, second.r), blend(first.g, second.g), blend(first.b, second.b));
    }
    if (space.name == "srgb-linear") {
        const auto to_linear = [](float channel) { return srgb_to_linear(channel); };
        const auto to_encoded = [](double channel) { return linear_to_srgb(channel); };
        return finish(to_encoded(blend(to_linear(first.r), to_linear(second.r))),
                      to_encoded(blend(to_linear(first.g), to_linear(second.g))),
                      to_encoded(blend(to_linear(first.b), to_linear(second.b))));
    }

    const auto first_channels = srgb_to_space_channels(first, space.name);
    const auto second_channels = srgb_to_space_channels(second, space.name);
    if (!first_channels || !second_channels) {
        return second; // unreachable: `parse_mix_space` only yields spaces the converter knows
    }
    const auto& f = first_channels->value;
    const auto& s = second_channels->value;

    if (space.name == "oklab") {
        // `oklab` is rectangular, so its (a, b) pair interpolates directly. (`oklch` below is
        // polar: CSS Color 5 section 4.1 interpolates its hue along the shorter arc, which is
        // why an `oklch` mix of red and blue differs from the `oklab` one.)
        OklchColor mixed;
        mixed.lightness = blend(f[0], s[0]);
        const double a = blend(f[1], s[1]);
        const double b = blend(f[2], s[2]);
        mixed.chroma = std::sqrt(a * a + b * b);
        mixed.hue = std::atan2(b, a) * 180.0 / kPi;
        if (mixed.hue < 0.0) {
            mixed.hue += 360.0;
        }
        const ColorRgba rgb = to_srgb(mixed);
        return finish(rgb.r, rgb.g, rgb.b);
    }
    if (space.polar) {
        bool first_powerless = false;
        bool second_powerless = false;
        if (space.name == "hwb") {
            // `hwb` hue is powerless when white + black >= 100% (the colour is a grey).
            first_powerless = f[1] + f[2] >= 100.0;
            second_powerless = s[1] + s[2] >= 100.0;
        } else {
            first_powerless = f[1] <= 0.0;
            second_powerless = s[1] <= 0.0;
        }
        const double lightness = blend(f[0], s[0]);
        const double second_channel = blend(f[1], s[1]);
        // Channel order differs by space: `hwb` is (H, W, B) so its hue is channel 0, while
        // `oklch`/`lch` are (L, C, H) with the hue last.
        const std::size_t hue_index = space.name == "hwb" ? 0 : 2;
        const double hue =
            mix_hue(f[hue_index], first_powerless, s[hue_index], second_powerless, t);
        // The hue arc is blended unpremultiplied: CSS interpolates polar hues with the
        // premultiplied weights folded in, but a powerless side already took the other's hue,
        // and premultiplying an angle would skew the shorter arc when alphas differ.
        const ColorParseResult mixed = parse_color(
            (space.name == "hwb"
                 ? "hwb(" + std::to_string(hue) + " " + std::to_string(second_channel) + "% " +
                       std::to_string(blend(f[2], s[2])) + "%)"
                 : (space.name == "lch" ? "lch(" : "oklch(") + std::to_string(lightness) + " " +
                       std::to_string(second_channel) + " " + std::to_string(hue) + ")"));
        if (!mixed.ok) {
            return second; // unreachable for the finite channels a mix produces
        }
        return finish(mixed.color.r, mixed.color.g, mixed.color.b);
    }
    // `lab`: rectangular, through the `lab()` grammar (which clamps L and gamut-maps).
    const ColorParseResult mixed = parse_color("lab(" + std::to_string(blend(f[0], s[0])) + " " +
                                               std::to_string(blend(f[1], s[1])) + " " +
                                               std::to_string(blend(f[2], s[2])) + ")");
    if (!mixed.ok) {
        return second;
    }
    return finish(mixed.color.r, mixed.color.g, mixed.color.b);
}

} // namespace tessera::ui::style::detail
