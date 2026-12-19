// SPDX-License-Identifier: MIT

#include "color_relative.hpp"
#include "color_space_convert.hpp"
#include "color_spaces.hpp"
#include "color_spaces_internal.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/color/color_oklch.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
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

// Linear-light primaries to XYZ (CSS Color 4 sample code, D65 unless noted); kXyzToSrgb is the
// inverse of sRGB.
constexpr Mat3 kXyzToSrgb = {{{3.2409699419045226, -1.537383177570094, -0.4986107602930034},
                              {-0.9692436362808796, 1.8759675015077202, 0.04155505740717559},
                              {0.05563007969699366, -0.20397695888897652, 1.0569715142428786}}};
constexpr Mat3 kP3ToXyz = {{{0.4865709486482162, 0.26566769316909306, 0.1982172852343625},
                            {0.2289745640697488, 0.6917385218365064, 0.079286914093745},
                            {0.0, 0.04511338185890264, 1.043944368900976}}};
constexpr Mat3 kA98ToXyz = {{{0.5766690429101305, 0.1855582379065463, 0.1882286462349947},
                             {0.29734497525053605, 0.6273635662554661, 0.0752914584939978},
                             {0.02703136138641234, 0.07068885253582723, 0.9913375368376388}}};
constexpr Mat3 kRec2020ToXyz = {{{0.6369580483012914, 0.14461690358620832, 0.1688809751641721},
                                 {0.2627002120112671, 0.6779980715188708, 0.05930171646986196},
                                 {0.0, 0.028072693049087428, 1.060985057710791}}};
// ProPhoto is D50 native, like CSS `lab()`; the Bradford adaptation moves both to D65.
constexpr Mat3 kProPhotoToXyzD50 = {
    {{0.7977604896723027, 0.13518583717574031, 0.0313493495815248},
     {0.2880711282292934, 0.7118432178101014, 0.00008565396060525902},
     {0.0, 0.0, 0.8251046025104601}}};
constexpr Mat3 kD50ToD65 = {{{0.9554734527042182, -0.023098536874261423, 0.0632593086610217},
                             {-0.028369706963208136, 1.0099954580058226, 0.021041398966943008},
                             {0.012314001688319899, -0.020507696433477912, 1.3303659366080753}}};
constexpr Vec3 kD50White = {0.3457 / 0.3585, 1.0, (1.0 - 0.3457 - 0.3585) / 0.3585};

double gamma_to_linear(double v, double gamma) {
    return std::copysign(std::pow(std::abs(v), gamma), v);
}

double rec2020_to_linear(double v) {
    constexpr double alpha = 1.09929682680944;
    constexpr double beta = 0.018053968510807;
    const double magnitude = std::abs(v);
    const double linear = magnitude < beta * 4.5
                              ? magnitude / 4.5
                              : std::pow((magnitude + alpha - 1.0) / alpha, 1.0 / 0.45);
    return std::copysign(linear, v);
}

double srgb_to_linear_signed(double v) {
    return std::copysign(srgb_to_linear(std::abs(v)), v);
}

// OKLab of a linear-light sRGB triple that may lie outside 0..1 (Ottosson's matrices).
OklchColor linear_srgb_to_oklch(const Vec3& rgb) {
    const double l =
        std::cbrt(0.4122214708 * rgb[0] + 0.5363325363 * rgb[1] + 0.0514459929 * rgb[2]);
    const double m =
        std::cbrt(0.2119034982 * rgb[0] + 0.6806995451 * rgb[1] + 0.1073969566 * rgb[2]);
    const double s =
        std::cbrt(0.0883024619 * rgb[0] + 0.2817188376 * rgb[1] + 0.6299787005 * rgb[2]);
    const double lightness = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s;
    const double a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    const double b = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    OklchColor out;
    out.lightness = lightness;
    out.chroma = std::hypot(a, b);
    out.hue = std::fmod(std::atan2(b, a) * 180.0 / kPi + 360.0, 360.0);
    return out;
}

