// SPDX-License-Identifier: MIT
//
// Animated image sequence decode and the shared scheduler player under ManualClock
// (issue #1791 slice 4): animated WebP frames/durations/loops, target reduction, sequence limits,
// fake-provider validation, and ImageAnimationPlayer state transitions.

#include "tessera/rendering/image/image_animation.hpp"
#include "tessera/rendering/image/image_decoder_registry.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace image = tessera::rendering::image;
namespace runtime = tessera::runtime;

[[nodiscard]] bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "image_animation: " << message << "\n";
    }
    return condition;
}

[[nodiscard]] std::vector<std::uint8_t> read_fixture(const char* name) {
    const std::string path = std::string(TESSERA_IMAGE_FIXTURE_DIR) + "/" + name;
    std::ifstream file(path, std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(file)),
                                     std::istreambuf_iterator<char>());
}

[[nodiscard]] std::array<std::uint8_t, 4> pixel_at(const image::DecodedImage& image,
                                                   std::uint32_t x, std::uint32_t y) {
    const std::size_t index = (static_cast<std::size_t>(y) * image.width + x) * 4U;
    return {image.rgba[index], image.rgba[index + 1U], image.rgba[index + 2U],
            image.rgba[index + 3U]};
}

[[nodiscard]] bool near_value(std::optional<double> value, double expected) {
    return value.has_value() && *value - expected < 1.0e-6 && expected - *value < 1.0e-6;
}

bool animated_webp_sequence() {
    const std::vector<std::uint8_t> bytes = read_fixture("anim.webp");
    image::ImageDecoderRegistry registry;
    bool ok = expect(!bytes.empty(), "anim.webp fixture is present") && true;
    const auto info = registry.probe(bytes);
    ok = expect(info.has_value() && info->animated && info->width == 64U && info->height == 48U &&
                    info->frame_count == 0U,
                "probe reports an animated WebP with unknown header frame count") &&
         ok;
    const auto sequence = registry.decode_sequence(bytes);
    ok = expect(sequence.has_value() && sequence->frames.size() == 2U &&
                    sequence->width == 64U && sequence->height == 48U &&
                    sequence->format == image::ImageFormat::webp && sequence->loop_count == 0U,
                "decode_sequence yields the two-frame infinite loop") &&
         ok;
    if (!sequence.has_value()) {
        return false;
    }
    for (const image::ImageFrame& frame : sequence->frames) {
        ok = expect(frame.duration_ms == 100U, "each frame carries its demuxed duration") && ok;
        ok = expect(frame.image.source_width == 64U && frame.image.source_height == 48U &&
                        frame.image.width == 64U && frame.image.height == 48U,
                    "frame source and raster dims match the canvas") &&
             ok;
    }
    const auto first = pixel_at(sequence->frames[0].image, 0U, 0U);
    const auto second = pixel_at(sequence->frames[1].image, 0U, 0U);
    ok = expect(first[0] > 180U && first[2] < 60U && first[3] == 255U,
                "first frame is the red frame") &&
         ok;
    ok = expect(second[2] > 180U && second[0] < 60U && second[3] == 255U,
                "second frame is the blue frame") &&
         ok;

    image::ImageLimits one_frame;
    one_frame.max_frames = 1U;
    ok = expect(registry.decode_sequence(bytes, one_frame).error() ==
                    image::ImageError::limit_exceeded,
                "max_frames rejects an animation with more frames") &&
         ok;
    image::ImageLimits small_bytes;
    small_bytes.max_sequence_bytes = 1024U;
    ok = expect(registry.decode_sequence(bytes, small_bytes).error() ==
                    image::ImageError::limit_exceeded,
                "max_sequence_bytes bounds total decoded animation bytes") &&
         ok;

    const auto reduced = registry.decode_sequence(bytes, {}, image::DecodeTarget{32U, 24U});
    ok = expect(reduced.has_value() && reduced->frames.size() == 2U &&
                    reduced->frames[0].image.width == 32U &&
                    reduced->frames[0].image.height == 24U &&
                    reduced->frames[0].image.source_width == 64U &&
                    reduced->frames[0].image.source_height == 48U,
                "each frame reduces inside the target box and keeps source dims") &&
         ok;
    if (reduced.has_value()) {
        ok = expect(pixel_at(reduced->frames[0].image, 4U, 4U)[0] > 180U &&
                        pixel_at(reduced->frames[1].image, 4U, 4U)[2] > 180U,
                    "reduced frames keep their colours") &&
             ok;
    }

    const std::vector<std::uint8_t> png = read_fixture("checker.png");
    ok = expect(registry.decode_sequence(png).error() == image::ImageError::unsupported_format,
                "a still PNG has no sequence decoder") &&
         ok;
    return ok;
}

class SequenceDecoder final : public image::IImageDecoder {
public:
    enum class Mode : std::uint8_t { ok, empty, too_many, short_raster, wrong_source, throws };

    explicit SequenceDecoder(Mode mode) : mode_(mode) {}

