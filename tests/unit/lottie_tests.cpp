// SPDX-License-Identifier: MIT
//
// The playback state and the decoder of `<Lottie>` (ADR-154), with a golden contact sheet of the
// CPU rasterizer at fixed frames. Regenerate: `lottie_tests --update-goldens`.

#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/lottie_animation.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/lottie/lottie_playback.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

namespace {

namespace path = tessera::rendering::path;
using tessera::ui::lottie::LottiePlayback;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "lottie: " << message << "\n";
        ++failures;
    }
    return condition;
}

std::span<const std::byte> bytes_of(std::string_view text) {
    return std::as_bytes(std::span(text.data(), text.size()));
}

std::string fixture() {
    std::ifstream in(TESSERA_LOTTIE_DIR "/square.lottie.json", std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void playback_advances_by_the_steps_it_is_given() {
    LottiePlayback play;
    play.set_range(0.0, 30.0, 30.0);
    expect(!play.running() && !play.advance(1.0) && play.frame() == 0.0, "paused holds");
    play.set_playing(true);
    for (int i = 0; i < 10; ++i) {
        expect(!play.advance(1.0 / 30.0), "not complete yet");
    }
    expect(play.frame() == 10.0, "ten steps of one frame reach frame 10");
    expect(std::abs(play.seconds_to_next_frame() - 1.0 / 30.0) < 1e-6, "the next frame is due");
    expect(play.advance(5.0), "reaching the end completes");
    expect(play.frame() == 29.0 && play.completed() && !play.running(), "it holds the last frame");
    expect(!play.advance(5.0), "completion is reported once");
    play.set_playing(false);
    play.set_playing(true);
    expect(play.frame() == 0.0 && play.running(), "playing again starts over");
}

void loop_speed_segment_and_reduced_motion() {
    LottiePlayback play;
    play.set_range(15.0, 30.0, 30.0);
    play.set_loop(true);
    play.set_playing(true);
    play.set_speed(2.0);
    expect(!play.advance(0.25) && play.frame() == 15.0, "a looping segment wraps, no completion");
    expect(!play.advance(0.1) && play.frame() == 21.0, "speed scales the advance");
    play.set_speed(100.0);
    expect(!play.advance(1.0 / 30.0) && play.frame() == 22.0, "an out-of-range speed plays at 1");
    play.set_reduced_motion(true);
    expect(!play.running() && play.frame() == 15.0, "reduced motion holds the first frame");
    expect(!play.advance(10.0) && play.frame() == 15.0, "and never advances");
}

bool red_at(const std::vector<std::uint8_t>& rgba, std::uint32_t width, std::uint32_t x,
            std::uint32_t y) {
    const std::size_t at = (std::size_t{y} * width + x) * 4U;
    return rgba[at] > 240 && rgba[at + 1] < 16 && rgba[at + 2] < 16 && rgba[at + 3] > 240;
}

void golden(const std::vector<std::uint8_t>& sheet, int width, int height, bool update) {
    const std::filesystem::path baseline = TESSERA_LOTTIE_GOLDEN_DIR "/square_sheet.png";
    if (update) {
        std::filesystem::create_directories(baseline.parent_path());
        expect(stbi_write_png(baseline.string().c_str(), width, height, 4, sheet.data(),
                              width * 4) != 0,
               "the golden is written");
        return;
    }
    int w = 0;
    int h = 0;
    int channels = 0;
    unsigned char* const stored =
        stbi_load(baseline.string().c_str(), &w, &h, &channels, STBI_rgb_alpha);
    if (!expect(stored != nullptr && w == width && h == height, "the golden loads")) {
        stbi_image_free(stored);
        return;
    }
    namespace diff = tessera::rendering::golden;
    const diff::ImageSize size{static_cast<std::uint32_t>(width),
                               static_cast<std::uint32_t>(height)};
    const auto result =
        diff::compare_rgba(size, sheet, size, std::span<const std::uint8_t>(stored, sheet.size()));
    expect(result.mismatched == 0, "the frames match the golden");
    stbi_image_free(stored);
}

void decodes_and_rasterizes(bool update) {
    const std::string text = fixture();
    auto loaded = path::LottieAnimation::load(bytes_of(text));
#if !defined(TESSERA_HAVE_THORVG)
    expect(!loaded && loaded.error() == path::LottieError::unsupported,
           "a build without ThorVG says so");
    static_cast<void>(update);
#else
    if (!expect(loaded.has_value(), "the fixture decodes")) {
        return;
    }
    path::LottieAnimation& animation = **loaded;
    expect(animation.width() == 100.0F && animation.height() == 100.0F, "the composition size");
    expect(animation.frame_count() == 30.0F && std::abs(animation.frame_rate() - 30.0F) < 0.01F,
           "thirty frames at thirty per second");
    const auto marker = animation.marker("second-half");
    expect(marker && marker->begin == 15.0F && marker->end == 30.0F, "the named marker");
    expect(!animation.marker("nothing"), "an unknown marker");
    const auto markers = animation.markers();
    expect(!markers.empty() && markers.back().name == "second-half" &&
               markers.back().segment.begin == 15.0F,
           "the listed markers");

    constexpr std::uint32_t kSide = 64;
    constexpr float kFrames[] = {0.0F, 8.0F, 15.0F, 22.0F, 29.0F, 0.0F};
    constexpr std::uint32_t kCount = std::size(kFrames);
    std::vector<std::uint8_t> frame(std::size_t{kSide} * kSide * 4U);
    std::vector<std::uint8_t> sheet(frame.size() * kCount);
    for (std::uint32_t i = 0; i < kCount; ++i) {
        expect(
            animation.render(kFrames[i], kSide, kSide, path::LottieFit::contain, frame).has_value(),
            "a frame renders");
        for (std::uint32_t y = 0; y < kSide; ++y) {
            std::copy_n(frame.begin() + std::size_t{y} * kSide * 4U, kSide * 4U,
                        sheet.begin() + (std::size_t{y} * kSide * kCount + i * kSide) * 4U);
        }
        if (i == 0) {
            expect(red_at(frame, kSide, 13, 32) && !red_at(frame, kSide, 51, 32),
                   "frame 0 has the square on the left");
        }
        if (i == 4) {
            expect(red_at(frame, kSide, 50, 32) && !red_at(frame, kSide, 13, 32),
                   "the last frame has it on the right");
        }
    }
    golden(sheet, static_cast<int>(kSide * kCount), static_cast<int>(kSide), update);

    // contain letterboxes a wide box; fill stretches into it.
    std::vector<std::uint8_t> wide(std::size_t{128} * 64 * 4U);
    expect(animation.render(0.0F, 128, 64, path::LottieFit::contain, wide).has_value() &&
               !red_at(wide, 128, 13, 32) && red_at(wide, 128, 45, 32),
           "contain centres the composition");
    expect(animation.render(0.0F, 128, 64, path::LottieFit::fill, wide).has_value() &&
               red_at(wide, 128, 26, 32),
           "fill stretches it");
    expect(!animation.render(0.0F, 0, 64, path::LottieFit::fill, wide).has_value(),
           "an empty box is refused");
#endif
}

path::LottieError error_of(std::string_view text, const path::LottieLimits& limits = {}) {
    const auto loaded = path::LottieAnimation::load(bytes_of(text), limits);
    expect(!loaded.has_value(), "the document is refused");
    return loaded ? path::LottieError::backend_failure : loaded.error();
}

void refuses_bad_documents() {
    using enum path::LottieError;
    expect(error_of("") == invalid_argument, "no bytes");
    expect(error_of("not json") == malformed, "not an object");
    expect(error_of("{\"layers\":[") == malformed, "truncated");
    expect(error_of(std::string(100, '{') + std::string(100, '}')) == limit_exceeded,
           "nested past the cap");
    expect(error_of(fixture(), {.max_input_bytes = 16}) == input_too_large, "too large");
#if defined(TESSERA_HAVE_THORVG)
    expect(error_of("{\"hello\":1}") == malformed, "JSON that is no animation");
    expect(error_of(fixture(), {.max_frames = 10}) == limit_exceeded, "too many frames");
    expect(error_of(fixture(), {.max_extent = 50}) == limit_exceeded, "too large a composition");
#endif
}

// ADR-127: a composition that contains itself, layers that parent each other, and an image that
// names a file.
void survives_hostile_documents() {
    constexpr std::string_view kCycle =
        R"({"v":"5.7.0","fr":30,"ip":0,"op":30,"w":10,"h":10,
"assets":[{"id":"a","layers":[{"ty":0,"refId":"a","ind":1,"ip":0,"op":30,"st":0,"ks":{},"w":10,"h":10}]}],
"layers":[{"ty":0,"refId":"a","ind":1,"ip":0,"op":30,"st":0,"ks":{},"w":10,"h":10}]})";
    constexpr std::string_view kExternal =
        R"({"v":"5.7.0","fr":30,"ip":0,"op":30,"w":10,"h":10,
"assets":[{"id":"i","w":10,"h":10,"u":"/etc/","p":"passwd","e":0}],
"layers":[{"ty":2,"refId":"i","ind":1,"ip":0,"op":30,"st":0,"ks":{}}]})";
    constexpr std::string_view kParents = R"({"v":"5.7.0","fr":30,"ip":0,"op":30,"w":10,"h":10,
