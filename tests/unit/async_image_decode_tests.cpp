// SPDX-License-Identifier: MIT
//
// Off-thread raster decode (#1859, ADR-147 decision 4): a cache miss posts work to the I/O executor
// and returns `pending` without decoding on the calling thread; the completion stores the decode in
// the UI-thread cache and wakes one frame; duplicate requests dedup; the pending bound rejects
// instead of growing the queue; deterministic failures are remembered; and teardown cancels queued
// work without touching a destroyed decoder, cache or wake callback. The final case drives the real
// `Batched2DSink`: the first paint of a ready network image is a placeholder and the repaint after
// the completion draws it.

#include "remote_image_test_support.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_texture_cache.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/async_image_decode.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/remote_image_binding.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace image = tessera::rendering::image;
using remote_image_test::FakeRemoteSource;
using remote_image_test::tiny_png;
using tessera::ui::paint::AsyncImageDecoder;
using tessera::ui::paint::Batched2DSink;
using tessera::ui::paint::ImageDecodeState;
using tessera::ui::paint::ImageDraw;
using tessera::ui::paint::ImagePaintConfig;
using tessera::ui::paint::RemoteImageBinding;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "async_image_decode: " << message << "\n";
        ++g_failures;
    }
}

constexpr const char* kUrl = "https://img.example/a.png";

struct DecoderHarness {
    tessera::runtime::ManualIoExecutor executor{4, 4};
    image::ImageDecodeCache cache;
    int wakes = 0;
    std::unique_ptr<AsyncImageDecoder> decoder;

    DecoderHarness() {
        decoder = std::make_unique<AsyncImageDecoder>(executor, cache, AsyncImageDecoder::Config{},
                                                      [this] { ++wakes; });
    }
};

void request_is_non_blocking_and_deduplicates() {
    DecoderHarness h;
    const auto first = h.decoder->request(tiny_png());
    expect(first.state == ImageDecodeState::pending, "a cache miss is pending");
    expect(h.executor.pending_work(tessera::runtime::IoLane::Background) == 1,
           "exactly one decode body is queued on the background lane");
    expect(h.executor.stats().executed == 0, "the calling thread decoded nothing");
    expect(h.cache.stats().entries == 0 && h.cache.stats().decodes == 0,
           "the decode cache was not touched by the request");

    const auto second = h.decoder->request(tiny_png());
    expect(second.state == ImageDecodeState::pending && h.decoder->stats().submitted == 1,
           "a repeated request joins the pending decode");
    expect(h.executor.pending_work() == 1, "and queues no second body");
    expect(h.wakes == 0, "nothing wakes before a completion");
}

void completion_stores_in_the_cache_and_wakes_one_frame() {
    DecoderHarness h;
    expect(h.decoder->request(tiny_png()).state == ImageDecodeState::pending, "miss is pending");
    expect(h.executor.run_one(), "the worker body runs");
    expect(h.cache.stats().entries == 0, "the worker never touches the UI-thread cache");
    expect(h.wakes == 0, "no wake before the completion");
    expect(h.executor.run_completion_one(), "the completion runs on the UI thread");

    const auto stats = h.cache.stats();
    expect(stats.entries == 1 && stats.decodes == 0,
           "the completion stored the decode without an acquire() decode");
    expect(h.wakes == 1, "the completion requested one frame");

    const auto ready = h.decoder->request(tiny_png());
    expect(ready.state == ImageDecodeState::ready && ready.image != nullptr,
           "the next request is served from the cache");
    expect(ready.image->content_hash == image::image_content_hash(tiny_png()),
           "the stored decode carries the content hash the cache keys on");
    const auto via_cache = h.cache.acquire(tiny_png());
    expect(via_cache.has_value() && via_cache->get() == ready.image.get(),
           "the synchronous path hits the same stored entry");
    expect(h.cache.stats().hits == 1, "and counts the hit");
    expect(h.decoder->stats().decoded == 1 && h.decoder->stats().pending == 0,
           "the decoder reports one stored decode and nothing pending");
}

