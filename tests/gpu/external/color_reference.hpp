// SPDX-License-Identifier: MIT
//
// The CPU reference for wide-gamut and HDR video (issue #1902): the published equations in double
// precision, independent of the shader. It derives the gamut matrix from the primaries and the tone
// curve from its end points, where batched2d.frag holds rounded constants.
//
// PQ is SMPTE ST 2084 and HLG is ARIB STD-B67, both as in Rec. ITU-R BT.2100-3 tables 4 and 5. The
// tone curve is the EETF of Rep. ITU-R BT.2408-8 annex 5 (formerly in BT.2390) on maxRGB. The gamut
// conversion is Rep. ITU-R BT.2407 section 2. The display curve is IEC 61966-2-1 (sRGB).

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace tessera::testing::external {

using Light = std::array<double, 3>;
using Matrix3 = std::array<Light, 3>;

inline constexpr double kPeakNits = 1000.0; // assumed mastering display, and the HLG one
inline constexpr double kWhiteNits = 203.0; // HDR reference white, shown as SDR white

inline double st2084_eotf(double signal) {
    const double power = std::pow(signal, 32.0 / 2523.0);
    const double ratio =
        std::max(power - 3424.0 / 4096.0, 0.0) / (2413.0 / 128.0 - 2392.0 / 128.0 * power);
    return 10000.0 * std::pow(ratio, 16384.0 / 2610.0);
}

inline double st2084_inverse_eotf(double nits) {
    const double power = std::pow(nits / 10000.0, 2610.0 / 16384.0);
    return std::pow((3424.0 / 4096.0 + 2413.0 / 128.0 * power) / (1.0 + 2392.0 / 128.0 * power),
                    2523.0 / 32.0);
}

// The HLG EOTF of a kPeakNits display without black lift: inverse OETF per channel, then the OOTF.
inline Light hlg_eotf(const Light& signal) {
    const double a = 0.17883277;
    const double b = 1.0 - 4.0 * a;
    const double c = 0.5 - a * std::log(4.0 * a);
    Light scene{};
    for (std::size_t index = 0; index < 3; ++index) {
        const double value = signal[index];
        scene[index] = value <= 0.5 ? value * value / 3.0 : (std::exp((value - c) / a) + b) / 12.0;
    }
    const double luminance = 0.2627 * scene[0] + 0.6780 * scene[1] + 0.0593 * scene[2];
    const double gain = kPeakNits * std::pow(luminance, 1.2 - 1.0);
    return {gain * scene[0], gain * scene[1], gain * scene[2]};
}

// Steps 1 to 5 of the annex for one light value, with both blacks at 0. A source that peaks below
// reference white has nothing to compress.
inline double eetf_nits(double nits, double peak = kPeakNits) {
    if (peak <= kWhiteNits) {
        return nits;
    }
    const double source = st2084_inverse_eotf(peak);
    const double e1 = std::min(st2084_inverse_eotf(nits) / source, 1.0);
    const double max_lum = st2084_inverse_eotf(kWhiteNits) / source;
    const double knee = 1.5 * max_lum - 0.5;
    double e2 = e1;
    if (e1 >= knee) {
        const double t = (e1 - knee) / (1.0 - knee);
        e2 = (2.0 * std::pow(t, 3) - 3.0 * std::pow(t, 2) + 1.0) * knee +
             (std::pow(t, 3) - 2.0 * std::pow(t, 2) + t) * (1.0 - knee) +
             (-2.0 * std::pow(t, 3) + 3.0 * std::pow(t, 2)) * max_lum;
    }
    return st2084_eotf(e2 * source);
}

inline Matrix3 inverse(const Matrix3& m) {
    const auto minor = [&m](std::size_t row, std::size_t column) {
        const std::size_t r0 = (row + 1) % 3;
        const std::size_t r1 = (row + 2) % 3;
        const std::size_t c0 = (column + 1) % 3;
        const std::size_t c1 = (column + 2) % 3;
        return m[r0][c0] * m[r1][c1] - m[r0][c1] * m[r1][c0];
    };
    const double determinant =
        m[0][0] * minor(0, 0) + m[0][1] * minor(0, 1) + m[0][2] * minor(0, 2);
    Matrix3 out{};
    for (std::size_t row = 0; row < 3; ++row) {
        for (std::size_t column = 0; column < 3; ++column) {
            out[row][column] = minor(column, row) / determinant;
        }
    }
    return out;
}

inline Light multiply(const Matrix3& m, const Light& v) {
    Light out{};
    for (std::size_t row = 0; row < 3; ++row) {
        out[row] = m[row][0] * v[0] + m[row][1] * v[1] + m[row][2] * v[2];
    }
    return out;
}

// Linear RGB to XYZ for primaries given as x, y pairs and a D65 white.
inline Matrix3 rgb_to_xyz(const std::array<std::array<double, 2>, 3>& primaries) {
    Matrix3 m{};
    for (std::size_t index = 0; index < 3; ++index) {
        const double x = primaries[index][0];
        const double y = primaries[index][1];
        m[0][index] = x / y;
        m[1][index] = 1.0;
        m[2][index] = (1.0 - x - y) / y;
    }
    const Light white{0.3127 / 0.3290, 1.0, (1.0 - 0.3127 - 0.3290) / 0.3290};
    const Light scale = multiply(inverse(m), white);
    for (Light& row : m) {
        for (std::size_t index = 0; index < 3; ++index) {
            row[index] *= scale[index];
        }
    }
    return m;
}

inline Light bt2020_to_bt709(const Light& light) {
    static const Matrix3 kTo709 =
        inverse(rgb_to_xyz({{{0.640, 0.330}, {0.300, 0.600}, {0.150, 0.060}}}));
    static const Matrix3 kFrom2020 = rgb_to_xyz({{{0.708, 0.292}, {0.170, 0.797}, {0.131, 0.046}}});
    return multiply(kTo709, multiply(kFrom2020, light));
}

inline double srgb_eotf(double signal) {
    return signal <= 0.04045 ? signal / 12.92 : std::pow((signal + 0.055) / 1.055, 2.4);
}

inline double srgb_inverse_eotf(double light) {
    return light <= 0.0031308 ? light * 12.92 : 1.055 * std::pow(light, 1.0 / 2.4) - 0.055;
}

enum class ReferenceTransfer { Sdr, Pq, Hlg };

// The whole path from a decoded non-linear signal, in 0..1, to the sRGB signal the target holds.
inline Light reference_sdr(const Light& signal, ReferenceTransfer transfer, bool bt2020,
                           double peak_nits = kPeakNits) {
    Light light{};
    if (transfer == ReferenceTransfer::Sdr) {
        light = {srgb_eotf(signal[0]), srgb_eotf(signal[1]), srgb_eotf(signal[2])};
    } else {
        light = transfer == ReferenceTransfer::Hlg
                    ? hlg_eotf(signal)
                    : Light{st2084_eotf(signal[0]), st2084_eotf(signal[1]), st2084_eotf(signal[2])};
        const double peak = std::max({light[0], light[1], light[2]});
        const double scale = peak > 0.0 ? eetf_nits(peak, peak_nits) / peak / kWhiteNits : 0.0;
        light = {light[0] * scale, light[1] * scale, light[2] * scale};
    }
    if (bt2020) {
        light = bt2020_to_bt709(light);
    }
    for (double& channel : light) {
        channel = srgb_inverse_eotf(std::clamp(channel, 0.0, 1.0));
    }
    return light;
}

} // namespace tessera::testing::external
