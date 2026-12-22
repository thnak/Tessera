// SPDX-License-Identifier: MIT
//
// 10-bit HEVC on Windows (issue #1902): a renderer that imports P010 gets the decoder's 10 bits, as
// one texture or split into its planes, and one that does not gets NV12 from the video processor.
// The clip is written by the system's encoder; HEVC needs a hardware encoder and a decoder from the
// store, so the test skips without them.

#include "playback_support.hpp"
#include "test_clip.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <string>

namespace {

using namespace tessera::testing::media;
namespace rhi = tessera::rendering::rhi;

// False when this machine cannot decode the clip.
bool plays(const std::string& clip, PictureReader& reader, const rhi::ExternalTextureCaps& caps,
           bool pq) {
    const bool deep = caps.p010 || caps.p010_split;
    const auto provider = create_platform_media_provider(
        {.texture_caps = [&caps] { return caps; }, .open_url = nullptr});
    Session session(*provider, clip, PreloadMode::Auto);
    if (!session.opened()) {
        return false;
    }
    std::uint32_t count = 0;
    bool right_form = true;
    bool right_pixels = true;
    bool fine = false; // a code no 8-bit picture has
    rhi::YuvColorInfo color;
    while (const std::optional<VideoFrame> frame = session.next()) {
        const rhi::ExternalTextureFormat want =
            deep ? rhi::ExternalTextureFormat::P010 : rhi::ExternalTextureFormat::Nv12;
        right_form = right_form && frame->texture.format == want &&
                     (frame->texture.chroma_handle != 0) == (caps.nv12_split || caps.p010_split);
        color = frame->texture.color;
        const std::optional<Pixels> pixels = reader.read(*frame);
        right_pixels = right_pixels && pixels &&
                       picture_number(pixels->bytes.data(), pixels->pitch, pixels->width,
                                      pixels->height) == count;
        if (pixels) {
            fine = fine || std::ranges::any_of(pixels->deep,
                                               [](std::uint16_t code) { return code % 4 != 0; });
            // Away from the first pictures' flash the lower half is Y 90, U 170, V 90.
            if (deep && count == 8) {
                const std::size_t row = pixels->pitch * (pixels->height * 5 / 4);
                expect(std::abs(pixels->deep[row + 100] - 170 * 4) < 24 &&
                           std::abs(pixels->deep[row + 101] - 90 * 4) < 24,
                       "the chroma has its colour");
            }
        }
        session.give_back(*frame);
        ++count;
    }
    tessera::testing::out() << "media_deep: " << (deep ? "P010" : "NV12")
                            << (caps.nv12_split ? " split" : "") << (pq ? " pq" : "")
                            << ", transfer " << static_cast<int>(color.transfer) << ", matrix "
                            << static_cast<int>(color.matrix) << ", peak " << color.peak_nits
                            << "\n";
    expect(count == 12, "every picture arrives");
    expect(right_form, "in the form the renderer takes");
    expect(right_pixels, "with its own pixels");
    expect(fine == deep, "10 bits stay 10 bits");
    // The video processor behind an NV12 output converts to SDR or keeps the tags; P010 is what the
    // stream is.
    expect(!deep || ((color.transfer == rhi::YuvTransfer::Pq) == pq &&
                     (color.matrix == rhi::YuvMatrix::Bt2020) == pq),
           "in the stream's colours");
    return true;
}

int run() {
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "tessera_media_deep";
    std::filesystem::create_directories(folder);
    int played = 0;
    for (const bool pq : {false, true}) {
        const std::string clip = (folder / (pq ? "pq.mp4" : "deep.mp4")).string();
        if (write_test_clip(clip, {.seconds = 0.4, .audio = false, .ten_bit = true, .pq = pq}) !=
            ClipResult::Written) {
            tessera::testing::out() << "media_deep: skipped (no 10-bit HEVC encoder)\n";
            return 0;
        }
        for (const std::uint64_t luid : adapter_luids()) {
            const std::unique_ptr<PictureReader> reader = PictureReader::create(luid);
            if (reader == nullptr) {
                continue; // an adapter without Direct3D 11.1
            }
            for (const bool split : {false, true}) {
                for (const bool deep : {false, true}) {
                    played += plays(clip, *reader, caps_on(luid, split, deep), pq) ? 1 : 0;
                }
            }
        }
    }
    if (played == 0) {
        tessera::testing::out() << "media_deep: skipped (no HEVC decoder)\n";
    } else if (failures == 0) {
        tessera::testing::out() << "media_deep: ok (" << played << " runs)\n";
    }
    return failures == 0 ? 0 : 1;
}

} // namespace

int main() {
    try {
        return run();
    } catch (const std::exception& error) {
        expect(false, error.what());
        return 1;
    }
}
