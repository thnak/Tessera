// SPDX-License-Identifier: MIT
//
// The streaming uploader and texture sink on the null backend (#1837): staging ring reuse, refusal
// when full, worker-filled copies submitted in order, the byte budget and an idle sink.

#include "tessera/frames/texture_sink.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace frames = tessera::frames;
namespace rhi = tessera::rendering::rhi;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "frames_upload: " << message << "\n";
        ++failures;
    }
}

frames::ImageHandle make(frames::ImagePool& pool, std::uint32_t width, std::uint64_t sequence,
                         frames::PixelFormat format = frames::PixelFormat::Gray8) {
    auto writer = pool.acquire({width, 4, 0, format}, {sequence, static_cast<double>(sequence), 0});
    return writer ? std::move(*writer).publish() : frames::ImageHandle{};
}

// A worker that runs when the test says so.
struct ManualWorker {
    std::vector<std::pair<void (*)(void*) noexcept, void*>> jobs;
    static bool post(void* self, void (*job)(void*) noexcept, void* argument) {
        static_cast<ManualWorker*>(self)->jobs.emplace_back(job, argument);
        return true;
    }
    void run(std::size_t index) {
        jobs.at(index).first(jobs.at(index).second);
    }
};

std::unique_ptr<rhi::Texture> gray(rhi::Device& device, std::uint32_t width) {
    rhi::TextureDesc desc;
    desc.extent = {width, 4};
    desc.format = rhi::TextureFormat::R8Unorm;
    return device.create_texture(desc);
}

void ring_reuses_staging_and_refuses_when_full() {
    auto device = tessera::rendering::null::create_null_device({});
    ManualWorker worker;
    frames::ImagePool pool(4, 1024);
    frames::UploadConfig config;
    config.slots = 2;
    config.dispatch = &ManualWorker::post;
    config.dispatch_context = &worker;
    frames::StreamingUploader uploader(*device, config);
    auto texture = gray(*device, 16);

    expect(uploader.begin(make(pool, 16, 1), *texture) == frames::UploadStatus::Started, "first");
    expect(uploader.begin(make(pool, 16, 2), *texture) == frames::UploadStatus::Started, "second");
    expect(uploader.begin(make(pool, 16, 3), *texture) == frames::UploadStatus::Busy, "full ring");
    const std::size_t staging = uploader.stats().staging_bytes;
    expect(staging == 2 * 256 * 4, "one pitch-aligned frame per slot");
    worker.run(1);
    expect(uploader.submit() == 0, "a newer copy waits for the older one");
    worker.run(0);
    expect(pool.outstanding() == 0, "the frame is released once copied");
    expect(uploader.submit() == 2 && uploader.submitted_meta().sequence == 2, "oldest first");
    uploader.poll(2.5);
    expect(uploader.idle() && uploader.stats().last_latency_s > 0.0, "slots come back");
    for (std::uint64_t sequence = 4; sequence < 10; ++sequence) {
        worker.jobs.clear();
        expect(uploader.begin(make(pool, 16, sequence), *texture) == frames::UploadStatus::Started,
               "reuse");
        worker.run(0);
        uploader.submit();
        uploader.poll(0.0);
    }
    expect(uploader.stats().staging_bytes == staging, "steady state allocates no staging");
    expect(uploader.stats().frames == 8 && uploader.stats().bytes == 8 * 64, "counted");
    expect(uploader.stats().refused_busy == 1, "busy counted");
}

void refusals() {
    auto device = tessera::rendering::null::create_null_device({});
    frames::ImagePool pool(2, 1024);
    frames::UploadConfig config;
    config.max_staging_bytes = 100;
    frames::StreamingUploader uploader(*device, config);
    auto texture = gray(*device, 16);
    expect(uploader.begin(make(pool, 16, 1), *texture) == frames::UploadStatus::OverBudget,
           "budget");
    expect(uploader.begin(make(pool, 8, 1), *texture) == frames::UploadStatus::Unsupported, "size");
    expect(uploader.begin(make(pool, 16, 1, frames::PixelFormat::Gray16), *texture) ==
               frames::UploadStatus::Unsupported,
           "16-bit grey needs conversion");
    expect(uploader.idle() && pool.outstanding() == 0, "refused frames are not kept");
}

void sink_uploads_the_newest_frame_and_then_idles() {
    auto device = tessera::rendering::null::create_null_device({});
    frames::ImagePool pool(4, 1024);
    frames::FrameSource source;
    frames::TextureSink sink(*device, source);
    expect(!sink.pump(0.0) && sink.texture() == nullptr && !sink.busy(), "nothing yet");
    source.publish(make(pool, 16, 1));
    source.publish(make(pool, 16, 2));
    expect(sink.pump(3.0) && sink.texture() != nullptr, "uploaded");
    sink.presented(5.0);
    expect(sink.stats().last_present_latency_s == 3.0, "source to present");
    expect(sink.stats().dropped == 1 && sink.stats().upload.frames == 1, "latest wins");
    expect(!sink.pump(6.0) && !sink.busy(), "a still source leaves the sink idle");
    const rhi::Texture* const first = sink.texture();
    source.publish(make(pool, 16, 3));
    expect(sink.pump(7.0) && sink.texture() == first, "the texture is reused");
    source.publish(make(pool, 8, 4));
    bool resized = sink.pump(8.0);
    resized = sink.pump(8.0) || resized;
    expect(resized && sink.texture()->extent().width == 8, "a size change replaces the texture");
    source.publish(make(pool, 8, 5, frames::PixelFormat::Gray16));
    expect(!sink.pump(9.0) && sink.stats().unsupported == 1 && !sink.busy(), "unsupported format");
    expect(pool.outstanding() == 0, "no frame is retained");
}

} // namespace

int main() {
    ring_reuses_staging_and_refuses_when_full();
    refusals();
    sink_uploads_the_newest_frame_and_then_idles();
    return failures == 0 ? 0 : 1;
}