"layers":[{"ty":3,"ind":1,"parent":2,"ip":0,"op":30,"st":0,"ks":{}},
{"ty":3,"ind":2,"parent":1,"ip":0,"op":30,"st":0,"ks":{}}]})";
#if defined(TESSERA_HAVE_THORVG)
    expect(error_of(kCycle) == path::LottieError::malformed, "a composition inside itself");
    expect(error_of(kParents) == path::LottieError::malformed, "a loop of parents");
    std::vector<std::uint8_t> pixels(10 * 10 * 4);
    auto external = path::LottieAnimation::load(bytes_of(kExternal));
    if (expect(external.has_value(), "an external image decodes as an empty layer")) {
        expect((*external)->render(1.0F, 10, 10, path::LottieFit::contain, pixels).has_value() &&
                   std::all_of(pixels.begin(), pixels.end(), [](std::uint8_t v) { return v == 0; }),
               "and reads no file");
    }
#endif
}

} // namespace

int main(int argc, char** argv) {
    const bool update = argc > 1 && std::string_view(argv[1]) == "--update-goldens";
    playback_advances_by_the_steps_it_is_given();
    loop_speed_segment_and_reduced_motion();
    decodes_and_rasterizes(update);
    refuses_bad_documents();
    survives_hostile_documents();
    return failures == 0 ? 0 : 1;
}
