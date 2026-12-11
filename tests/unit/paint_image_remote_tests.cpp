// SPDX-License-Identifier: MIT
//
// Batched2DSink network sources (#1300): a pending URL paints the placeholder and reports nothing,
// a ready URL decodes through the same decode cache as an asset, a failed URL falls through the
// chain, an exhausted chain reports onError once, a rejected scheme never reaches the source, and
// the paint pass hands the node's handle and placeholder to the sink (also through a record
// replay).

#include "remote_image_test_support.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_texture_cache.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/image_load.hpp"
#include "tessera/ui/paint/remote_image_binding.hpp"

#include <memory>
#include <string>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace image = tessera::rendering::image;
using remote_image_test::FakeRemoteSource;
using remote_image_test::tiny_png;
using tessera::ui::paint::Batched2DSink;
using tessera::ui::paint::ImageDraw;
using tessera::ui::paint::ImageLoadTracker;
using tessera::ui::paint::ImagePaintConfig;
using tessera::ui::paint::ImageSourceCandidate;
using tessera::ui::paint::RemoteImageBinding;
using tessera::ui::paint::RemoteImageFailure;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_image_remote: " << message << "\n";
        ++g_failures;
    }
}

constexpr const char* kUrlA = "https://img.example/a.png";
constexpr const char* kUrlB = "https://img.example/b.png";

struct Harness {
    std::unique_ptr<rhi::Device> device = tessera::rendering::null::create_null_device({});
    std::unique_ptr<rhi::RenderTarget> target =
        device->create_render_target(rhi::RenderTargetDesc{{64, 64}});
    std::unique_ptr<rhi::Texture> white = device->create_texture(rhi::TextureDesc{{1, 1}});
    std::unique_ptr<rhi::Pipeline> pipeline = device->create_pipeline(rhi::PipelineDesc{});
    std::unique_ptr<rhi::CommandList> commands = device->create_command_list();
    std::unique_ptr<tessera::rendering::gpu::Batched2DRenderer> renderer =
        std::make_unique<tessera::rendering::gpu::Batched2DRenderer>(*device, *pipeline, *white);
    image::ImageDecodeCache decoded;
    image::ImageTextureCache textures{*device};
    std::unique_ptr<Batched2DSink> sink;
    FakeRemoteSource source;
    std::shared_ptr<RemoteImageBinding> binding =
        std::make_shared<RemoteImageBinding>(nullptr, &source);
    ImageLoadTracker tracker;
    int loads = 0;
    int errors = 0;
    std::size_t last_index = 99;

    Harness() {
        renderer->begin(*commands, *target, rhi::RenderTargetDesc{{64, 64}});
        ImagePaintConfig config;
        config.decoded = &decoded;
        config.textures = &textures;
        sink = std::make_unique<Batched2DSink>(*renderer, nullptr, nullptr,
                                               tessera::ui::paint::VectorPaintConfig{}, config);
        tracker.set_handlers(
            [this](std::size_t index) {
                ++loads;
                last_index = index;
            },
            [this] { ++errors; });
    }
    ~Harness() {
        renderer->end();
    }
    [[nodiscard]] ImageDraw draw(const char* url) {
        ImageDraw out;
        out.rect = rhi::Rect{0.0f, 0.0f, 16.0f, 16.0f};
        out.asset = url;
        out.remote = binding.get();
        out.placeholder = rhi::Color{0.5f, 0.5f, 0.5f, 1.0f};
        out.load_observer = &tracker;
        return out;
    }
};

void pending_url_paints_the_placeholder_and_reports_nothing() {
    Harness h;
    h.sink->draw_image(h.draw(kUrlA));
    const auto& stats = h.sink->image_stats();
    expect(h.source.acquired.size() == 1 && h.source.acquired[0] == kUrlA,
           "the first paint acquires the URL (a lazy fetch starts at paint)");
    expect(stats.remote_pending == 1 && stats.placeholders == 1 && stats.draws == 0,
           "a pending URL draws the placeholder colour, not the image");
    expect(h.loads == 0 && h.errors == 0, "pending is neither onLoad nor onError");
    h.sink->draw_image(h.draw(kUrlA));
    expect(h.source.acquired.size() == 1, "a repaint reuses the node's lease");
}

