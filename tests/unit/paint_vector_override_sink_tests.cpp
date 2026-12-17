// SPDX-License-Identifier: MIT
//
// Batched2DSink CSS SVG paint overrides (issue #1883 slice 6): override-derived shape paint,
// override-distinct texture keys and the no-override byte-identical legacy key regression.
// Deterministic: fake texture device, null RHI, no wall clock.

#include "path_texture_cache_test_fakes.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/path/path_texture_cache.hpp"
#include "tessera/rendering/path/svg_document_cache.hpp"
#include "tessera/rendering/path/svg_loader.hpp"
#include "tessera/rendering/path/svg_texture.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/assets/asset_svg.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/vector_paint_override.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace {

namespace assets = tessera::ui::assets;
namespace path = tessera::rendering::path;

using tessera::rendering::gpu::Batched2DRenderer;
using tessera::rendering::null::create_null_device;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::test::path_texture::fake_texture;
using tessera::test::path_texture::FakeDevice;
using tessera::test::path_texture::FakeTexture;
using tessera::ui::paint::Batched2DSink;
using tessera::ui::paint::VectorDraw;
using tessera::ui::paint::VectorPaintOverride;
using Rgba8 = tessera::rendering::path::Rgba8;

[[nodiscard]] bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_vector_override_sink: " << message << "\n";
    }
    return condition;
}

[[nodiscard]] bool same_rgba(const Rgba8& a, const Rgba8& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

[[nodiscard]] VectorDraw sample_draw(std::string_view asset, Rect rect) {
    VectorDraw draw;
    draw.asset = asset;
    draw.rect = rect;
    draw.tint = Color{1.0f, 1.0f, 1.0f, 1.0f};
    return draw;
}

// Deterministic fake rasterizer: records the shapes it receives and fills the target with the
// first shape's fill color, so two different overrides produce visibly different texture bytes.
class CapturingRasterizer final : public path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "capturing";
    }
    [[nodiscard]] std::expected<path::RasterStats, path::RasterError>
    rasterize(std::span<const path::PathShape> shapes, const path::RasterTarget& target) override {
        ++calls;
        last_shapes.assign(shapes.begin(), shapes.end());
        if (!target.valid()) {
            return std::unexpected(path::RasterError::invalid_target);
        }
        const Rgba8 color = !shapes.empty() && shapes.front().paint.fill.has_value()
                                ? *shapes.front().paint.fill
                                : Rgba8{0, 0, 0, 255};
        for (std::uint32_t y = 0; y < target.height; ++y) {
            std::uint8_t* row =
                target.pixels.data() + static_cast<std::size_t>(y) * target.stride_bytes;
            for (std::uint32_t x = 0; x < target.width; ++x) {
                row[x * 4U + 0U] = color.r;
                row[x * 4U + 1U] = color.g;
                row[x * 4U + 2U] = color.b;
                row[x * 4U + 3U] = color.a;
            }
        }
        return path::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }

    std::uint32_t calls = 0;
    std::vector<path::PathShape> last_shapes;
};

struct NullRenderer {
    std::unique_ptr<tessera::rendering::rhi::Device> device;
    std::unique_ptr<tessera::rendering::rhi::RenderTarget> target;
    std::unique_ptr<tessera::rendering::rhi::Texture> white;
    std::unique_ptr<tessera::rendering::rhi::Pipeline> pipeline;
    std::unique_ptr<tessera::rendering::rhi::CommandList> commands;
    std::unique_ptr<Batched2DRenderer> renderer;

    NullRenderer() {
        device = create_null_device({});
        target = device->create_render_target(tessera::rendering::rhi::RenderTargetDesc{{64, 64}});
        white = device->create_texture(tessera::rendering::rhi::TextureDesc{{1, 1}});
        pipeline = device->create_pipeline(tessera::rendering::rhi::PipelineDesc{});
        commands = device->create_command_list();
        renderer = std::make_unique<Batched2DRenderer>(*device, *pipeline, *white);
        renderer->begin(*commands, *target, tessera::rendering::rhi::RenderTargetDesc{{64, 64}});
    }

    void finish() {
        renderer->end();
        commands->submit();
    }
};