    [[nodiscard]] image::ImageDecoderCapabilities capabilities() const override {
        image::ImageDecoderCapabilities caps;
        caps.name = "sequence_fake";
        caps.signature_count = 1U;
        caps.signatures[0] = image::image_signature_prefix(
            std::string_view("\x89PNG\r\n\x1a\n", 8U));
        caps.supports_animation = true;
        return caps;
    }

    [[nodiscard]] std::expected<image::ImageInfo, image::ImageError>
    probe(std::span<const std::uint8_t>) const override {
        image::ImageInfo info;
        info.width = 4U;
        info.height = 4U;
        info.animated = true;
        info.frame_count = 0U;
        return info;
    }

    [[nodiscard]] std::expected<image::DecodedImage, image::ImageError>
    decode(const image::ImageInput&, const image::DecodeTarget&,
           runtime::CancellationToken) const override {
        return std::unexpected(image::ImageError::unsupported_format);
    }

    [[nodiscard]] std::expected<image::FrameSequence, image::ImageError>
    decode_sequence(const image::ImageInput&, const image::DecodeTarget&,
                    runtime::CancellationToken) const override {
        ++sequence_calls;
        if (mode_ == Mode::throws) {
            throw std::runtime_error("sequence provider failure");
        }
        image::FrameSequence sequence;
        sequence.width = 4U;
        sequence.height = 4U;
        if (mode_ == Mode::empty) {
            return sequence;
        }
        const std::size_t count = mode_ == Mode::too_many ? 3U : 2U;
        for (std::size_t index = 0; index < count; ++index) {
            image::DecodedImage frame;
            frame.width = 4U;
            frame.height = 4U;
            frame.source_width = mode_ == Mode::wrong_source ? 5U : 4U;
            frame.source_height = 4U;
            frame.rgba.assign(4U * 4U * 4U, 0U);
            if (mode_ == Mode::short_raster) {
                frame.rgba.pop_back();
            }
            sequence.frames.push_back(image::ImageFrame{std::move(frame), 100U});
        }
        return sequence;
    }

    mutable std::uint64_t sequence_calls = 0;

private:
    Mode mode_ = Mode::ok;
};

[[nodiscard]] std::vector<std::uint8_t> fake_png_bytes() {
    return {0x89U, 0x50U, 0x4EU, 0x47U, 0x0DU, 0x0AU, 0x1AU, 0x0AU, 1U, 2U, 3U};
}

bool framework_sequence_validation() {
    const std::vector<std::uint8_t> bytes = fake_png_bytes();
    bool ok = true;
    {
        auto fake = std::make_unique<SequenceDecoder>(SequenceDecoder::Mode::ok);
        SequenceDecoder* raw = fake.get();
        image::ImageDecoderRegistry registry(false);
        ok = expect(registry.register_decoder(std::move(fake)), "sequence fake registers") && ok;
        const auto sequence = registry.decode_sequence(bytes);
        ok = expect(sequence.has_value() && sequence->frames.size() == 2U &&
                        sequence->frames[0].duration_ms == 100U,
                    "a valid fake sequence passes framework validation") &&
             ok;
        ok = expect(raw->sequence_calls == 1U, "provider sequence decode was called once") && ok;
        runtime::CancellationSource source;
        source.cancel();
        ok = expect(registry.decode_sequence(bytes, {}, {}, source.token()).error() ==
                        image::ImageError::cancelled,
                    "a cancelled sequence request returns cancelled") &&
             ok;
        ok = expect(raw->sequence_calls == 1U, "cancelled sequence never calls the provider") && ok;
    }
    {
        image::ImageDecoderRegistry registry(false);
        (void)registry.register_decoder(std::make_unique<SequenceDecoder>(SequenceDecoder::Mode::empty));
        ok = expect(registry.decode_sequence(bytes).error() == image::ImageError::malformed,
                    "an empty sequence is malformed") &&
             ok;
    }
    {
        image::ImageDecoderRegistry registry(false);
        (void)registry.register_decoder(
            std::make_unique<SequenceDecoder>(SequenceDecoder::Mode::too_many));
        image::ImageLimits limits;
        limits.max_frames = 2U;
        ok = expect(registry.decode_sequence(bytes, limits).error() ==
                        image::ImageError::limit_exceeded,
                    "post-decode frame count is capped by max_frames") &&
             ok;
    }
    {
        image::ImageDecoderRegistry registry(false);
        (void)registry.register_decoder(
            std::make_unique<SequenceDecoder>(SequenceDecoder::Mode::short_raster));
        ok = expect(registry.decode_sequence(bytes).error() == image::ImageError::malformed,
                    "a short frame raster is malformed") &&
             ok;
    }
    {
        image::ImageDecoderRegistry registry(false);
        (void)registry.register_decoder(
            std::make_unique<SequenceDecoder>(SequenceDecoder::Mode::wrong_source));
        ok = expect(registry.decode_sequence(bytes).error() == image::ImageError::malformed,
                    "frame source dims must match the probe") &&
             ok;
    }
    {
        image::ImageDecoderRegistry registry(false);
        (void)registry.register_decoder(std::make_unique<SequenceDecoder>(SequenceDecoder::Mode::throws));
        ok = expect(registry.decode_sequence(bytes).error() == image::ImageError::malformed,
                    "a sequence provider exception becomes malformed") &&
             ok;
    }
    return ok;
}