// An OKLCH colour as sRGB: in gamut as is, otherwise its chroma is cut at constant L and hue.
ColorRgba map_oklch(OklchColor color, float alpha) {
    color.lightness = std::clamp(color.lightness, 0.0, 1.0);
    color.chroma = std::max(color.chroma, 0.0);
    if (color.lightness <= 0.0 || color.lightness >= 1.0) {
        color.chroma = 0.0;
    } else if (!in_srgb_gamut(color)) {
        color.chroma = std::min(color.chroma, max_chroma_in_gamut(color.lightness, color.hue));
    }
    ColorRgba out = to_srgb(color);
    out.a = alpha;
    return out;
}

ColorRgba map_linear_srgb(const Vec3& rgb, float alpha) {
    constexpr double kEpsilon = 1e-6;
    const bool inside = std::all_of(
        rgb.begin(), rgb.end(), [&](double c) { return c >= -kEpsilon && c <= 1.0 + kEpsilon; });
    if (inside) {
        const auto encode = [](double c) {
            return static_cast<float>(linear_to_srgb(std::clamp(c, 0.0, 1.0)));
        };
        return ColorRgba{encode(rgb[0]), encode(rgb[1]), encode(rgb[2]), alpha};
    }
    return map_oklch(linear_srgb_to_oklch(rgb), alpha);
}

ColorRgba map_xyz_d65(const Vec3& xyz, float alpha) {
    return map_linear_srgb(multiply(kXyzToSrgb, xyz), alpha);
}

} // namespace

std::optional<SpaceComponent> read_space_component(std::string_view token) {
    if (token == "none") {
        return SpaceComponent{0.0, false, true};
    }
    const std::string text(token);
    char* end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || !std::isfinite(parsed)) {
        return std::nullopt;
    }
    const std::string_view suffix(end);
    if (suffix == "%") {
        return SpaceComponent{parsed, true, false};
    }
    if (!suffix.empty()) {
        return std::nullopt;
    }
    return SpaceComponent{parsed, false, false};
}

// `<number> | <percentage>` where 100% is `full`.
std::optional<double> scaled_component(std::string_view token, double full) {
    const auto component = read_space_component(token);
    if (!component) {
        return std::nullopt;
    }
    return component->percent ? component->value * full / 100.0 : component->value;
}

std::optional<double> hue_component(std::string_view token) {
    if (token == "none") {
        return 0.0;
    }
    const std::string text(token);
    char* end = nullptr;
    double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || !std::isfinite(value)) {
        return std::nullopt;
    }
    const std::string_view unit(end);
    if (unit == "grad") {
        value *= 0.9;
    } else if (unit == "rad") {
        value *= 180.0 / kPi;
    } else if (unit == "turn") {
        value *= 360.0;
    } else if (!unit.empty() && unit != "deg") {
        return std::nullopt;
    }
    return std::fmod(std::fmod(value, 360.0) + 360.0, 360.0);
}

std::optional<float> alpha_component(std::string_view token) {
    if (token == "none") {
        // A missing alpha is 1, not 0 (CSS Color 5 section 2.1): `none` in an alpha slot is the
        // way to say "the origin's alpha, ignored" without writing a keyword.
        return 1.0f;
    }
    const auto alpha = scaled_component(token, 1.0);
    if (!alpha) {
        return std::nullopt;
    }
    return static_cast<float>(std::clamp(*alpha, 0.0, 1.0));
}

std::optional<std::vector<std::string_view>> space_words(std::string_view text) {
    std::vector<std::string_view> out;
    std::size_t start = std::string_view::npos;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const bool space = i == text.size() || tessera::detail::is_css_whitespace(text[i]);
        if (i < text.size() && text[i] == ',') {
            return std::nullopt;
        }
        if (space) {
            if (start != std::string_view::npos) {
                out.push_back(text.substr(start, i - start));
                start = std::string_view::npos;
            }
        } else if (start == std::string_view::npos) {
            start = i;
        }
    }
    return out;
}