void deterministic_failure_is_remembered() {
    DecoderHarness h;
    const std::vector<std::uint8_t> junk{'n', 'o', 't', ' ', 'a', ' ', 'p', 'n', 'g'};
    expect(h.decoder->request(junk).state == ImageDecodeState::pending,
           "undecodable bytes are pending");
    expect(h.executor.run_one() && h.executor.run_completion_one(), "decode and completion run");
    expect(h.wakes == 1, "a failure still wakes the frame that reports onError");
    expect(h.cache.stats().entries == 0, "a failed decode is not stored");

    const auto failed = h.decoder->request(junk);
    expect(failed.state == ImageDecodeState::failed, "the failure is reported on the next request");
    expect(h.decoder->stats().submitted == 1, "and is not submitted again");
}

void pending_bound_rejects_instead_of_queueing() {
    tessera::runtime::ManualIoExecutor executor(4, 4);
    image::ImageDecodeCache cache;
    AsyncImageDecoder decoder(executor, cache, AsyncImageDecoder::Config{1, 64});

    std::vector<std::uint8_t> other = tiny_png();
    other.push_back(0);
    expect(decoder.request(tiny_png()).state == ImageDecodeState::pending, "first request queued");
    expect(decoder.request(other).state == ImageDecodeState::rejected,
           "a request past max_pending is rejected, not queued");
    expect(executor.pending_work() == 1 && decoder.stats().rejected == 1,
           "the queue stayed at the bound");
    expect(executor.run_one() && executor.run_completion_one(), "the one decode completes");
    expect(decoder.request(other).state == ImageDecodeState::pending,
           "the freed slot admits the retry");
}

void teardown_cancels_without_touching_the_sink() {
    tessera::runtime::ManualIoExecutor executor(4, 4);
    image::ImageDecodeCache cache;
    int wakes = 0;
    {
        AsyncImageDecoder decoder(executor, cache, AsyncImageDecoder::Config{},
                                  [&wakes] { ++wakes; });
        expect(decoder.request(tiny_png()).state == ImageDecodeState::pending,
               "a decode is queued");
        decoder.cancel();
        expect(decoder.stats().cancelled == 1 && decoder.stats().pending == 0,
               "cancel drops the pending request");
        expect(decoder.request(tiny_png()).state == ImageDecodeState::rejected,
               "a cancelled decoder refuses new work");
    } // The decoder (and the sink that borrowed it) is gone.

    expect(executor.run(4) == 1, "the already-queued body still runs (and sees the cancellation)");
    expect(executor.run_completions(4) == 1, "the delayed completion still runs");
    expect(wakes == 0, "a completion after teardown wakes no destroyed sink");
    expect(cache.stats().entries == 0 && cache.stats().decodes == 0,
           "and stores no decode in the cache");
}

struct SinkHarness {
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
    tessera::runtime::ManualIoExecutor executor{4, 4};
    int wakes = 0;
    std::unique_ptr<AsyncImageDecoder> decoder;
    std::unique_ptr<Batched2DSink> sink;
    FakeRemoteSource source;
    std::shared_ptr<RemoteImageBinding> binding =
        std::make_shared<RemoteImageBinding>(nullptr, &source);

    SinkHarness() {
        renderer->begin(*commands, *target, rhi::RenderTargetDesc{{64, 64}});
        decoder = std::make_unique<AsyncImageDecoder>(
            executor, decoded, AsyncImageDecoder::Config{}, [this] { ++wakes; });
        ImagePaintConfig config;
        config.decoded = &decoded;
        config.textures = &textures;
        config.async = decoder.get();
        sink = std::make_unique<Batched2DSink>(*renderer, nullptr, nullptr,
                                               tessera::ui::paint::VectorPaintConfig{}, config);
    }
    ~SinkHarness() {
        renderer->end();
    }
    [[nodiscard]] ImageDraw draw() {
        ImageDraw out;
        out.rect = rhi::Rect{0.0f, 0.0f, 16.0f, 16.0f};
        out.asset = kUrl;
        out.remote = binding.get();
        out.placeholder = rhi::Color{0.5f, 0.5f, 0.5f, 1.0f};
        return out;
    }
};