bool batched_sink_override_texture_contract() {
    if (!path::svg_backend_available()) {
        return true;
    }
    constexpr std::string_view kSvg =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<rect width=\"8\" height=\"8\" fill=\"#3366cc\"/></svg>";
    const std::vector<std::uint8_t> bytes(kSvg.begin(), kSvg.end());
    const std::array<assets::AssetEntry, 1> entries = {assets::AssetEntry{
        "icon.svg", 0, static_cast<std::uint32_t>(bytes.size()), "image/svg+xml"}};
    const assets::AssetBundle bundle(
        std::span<const assets::AssetEntry>(entries.data(), entries.size()),
        std::as_bytes(std::span<const std::uint8_t>(bytes.data(), bytes.size())));

    path::SvgDocumentCache documents;
    const auto decoded_result = assets::load_asset_svg(bundle, "icon.svg", documents);
    if (!expect(decoded_result.has_value(), "the fixture SVG decodes")) {
        return false;
    }
    const path::SvgDocument decoded = **decoded_result;
    const auto document_key =
        path::make_svg_document_key(std::span<const std::uint8_t>(bytes.data(), bytes.size()));
    const path::SvgTextureKey legacy_key =
        path::make_svg_texture_key(document_key.content_hash, 0, decoded, 1000);

    FakeDevice device;
    CapturingRasterizer rasterizer;
    path::PathTextureCache textures(device, rasterizer, {});
    NullRenderer harness;
    Batched2DSink sink(*harness.renderer, nullptr, nullptr,
                       tessera::ui::paint::VectorPaintConfig{&bundle, &documents, &textures});

    const VectorDraw plain = sample_draw("icon.svg", Rect{0.0f, 0.0f, 8.0f, 8.0f});
    sink.draw_vector(plain);
    bool ok =
        expect(sink.vector_stats().draws == 1 && textures.stats().uploads == 1 &&
                   rasterizer.calls == 1,
               "a no-override vector draw uploads one texture") &&
        expect(rasterizer.last_shapes.size() == decoded.shapes.size() &&
                   rasterizer.last_shapes[0].paint.fill.has_value() &&
                   same_rgba(*rasterizer.last_shapes[0].paint.fill, Rgba8{0x33, 0x66, 0xcc, 0xff}),
               "the no-override path rasterizes the decoded document untouched");
    // The no-override key is exactly the legacy key: acquiring it hits the texture the sink just
    // uploaded (an override-keyed draw would have missed and uploaded a second texture).
    const auto legacy_cached = path::acquire_svg_texture(textures, legacy_key, decoded);
    ok = expect(legacy_cached.has_value() && textures.stats().uploads == 1 &&
                    textures.stats().hits == 1,
                "the no-override draw keeps the legacy document key") &&
         ok;

    // Byte-identical regression against a direct rasterization of the decoded document.
    {
        FakeDevice reference_device;
        CapturingRasterizer reference_rasterizer;
        path::PathTextureCache reference_textures(reference_device, reference_rasterizer, {});
        const auto reference = path::acquire_svg_texture(reference_textures, legacy_key, decoded);
        const FakeTexture* actual_texture = fake_texture(*legacy_cached);
        const FakeTexture* reference_texture =
            reference.has_value() ? fake_texture(*reference) : nullptr;
        ok = expect(actual_texture != nullptr && reference_texture != nullptr &&
                        actual_texture->bytes() == reference_texture->bytes(),
                    "the no-override texture bytes match a direct decoded raster") &&
             ok;
        if (!ok) {
            return false;
        }
    }

    VectorDraw red = plain;
    red.fill = VectorPaintOverride::color;
    red.fill_color = Rgba8{255, 0, 0, 255};
    sink.draw_vector(red);
    ok = expect(sink.vector_stats().draws == 2 && textures.stats().uploads == 2 &&
                    rasterizer.calls == 2 && rasterizer.last_shapes.size() == 1 &&
                    same_rgba(*rasterizer.last_shapes[0].paint.fill, Rgba8{255, 0, 0, 255}),
                "a CSS fill override derives the shape paint and uses a new texture key") &&
         ok;

    // Same override again: cache hit, no re-rasterization.
    sink.draw_vector(red);
    ok = expect(sink.vector_stats().draws == 3 && textures.stats().uploads == 2 &&
                    textures.stats().hits >= 2 && rasterizer.calls == 2,
                "repeating one override reuses its texture") &&
         ok;

    VectorDraw stroked = red;
    stroked.stroke = VectorPaintOverride::color;
    stroked.stroke_color = Rgba8{0, 255, 0, 255};
    stroked.stroke_width = 3.0f;
    stroked.stroke_cap = path::LineCap::round;
    sink.draw_vector(stroked);
    ok = expect(
             textures.stats().uploads == 3 && rasterizer.calls == 3 &&
                 rasterizer.last_shapes[0].paint.stroke.has_value() &&
                 same_rgba(rasterizer.last_shapes[0].paint.stroke->color, Rgba8{0, 255, 0, 255}) &&
                 rasterizer.last_shapes[0].paint.stroke->width == 3.0f &&
                 rasterizer.last_shapes[0].paint.stroke->cap == path::LineCap::round,
             "a stroke override has its own texture key and shape paint") &&
         ok;

    // The override texture bytes visibly differ from the no-override bytes.
    const path::SvgDocument derived =
        tessera::ui::paint::apply_vector_paint_overrides(decoded, red);
    const path::SvgTextureKey override_key = tessera::ui::paint::make_vector_override_texture_key(
        document_key.content_hash, red, derived, 1000);
    const auto override_cached = path::acquire_svg_texture(textures, override_key, derived);
    const FakeTexture* override_texture =
        override_cached.has_value() ? fake_texture(*override_cached) : nullptr;
    const FakeTexture* plain_texture = fake_texture(*legacy_cached);
    ok = expect(override_texture != nullptr && plain_texture != nullptr &&
                    override_texture->bytes() != plain_texture->bytes(),
                "the override texture renders different pixels") &&
         ok;

    // No-override draw still hits the legacy texture after an override draw.
    const std::uint64_t uploads_before = textures.stats().uploads;
    sink.draw_vector(plain);
    ok = expect(textures.stats().uploads == uploads_before,
                "a later no-override draw still uses its cached legacy texture") &&
         ok;
    harness.finish();
    return ok;
}

} // namespace

int main() {
    bool ok = batched_sink_override_texture_contract();
    if (!ok) {
        tessera::testing::err() << "paint_vector_override_sink: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "paint_vector_override_sink: ok\n";
    return 0;
}