ColorRgba hwb_channels_to_rgb(double hue, double white, double black, float alpha) {
    if (white + black >= 1.0) {
        const auto gray = static_cast<float>(white / (white + black));
        return ColorRgba{gray, gray, gray, alpha};
    }
    // hsl(h 100% 50%) gives the pure hue; hwb scales it into the white/black bounds.
    const double h = hue / 60.0;
    const double x = 1.0 - std::abs(std::fmod(h, 2.0) - 1.0);
    const int sector = static_cast<int>(h) % 6;
    // Sector colours: (1,x,0) (x,1,0) (0,1,x) (0,x,1) (x,0,1) (1,0,x).
    const double pure[6][3] = {{1, x, 0}, {x, 1, 0}, {0, 1, x}, {0, x, 1}, {x, 0, 1}, {1, 0, x}};
    const double scale = 1.0 - white - black;
    return ColorRgba{static_cast<float>(pure[sector][0] * scale + white),
                     static_cast<float>(pure[sector][1] * scale + white),
                     static_cast<float>(pure[sector][2] * scale + white), alpha};
}

std::optional<ColorRgba> lab_family_channels(std::string_view name, const std::string_view* c,
                                             std::size_t count, float alpha) {
    if (count != 3) {
        return std::nullopt;
    }
    const bool polar = name == "lch" || name == "oklch";
    const bool ok = name == "oklab" || name == "oklch";
    const auto lightness = scaled_component(c[0], ok ? 1.0 : 100.0);
    const auto second = scaled_component(c[1], ok ? 0.4 : (polar ? 150.0 : 125.0));
    const auto third = polar ? hue_component(c[2]) : scaled_component(c[2], ok ? 0.4 : 125.0);
    if (!lightness || !second || !third) {
        return std::nullopt;
    }
    double a = *second;
    double b = *third;
    if (polar) {
        const double radians = *third * kPi / 180.0;
        a = std::max(*second, 0.0) * std::cos(radians);
        b = std::max(*second, 0.0) * std::sin(radians);
    }
    if (ok) {
        OklchColor color;
        color.lightness = *lightness;
        color.chroma = std::hypot(a, b);
        color.hue = std::fmod(std::atan2(b, a) * 180.0 / kPi + 360.0, 360.0);
        return map_oklch(color, alpha);
    }
    const double l = std::clamp(*lightness, 0.0, 100.0);
    constexpr double kappa = 24389.0 / 27.0;
    constexpr double epsilon = 216.0 / 24389.0;
    const double fy = (l + 16.0) / 116.0;
    const double fx = a / 500.0 + fy;
    const double fz = fy - b / 200.0;
    const auto inverse = [&](double f) {
        const double cubed = f * f * f;
        return cubed > epsilon ? cubed : (116.0 * f - 16.0) / kappa;
    };
    const Vec3 xyz_d50 = {inverse(fx) * kD50White[0],
                          (l > kappa * epsilon ? fy * fy * fy : l / kappa),
                          inverse(fz) * kD50White[2]};
    return map_xyz_d65(multiply(kD50ToD65, xyz_d50), alpha);
}

std::optional<ColorRgba> predefined(const std::string_view* c, std::size_t count, float alpha) {
    if (count != 4) {
        return std::nullopt;
    }
    const std::string_view space = c[0];
    Vec3 v{};
    for (std::size_t i = 0; i < 3; ++i) {
        const auto value = scaled_component(c[i + 1], 1.0);
        if (!value) {
            return std::nullopt;
        }
        v[i] = *value;
    }
    return predefined_channels_to_rgb(space, v, alpha);
}

