// SPDX-License-Identifier: MIT
//
// The Lottie decoder seam (ADR-154, docs/specs/components/Lottie.md): bytes of a Bodymovin/Lottie
// JSON document in, frames as straight-alpha RGBA8 out. The backend is ThorVG's Lottie loader; no
// ThorVG type appears here. A build without ThorVG answers `LottieError::unsupported`.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace tessera::rendering::path {

enum class LottieError : std::uint8_t {
    unsupported,
    invalid_argument,
    input_too_large,
    malformed,
    limit_exceeded,
    backend_failure,
};

[[nodiscard]] std::string_view to_string(LottieError error) noexcept;

// The document is untrusted authoring data (ADR-127): every dimension it can grow in has a cap.
struct LottieLimits {
    std::size_t max_input_bytes = 4U * 1024U * 1024U;
    std::uint32_t max_depth = 64;     // JSON nesting
    std::uint32_t max_frames = 36000; // ten minutes at 60 fps
    std::uint32_t max_extent = 4096;  // composition and raster side, in pixels
};

// How the composition box is mapped into the raster box.
enum class LottieFit : std::uint8_t { contain, cover, fill };

// A half-open range of composition frames.
struct LottieSegment {
    float begin = 0.0F;
    float end = 0.0F;
};

// One decoded animation. Not thread-safe.
class LottieAnimation {
public:
    [[nodiscard]] static std::expected<std::unique_ptr<LottieAnimation>, LottieError>
    load(std::span<const std::byte> bytes, const LottieLimits& limits = {});

    virtual ~LottieAnimation() = default;
    LottieAnimation(const LottieAnimation&) = delete;
    LottieAnimation& operator=(const LottieAnimation&) = delete;

    [[nodiscard]] virtual float width() const noexcept = 0;
    [[nodiscard]] virtual float height() const noexcept = 0;
    [[nodiscard]] virtual float frame_rate() const noexcept = 0;
    [[nodiscard]] virtual float frame_count() const noexcept = 0;
    // The range a named marker of the document covers.
    [[nodiscard]] virtual std::optional<LottieSegment> marker(std::string_view name) const = 0;
    // Draws composition frame `frame` into `rgba`, `width * height * 4` bytes, rows tightly packed.
    [[nodiscard]] virtual std::expected<void, LottieError> render(float frame, std::uint32_t width,
                                                                  std::uint32_t height,
                                                                  LottieFit fit,
                                                                  std::span<std::uint8_t> rgba) = 0;

protected:
    LottieAnimation() = default;
};

} // namespace tessera::rendering::path