void ready_url_decodes_and_reports_on_load() {
    Harness h;
    h.sink->draw_image(h.draw(kUrlA));
    h.source.set_ready(kUrlA, tiny_png());
    h.sink->draw_image(h.draw(kUrlA));
    expect(h.sink->image_stats().draws == 1, "the ready bytes are drawn");
    expect(h.decoded.stats().decodes == 1, "network bytes decode through the shared cache");
    expect(h.loads == 1 && h.last_index == 0 && h.errors == 0, "onLoad fires once");
}

void failed_url_falls_through_to_the_next_candidate() {
    Harness h;
    const ImageSourceCandidate chain[] = {{kUrlA, 1.0f, 0, "", true}, {kUrlB, 2.0f, 0, "", true}};
    ImageDraw draw = h.draw(kUrlA);
    draw.sources = chain;
    h.source.set_failed(kUrlA, RemoteImageFailure::http_status);
    h.source.set_ready(kUrlB, tiny_png());
    h.sink->draw_image(draw);
    expect(h.sink->image_stats().draws == 1 && h.sink->image_stats().remote_failures == 1,
           "the failed URL is skipped and the next candidate draws");
    expect(h.loads == 1 && h.last_index == 1, "onLoad names the fallback candidate");
}

void pending_candidate_stops_the_walk() {
    Harness h;
    const ImageSourceCandidate chain[] = {{kUrlA, 1.0f, 0, "", true}, {kUrlB, 2.0f, 0, "", true}};
    ImageDraw draw = h.draw(kUrlA);
    draw.sources = chain;
    h.source.set_failed(kUrlA, RemoteImageFailure::offline);
    h.sink->draw_image(draw);
    expect(h.sink->image_stats().draws == 0 && h.sink->image_stats().placeholders == 1,
           "a slow second candidate shows the placeholder");
    expect(h.loads == 0 && h.errors == 0, "nothing is reported while a candidate is pending");
}

void exhausted_chain_reports_on_error_once() {
    Harness h;
    h.source.set_failed(kUrlA, RemoteImageFailure::offline);
    h.sink->draw_image(h.draw(kUrlA));
    h.sink->draw_image(h.draw(kUrlA));
    expect(h.errors == 1 && h.loads == 0, "an exhausted chain fires onError once");
    expect(h.sink->image_stats().placeholders == 2, "the placeholder stays after a failure");
}

void rejected_scheme_never_reaches_the_source() {
    Harness h;
    for (const char* url : {"http://img.example/a.png", "file:///etc/passwd", "data:image/png,x"}) {
        h.sink->draw_image(h.draw(url));
    }
    expect(h.source.acquired.empty(), "http, file and data are never fetched");
    expect(h.errors >= 1, "a rejected source is a failed source");
}

void draw_without_handle_fails() {
    Harness h;
    ImageDraw draw = h.draw(kUrlA);
    draw.remote = nullptr;
    h.sink->draw_image(draw);
    expect(h.sink->image_stats().remote_failures == 1 && h.errors == 1,
           "a URL with no handle fails instead of painting nothing forever");
}

void wrong_bytes_are_a_corrupt_source() {
    Harness h;
    h.source.set_ready(kUrlA, std::vector<std::uint8_t>{'n', 'o', 't', ' ', 'p', 'n', 'g'});
    h.sink->draw_image(h.draw(kUrlA));
    expect(h.sink->image_stats().corrupted_assets == 1 && h.errors == 1,
           "undecodable bytes fail the candidate");
}

} // namespace

int main() {
    pending_url_paints_the_placeholder_and_reports_nothing();
    ready_url_decodes_and_reports_on_load();
    failed_url_falls_through_to_the_next_candidate();
    pending_candidate_stops_the_walk();
    exhausted_chain_reports_on_error_once();
    rejected_scheme_never_reaches_the_source();
    draw_without_handle_fails();
    wrong_bytes_are_a_corrupt_source();
    return g_failures == 0 ? 0 : 1;
}
