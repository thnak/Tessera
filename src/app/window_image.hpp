// SPDX-License-Identifier: MIT
//
// The raster-image stack one `WindowDevice` group paints through (issue #1299): the decode cache
// (one stb/libjpeg/libwebp decode per content hash and target) and the texture cache (one upload
// per content/identity), both created against the device and the swapchain format so every window
// of the group shares them. The image analogue of `VectorStack`; unlike it there is no GPU pipeline
// and no per-frame flush, because decoding and uploading happen on the cache's own acquire path.
//
// Everything here runs on the UI thread and never waits on the GPU.

#pragma once

#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_texture_cache.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"

#include <memory>

namespace tessera::app::detail {

namespace rhi = tessera::rendering::rhi;

class ImageStack final {
public:
    // `format` is the swapchain format: the same UNORM/sRGB rule the vector stack uses, so authored
    // PNG/JPEG/WebP bytes round-trip. The bundle is borrowed and may be null (an app whose images
    // are all network sources, #1300). A device that cannot create the texture cache leaves
    // `available()` false and image draws stay no-ops.
    ImageStack(rhi::Device& device, rhi::TextureFormat format,
               const ui::assets::AssetBundle* assets);

    ImageStack(const ImageStack&) = delete;
    ImageStack& operator=(const ImageStack&) = delete;

    [[nodiscard]] bool available() const noexcept {
        return textures_ != nullptr;
    }

    // The sink configuration; `device_scale` is the window's, read per frame. Empty (null bundle)
    // when the stack is not available, so the sink's draw_image stays the documented no-op.
    [[nodiscard]] ui::paint::ImagePaintConfig config(float device_scale);

private:
    const ui::assets::AssetBundle* assets_ = nullptr;
    rhi::TextureFormat format_ = rhi::TextureFormat::R8G8B8A8Unorm;
    // Declared before the texture cache that borrows the decode cache.
    std::unique_ptr<rendering::image::ImageDecodeCache> decoded_;
    std::unique_ptr<rendering::image::ImageTextureCache> textures_;
};

} // namespace tessera::app::detail