// The one conversion a `color()` value and a substituted relative channel list share, so
// `color(srgb from red r g b)` is exactly the colour its channels name.
std::optional<ColorRgba> predefined_channels_to_rgb(std::string_view space, const Vec3& v,
                                                    float alpha) {
    if (space == "srgb") {
        return map_linear_srgb(
            {srgb_to_linear_signed(v[0]), srgb_to_linear_signed(v[1]), srgb_to_linear_signed(v[2])},
            alpha);
    }
    if (space == "srgb-linear") {
        return map_linear_srgb(v, alpha);
    }
    const auto each = [&](double (*transfer)(double)) {
        return Vec3{transfer(v[0]), transfer(v[1]), transfer(v[2])};
    };
    if (space == "display-p3") {
        return map_xyz_d65(multiply(kP3ToXyz, each(srgb_to_linear_signed)), alpha);
    }
    if (space == "a98-rgb") {
        return map_xyz_d65(
            multiply(kA98ToXyz, each([](double x) { return gamma_to_linear(x, 563.0 / 256.0); })),
            alpha);
    }
    if (space == "rec2020") {
        return map_xyz_d65(multiply(kRec2020ToXyz, each(rec2020_to_linear)), alpha);
    }
    if (space == "prophoto-rgb") {
        const Vec3 d50 =
            multiply(kProPhotoToXyzD50, each([](double x) { return gamma_to_linear(x, 1.8); }));
        return map_xyz_d65(multiply(kD50ToD65, d50), alpha);
    }
    if (space == "xyz" || space == "xyz-d65") {
        return map_xyz_d65(v, alpha);
    }
    if (space == "xyz-d50") {
        return map_xyz_d65(multiply(kD50ToD65, v), alpha);
    }
    return std::nullopt;
}

SpaceParse parse_color_space_function(std::string_view text, ColorRgba& color,
                                      const ColorContext& context, int depth) {
    const std::size_t open = text.find('(');
    if (open == std::string_view::npos || text.back() != ')') {
        return SpaceParse::NotSpaceFunction;
    }
    const std::string_view name = tessera::detail::trim(text.substr(0, open));
    if (name != "hwb" && name != "lab" && name != "lch" && name != "oklab" && name != "oklch" &&
        name != "color") {
        return SpaceParse::NotSpaceFunction;
    }
    std::string_view args = text.substr(open + 1, text.size() - open - 2);
    // CSS Color 5 relative syntax first: `from <color>` cannot be read by the absolute grammar
    // below, and a relative call whose origin does not resolve is invalid, not a fallthrough.
    {
        std::string_view body = args;
        std::string_view alpha_body;
        int scan_depth = 0;
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (args[i] == '(') {
                ++scan_depth;
            } else if (args[i] == ')') {
                --scan_depth;
            } else if (args[i] == '/' && scan_depth == 0) {
                body = args.substr(0, i);
                alpha_body = tessera::detail::trim(args.substr(i + 1));
                break;
            }
        }
        if (starts_relative_origin(tessera::detail::trim(body), 0)) {
            const auto relative = relative_color(name, body, alpha_body, context, depth);
            if (!relative) {
                return SpaceParse::Invalid;
            }
            color = *relative;
            return SpaceParse::Ok;
        }
    }
    float alpha = 1.0f;
    const std::size_t slash = args.find('/');
    if (slash != std::string_view::npos) {
        const auto parsed = alpha_component(tessera::detail::trim(args.substr(slash + 1)));
        if (!parsed) {
            return SpaceParse::Invalid;
        }
        alpha = *parsed;
        args = args.substr(0, slash);
    }
    const auto parts = space_words(args);
    if (!parts) {
        return SpaceParse::Invalid;
    }
    std::optional<ColorRgba> result;
    if (name == "color") {
        result = predefined(parts->data(), parts->size(), alpha);
    } else if (name == "hwb") {
        if (parts->size() == 3) {
            const auto hue = hue_component((*parts)[0]);
            // A bare number is a percentage point count, as for hsl(): 100 and 100% agree.
            const auto white = scaled_component((*parts)[1], 100.0);
            const auto black = scaled_component((*parts)[2], 100.0);
            if (hue && white && black) {
                result = hwb_channels_to_rgb(*hue, std::clamp(*white / 100.0, 0.0, 1.0),
                                             std::clamp(*black / 100.0, 0.0, 1.0), alpha);
            }
        }
    } else {
        result = lab_family_channels(name, parts->data(), parts->size(), alpha);
    }
    if (!result) {
        return SpaceParse::Invalid;
    }
    color = *result;
    return SpaceParse::Ok;
}

} // namespace tessera::ui::style::detail