void sink_paints_a_placeholder_then_draws_after_the_completion() {
    SinkHarness h;
    h.source.set_ready(kUrl, tiny_png());

    h.sink->draw_image(h.draw());
    expect(h.sink->image_stats().decode_pending == 1 && h.sink->image_stats().draws == 0,
           "the first paint is a placeholder and never blocks on the decode");
    expect(h.sink->image_stats().placeholders == 1, "the placeholder colour was drawn");
    expect(h.decoded.stats().entries == 0, "the paint thread did not decode");

    expect(h.executor.run_one() && h.executor.run_completion_one(), "the decode lands");
    expect(h.wakes == 1, "the completion requested the repaint");

    h.sink->draw_image(h.draw());
    expect(h.sink->image_stats().draws == 1, "the repaint draws the decoded image");
    expect(h.sink->image_stats().placeholders == 1, "and no longer paints the placeholder");
    expect(h.decoded.stats().entries == 1, "the decode is in the shared cache");
}

void sink_draws_a_smaller_decode_while_the_wanted_one_is_pending() {
    // The same picture already shown small (a card) and now wanted large (a page header): the small
    // decode stands in instead of a placeholder until the large one lands.
    SinkHarness h;
    h.source.set_ready(kUrl, tiny_png());
    image::DecodedImage small;
    small.width = 2;
    small.height = 2;
    small.source_width = 400;
    small.source_height = 400;
    small.rgba.assign(16, 255);
    small.content_hash = image::image_content_hash(tiny_png());
    h.decoded.store(std::make_shared<const image::DecodedImage>(std::move(small)),
                    image::DecodeTarget{2, 2});

    h.sink->draw_image(h.draw());
    expect(h.sink->image_stats().draws == 1 && h.sink->image_stats().placeholders == 0,
           "the smaller decode is drawn, not a placeholder");
    expect(h.sink->image_stats().decode_pending == 1, "and the wanted size is still asked for");
}

void bytes_in_an_immutable_region_are_hashed_once() {
    image::ImageDecodeCache cache;
    std::vector<std::uint8_t> blob = tiny_png();
    const std::span<const std::uint8_t> all(blob);
    const std::uint64_t original = image::image_content_hash(all);
    expect(cache.content_hash(all) == original, "the hash is the content hash");

    cache.set_immutable_region(all);
    expect(cache.content_hash(all) == original, "a span of the region has the same hash");
    // Breaking the promise on purpose shows whether the bytes are read again.
    blob.back() ^= 0xFFU;
    expect(cache.content_hash(all) == original, "and it is not read a second time");
    expect(cache.content_hash(all.first(all.size() - 1)) ==
               image::image_content_hash(all.first(all.size() - 1)),
           "a shorter span at the same start is its own content");

    const std::vector<std::uint8_t> outside = tiny_png();
    expect(cache.content_hash(outside) == image::image_content_hash(outside),
           "bytes outside the region are hashed");
    cache.set_immutable_region({});
    expect(cache.content_hash(all) == image::image_content_hash(all),
           "without a region nothing is remembered");
}

} // namespace

int main() {
    bytes_in_an_immutable_region_are_hashed_once();
    request_is_non_blocking_and_deduplicates();
    completion_stores_in_the_cache_and_wakes_one_frame();
    deterministic_failure_is_remembered();
    pending_bound_rejects_instead_of_queueing();
    teardown_cancels_without_touching_the_sink();
    sink_paints_a_placeholder_then_draws_after_the_completion();
    sink_draws_a_smaller_decode_while_the_wanted_one_is_pending();
    return g_failures == 0 ? 0 : 1;
}
