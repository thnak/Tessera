// SPDX-License-Identifier: MIT

#include "convert_plan.hpp"

#include "tessera/rendering/gpu/yuv_conversion.hpp"

#include <algorithm>

namespace tessera::frames {

namespace detail {

namespace rhi = tessera::rendering::rhi;
namespace gpu = tessera::rendering::gpu;

namespace {

// Output rows of one shader workgroup.
constexpr std::uint32_t kGroup = 8;

std::uint32_t mode_of(PixelFormat format) noexcept {
    switch (format) {
    case PixelFormat::Gray8:
    case PixelFormat::Gray16:
        return 0;
    case PixelFormat::Bayer8:
    case PixelFormat::Bayer16:
        return 1;
    case PixelFormat::Rgb8:
    case PixelFormat::Bgr8:
        return 2;
    case PixelFormat::Rgba8:
    case PixelFormat::Bgra8:
        return 3;
    case PixelFormat::Nv12:
        return 4;
    case PixelFormat::Yuy2:
        return 5;
    }
    return 3;
}

} // namespace

ConvertPlan plan_conversion(const ImageDesc& desc, std::size_t max_band_bytes) noexcept {
    ConvertPlan plan;
    plan.out_pitch =
        rhi::aligned_texture_copy_pitch(desc.width, rhi::TextureFormat::R8G8B8A8Unorm);
    plan.in_pitch = (desc.row_bytes() + 3U) / 4U * 4U;
    // The input of a band is never larger than its output plus the two rows a demosaic or a chroma
    // filter reads outside it (NV12 adds half as many chroma rows, at a quarter of the output).
    const std::size_t rows = max_band_bytes / plan.out_pitch;
    if (rows < 4U) {
        return plan;
    }
    plan.band_rows = static_cast<std::uint32_t>(std::min<std::size_t>(rows - 3U, desc.height));
    if (rows >= desc.height + 3U) {
        plan.band_rows = desc.height;
    }
    plan.band_count = (desc.height + plan.band_rows - 1U) / plan.band_rows;
    return plan;
}

Band ConvertPlan::band(const ImageDesc& desc, std::uint32_t index) const noexcept {
    Band band;
    band.first_row = index * band_rows;
    band.rows = std::min(band_rows, desc.height - band.first_row);
    const std::uint32_t end = band.first_row + band.rows;
    const std::uint32_t halo = is_bayer(desc.format) ? 1U : 0U;
    band.in_first_row = band.first_row - std::min(band.first_row, halo);
    band.in_rows = std::min(desc.height, end + halo) - band.in_first_row;
    if (desc.format == PixelFormat::Nv12) {
        const std::uint32_t chroma_height = desc.height / 2U;
        const std::uint32_t first = band.first_row / 2U;
        band.chroma_first_row = first - std::min(first, 1U);
        band.chroma_rows = std::min(chroma_height, (end - 1U) / 2U + 2U) - band.chroma_first_row;
    }
    return band;
}

std::size_t ConvertPlan::total_bytes(const ImageDesc& desc) const noexcept {
    std::size_t bytes = output_bytes(desc) + sizeof(DisplayLut);
    for (std::uint32_t index = 0; index < band_count; ++index) {
        bytes += input_bytes(band(desc, index));
    }
    return bytes;
}

ConvertPush make_push(const ImageDesc& desc, const DisplaySettings& settings,
                      const ConvertPlan& plan, const Band& band) noexcept {
    ConvertPush push{};
    push.width = desc.width;
    push.height = desc.height;
    push.first_row = band.first_row;
    push.rows = band.rows;
    push.in_first_row = band.in_first_row;
    push.in_pitch = static_cast<std::uint32_t>(plan.in_pitch);
    push.chroma_base = static_cast<std::uint32_t>(plan.in_pitch * band.in_rows);
    push.chroma_first_row = band.chroma_first_row;
    push.out_pitch_words = static_cast<std::uint32_t>(plan.out_pitch / 4U);
    push.mode = mode_of(desc.format);
    push.swap_red_blue =
        desc.format == PixelFormat::Bgr8 || desc.format == PixelFormat::Bgra8 ? 1U : 0U;
    if (is_sensor_format(desc.format)) {
        push.depth = desc.bit_depth();
        push.sample_bytes = static_cast<std::uint32_t>(bytes_per_pixel(desc.format));
        push.shift = desc.sensor.packing == SamplePacking::MsbAligned
                         ? push.sample_bytes * 8U - push.depth
                         : 0U;
        push.packed_samples = desc.sensor.packing == SamplePacking::Packed ? 1U : 0U;
        // RGGB (0,0), BGGR (1,1), GRBG (1,0), GBRG (0,1), as x | y << 1.
        constexpr std::array<std::uint32_t, 4> kRed{0U, 3U, 1U, 2U};
        push.cfa_red = kRed[static_cast<std::size_t>(desc.sensor.cfa)];
        const std::uint16_t white =
            desc.sensor.white_level != 0 ? desc.sensor.white_level
                                         : static_cast<std::uint16_t>((1U << push.depth) - 1U);
        push.low = settings.window ? settings.window->low : desc.sensor.black_level;
        push.high = settings.window ? settings.window->high : white;
        push.use_lut = settings.lut != nullptr ? 1U : 0U;
    }
    if (desc.format == PixelFormat::Nv12 || desc.format == PixelFormat::Yuy2) {
        const gpu::YuvToRgb rows = gpu::yuv_to_rgb(desc.color);
        push.luma_scale = rows.red[0];
        push.red_v = rows.red[2];
        push.green_u = rows.green[1];
        push.green_v = rows.green[2];
        push.blue_u = rows.blue[1];
        push.red_offset = rows.red[3];
        push.green_offset = rows.green[3];
        push.blue_offset = rows.blue[3];
        push.chroma_offset_x = desc.color.siting == rhi::ChromaSiting::Center ? 0.0F : 0.25F;
        push.chroma_offset_y = desc.color.siting == rhi::ChromaSiting::TopLeft ? 0.25F : 0.0F;
        push.wide_gamut = gpu::has_bt2020_primaries(desc.color) ? 1.0F : 0.0F;
    }
    return push;
}

} // namespace detail

ConvertSupport conversion_support(const rendering::rhi::Device& device, const ImageDesc& desc,
                                  const DisplaySettings& settings, std::size_t max_band_bytes) {
    namespace rhi = tessera::rendering::rhi;
    if (!device.supports_compute() || !device.supports_buffer_texture_copy()) {
        return ConvertSupport::NoCompute;
    }
    // The kernel is SPIR-V; WGSL, HLSL and MSL forms are not written.
#ifdef TESSERA_FRAMES_HAS_KERNEL
    if (device.backend() != rhi::Backend::Vulkan && device.backend() != rhi::Backend::Null) {
        return ConvertSupport::NoKernel;
    }
#else
    return ConvertSupport::NoKernel;
#endif
    if (!desc.valid() || (is_bayer(desc.format) && (desc.width < 2U || desc.height < 2U))) {
        return ConvertSupport::BadImage;
    }
    if (is_sensor_format(desc.format)) {
        const std::uint32_t largest = (1U << desc.bit_depth()) - 1U;
        const std::uint32_t white =
            desc.sensor.white_level != 0 ? desc.sensor.white_level : largest;
        if (white > largest || desc.sensor.black_level >= white) {
            return ConvertSupport::BadImage;
        }
        if (settings.window && settings.window->low >= settings.window->high) {
            return ConvertSupport::UnsupportedSettings;
        }
    } else if (!settings.is_default()) {
        return ConvertSupport::UnsupportedSettings;
    }
    if ((desc.format == PixelFormat::Nv12 || desc.format == PixelFormat::Yuy2) &&
        desc.color.transfer != rhi::YuvTransfer::Sdr) {
        return ConvertSupport::UnsupportedColor;
    }
    const detail::ConvertPlan plan = detail::plan_conversion(desc, max_band_bytes);
    const std::uint32_t groups = (desc.width + 7U) / 8U;
    if (plan.band_count == 0 ||
        groups > device.compute_capabilities().max_workgroup_count) {
        return ConvertSupport::TooLarge;
    }
    return ConvertSupport::Supported;
}

} // namespace tessera::frames