bool animation_player() {
    const std::vector<std::uint8_t> bytes = read_fixture("anim.webp");
    image::ImageDecoderRegistry registry;
    auto sequence = registry.decode_sequence(bytes);
    if (!sequence.has_value()) {
        return expect(false, "fixture sequence decodes for the player test");
    }
    runtime::ManualClock clock;
    image::ImageAnimationPlayer player(std::move(*sequence), clock);
    bool ok = expect(player.play().has_value() &&
                         player.state() == runtime::FramePlayState::playing,
                     "player starts playing") &&
             true;
    ok = expect(player.current_index() == 0U && player.current_frame() != nullptr &&
                    pixel_at(*player.current_frame(), 0U, 0U)[0] > 180U,
                "player starts on the red frame") &&
         ok;
    ok = expect(!player.advance() && player.current_index() == 0U, "t=0 stays on frame 0") && ok;
    ok = expect(near_value(player.next_deadline_seconds(), 0.1), "first deadline is 100 ms") && ok;
    clock.advance(0.05);
    ok = expect(!player.advance() && player.current_index() == 0U, "mid-frame stays red") && ok;
    clock.advance(0.05);
    ok = expect(player.advance() && player.current_index() == 1U &&
                    pixel_at(*player.current_frame(), 0U, 0U)[2] > 180U,
                "at 100 ms the player shows the blue frame") &&
         ok;
    ok = expect(near_value(player.next_deadline_seconds(), 0.2), "second deadline is 200 ms") && ok;
    clock.advance(0.10);
    ok = expect(player.advance() && player.current_index() == 0U &&
                    pixel_at(*player.current_frame(), 0U, 0U)[0] > 180U,
                "at 200 ms the infinite loop returns to red") &&
         ok;
    clock.advance(0.05);
    ok = expect(!player.advance() && player.current_index() == 0U, "advance mid-loop") && ok;
    player.pause();
    clock.advance(0.5);
    ok = expect(player.state() == runtime::FramePlayState::paused && !player.advance() &&
                    player.current_index() == 0U &&
                    player.next_deadline_seconds() == std::nullopt,
                "paused player holds the frame despite the clock") &&
         ok;
    ok = expect(player.play().has_value() &&
                    near_value(player.next_deadline_seconds(), 0.8),
                "resumed player keeps the paused position (deadline 0.8)") &&
         ok;
    player.stop();
    ok = expect(player.state() == runtime::FramePlayState::stopped &&
                    player.current_index() == 0U,
                "stop resets the player") &&
         ok;

    image::FrameSequence finite;
    finite.width = 1U;
    finite.height = 1U;
    finite.loop_count = 1U;
    for (std::uint8_t shade = 1U; shade <= 2U; ++shade) {
        image::DecodedImage frame;
        frame.width = 1U;
        frame.height = 1U;
        frame.source_width = 1U;
        frame.source_height = 1U;
        frame.rgba = {shade, shade, shade, 255U};
        finite.frames.push_back(image::ImageFrame{std::move(frame), 100U});
    }
    runtime::ManualClock finite_clock;
    image::ImageAnimationPlayer finite_player(std::move(finite), finite_clock);
    ok = expect(finite_player.play().has_value() && !finite_player.advance() &&
                    finite_player.current_index() == 0U,
                "finite player starts on frame 0") &&
         ok;
    finite_clock.advance(0.15);
    ok = expect(finite_player.advance() && finite_player.current_index() == 1U,
                "finite player enters frame 1") &&
         ok;
    finite_clock.advance(0.10);
    ok = expect(!finite_player.advance() && finite_player.current_index() == 1U &&
                    finite_player.state() == runtime::FramePlayState::finished &&
                    finite_player.current_frame() != nullptr &&
                    finite_player.next_deadline_seconds() == std::nullopt,
                "finite player holds the last frame and finishes") &&
         ok;
    ok = expect(finite_player.play().has_value() &&
                    finite_player.current_index() == 0U &&
                    finite_player.state() == runtime::FramePlayState::playing &&
                    near_value(finite_player.next_deadline_seconds(), 0.35),
                "play restarts a finished finite player") &&
         ok;

    runtime::ManualClock empty_clock;
    image::ImageAnimationPlayer empty_player(image::FrameSequence{}, empty_clock);
    ok = expect(empty_player.play().error() == runtime::FrameScheduleError::empty_timeline &&
                    empty_player.current_frame() == nullptr,
                "an empty sequence player reports empty_timeline") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = animated_webp_sequence() && ok;
    ok = framework_sequence_validation() && ok;
    ok = animation_player() && ok;
    if (!ok) {
        tessera::testing::err() << "image_animation: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "image_animation: ok\n";
    return 0;
}
