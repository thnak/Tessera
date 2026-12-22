// SPDX-License-Identifier: MIT
//
// The renderer's YUV-to-RGB coefficients (yuv_conversion.hpp) against the published equations, for
// every matrix and range over a grid of codes; the colour description it hands the shader; and the
// HDR reference of the pixel tests against the values its standards publish.

#include "tessera/rendering/gpu/yuv_conversion.hpp"
#include "tessera/testing/err_stream.hpp"
#include "yuv_reference.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace {

using namespace tessera::rendering;
using namespace tessera::testing::external;

Rgb convert(const gpu::YuvToRgb& matrix, int y, int u, int v) {
    const std::array<double, 4> yuv{y / 255.0, u / 255.0, v / 255.0, 1.0};
    const auto channel = [&](const std::array<float, 4>& row) {
        double value = 0.0;
        for (std::size_t index = 0; index < row.size(); ++index) {
            value += static_cast<double>(row[index]) * yuv[index];
        }
        return static_cast<int>(std::clamp(value, 0.0, 1.0) * 255.0 + 0.5);
    };
    return {channel(matrix.red), channel(matrix.green), channel(matrix.blue)};
}

} // namespace

int main() {
    int failures = 0;
    const auto expect = [&](bool condition, const char* what) {
        if (!condition) {
            tessera::testing::err() << "yuv_conversion: FAIL " << what << "\n";
            ++failures;
        }
    };
    for (const rhi::YuvColorInfo info : kColorInfos) {
        const gpu::YuvToRgb matrix = gpu::yuv_to_rgb(info);
        bool matches = true;
        for (int y = 0; y < 256; y += 15) {
            for (int u = 0; u < 256; u += 15) {
                for (int v = 0; v < 256; v += 15) {
                    matches = matches && near_rgb(convert(matrix, y, u, v),
                                                  rgb_codes(reference_signal(y, u, v, info)), 1);
                }
            }
        }
        expect(matches, "coefficients differ from the published equations");
        const bool limited = info.range == rhi::YuvRange::Limited;
        expect(convert(matrix, limited ? 16 : 0, 128, 128) == Rgb{0, 0, 0}, "black");
        expect(convert(matrix, limited ? 235 : 255, 128, 128) == Rgb{255, 255, 255}, "white");
    }
    // BT.709 limited full red is Y 63, Cb 102, Cr 240.
    expect(near_rgb(convert(gpu::yuv_to_rgb({}), 63, 102, 240), {255, 0, 0}, 2), "BT.709 red");

    // The colour description. Quarter texels, because a co-sited chroma sample is half a luma texel
    // before the middle of its block.
    const auto block = [](rhi::YuvColorInfo info) {
        gpu::Nv12PushConstants push;
        push.set_color(info);
        return push;
    };
    using Offset = std::array<float, 2>;
    expect(block({}).chroma_offset == Offset{0.25f, 0.0f}, "the default siting is left");
    rhi::YuvColorInfo sited;
    sited.siting = rhi::ChromaSiting::Center;
    expect(block(sited).chroma_offset == Offset{0.0f, 0.0f}, "centre siting");
    sited.siting = rhi::ChromaSiting::TopLeft;
    expect(block(sited).chroma_offset == Offset{0.25f, 0.25f}, "top-left siting");
    expect(block({}).wide_gamut == 0.0f && block({}).transfer == 0.0f, "BT.709 stays unconverted");
    expect(block({rhi::YuvMatrix::Bt601}).wide_gamut == 0.0f, "BT.601 stays unconverted");
    expect(block({rhi::YuvMatrix::Bt2020}).wide_gamut == 1.0f, "the BT.2020 matrix implies them");
    rhi::YuvColorInfo named{rhi::YuvMatrix::Bt2020, rhi::YuvRange::Limited,
                            rhi::YuvPrimaries::Bt709};
    expect(block(named).wide_gamut == 0.0f, "named primaries win over the matrix");
    rhi::YuvColorInfo hdr;
    hdr.transfer = rhi::YuvTransfer::Hlg;
    expect(block(hdr).wide_gamut == 1.0f && block(hdr).transfer == 2.0f, "HDR implies BT.2020");

    // Rep. ITU-R BT.2408 table 1: reference white is 203 cd/m2, 58% PQ and 75% HLG.
    const auto close = [](double a, double b, double tolerance) {
        return std::abs(a - b) <= tolerance;
    };
    expect(close(st2084_inverse_eotf(203.0), 0.58, 0.005), "58% PQ is reference white");
    expect(close(st2084_eotf(1.0), 10000.0, 1e-6) && st2084_eotf(0.0) == 0.0, "the PQ range");
    expect(close(st2084_eotf(st2084_inverse_eotf(100.0)), 100.0, 1e-9), "PQ round trip");
    expect(close(hlg_eotf({0.75, 0.75, 0.75})[1], 203.0, 1.0), "75% HLG is reference white");
    expect(close(hlg_eotf({1.0, 1.0, 1.0})[1], 1000.0, 0.01), "the HLG peak");
    // The curve: identity below the knee, monotonic, and the mastering peak becomes SDR white.
    expect(close(eetf_nits(20.0), 20.0, 1e-9), "the tone curve keeps dark values");
    expect(close(eetf_nits(kPeakNits), kWhiteNits, 1e-6), "the tone curve ends at SDR white");
    bool monotonic = true;
    for (double nits = 1.0; nits < kPeakNits; nits += 1.0) {
        monotonic = monotonic && eetf_nits(nits + 1.0) > eetf_nits(nits);
    }
    expect(monotonic, "the tone curve is monotonic");
    // Rep. ITU-R BT.2407 equation 1, published to four digits.
    const Light red = bt2020_to_bt709({1.0, 0.0, 0.0});
    const Light green = bt2020_to_bt709({0.0, 1.0, 0.0});
    const Light blue = bt2020_to_bt709({0.0, 0.0, 1.0});
    const auto near_light = [&](const Light& a, const Light& b) {
        return close(a[0], b[0], 5.1e-5) && close(a[1], b[1], 5.1e-5) && close(a[2], b[2], 5.1e-5);
    };
    expect(near_light(red, {1.6605, -0.1246, -0.0182}), "BT.2020 red in BT.709");
    expect(near_light(green, {-0.5876, 1.1329, -0.1006}), "BT.2020 green in BT.709");
    expect(near_light(blue, {-0.0728, -0.0083, 1.1187}), "BT.2020 blue in BT.709");
    return failures == 0 ? 0 : 1;
}
