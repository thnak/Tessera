// SPDX-License-Identifier: MIT
//
// The renderer's YUV-to-RGB coefficients (yuv_conversion.hpp) against the published equations, for
// every matrix and range over a grid of codes.

#include "tessera/rendering/gpu/yuv_conversion.hpp"
#include "tessera/testing/err_stream.hpp"
#include "yuv_reference.hpp"

#include <algorithm>
#include <array>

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
                    matches = matches &&
                              near_rgb(convert(matrix, y, u, v), reference_rgb(y, u, v, info), 1);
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
    return failures == 0 ? 0 : 1;
}
