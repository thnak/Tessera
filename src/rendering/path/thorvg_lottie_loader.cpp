// SPDX-License-Identifier: MIT
//
// Lottie frames through ThorVG's Lottie loader (ADR-154). One of the adapter files allowed to
// include ThorVG (the configure-time layering gate in CMakeLists.txt).

#include "lottie_graph.hpp"
#include "thorvg_lottie_loader.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <thorvg.h>
#include <thorvg_lottie.h>
#include <vector>

// Defined by the Lottie archive (cmake/ThorVG.cmake): tells ThorVG's loader registry how to make a
// Lottie loader. Calling it is what links the loader into an application.
void tessera_tvg_register_lottie();

namespace tessera::rendering::path {
namespace {

// ThorVG's engine stays up for the process. Its last `term` frees every thread's raster pool but
// clears only the calling thread's pointer to it, so a Lottie worker would draw into freed memory.
[[nodiscard]] bool engine_started() noexcept {
    static const bool started = tvg::Initializer::init(0) == tvg::Result::Success;
    return started;
}

class ThorvgLottie final : public LottieAnimation {
public:
    ThorvgLottie() = default;
    ~ThorvgLottie() override {
        delete canvas_; // releases its reference to the picture before the animation goes
        delete animation_;
    }

    [[nodiscard]] std::expected<void, LottieError> open(std::span<const std::byte> bytes,
                                                        const LottieLimits& limits) {
        tessera_tvg_register_lottie();
        if (!engine_started()) {
            return std::unexpected(LottieError::backend_failure);
        }
        animation_ = tvg::LottieAnimation::gen();
        canvas_ = tvg::SwCanvas::gen();
        if (animation_ == nullptr || canvas_ == nullptr) {
            return std::unexpected(LottieError::backend_failure);
        }
        tvg::Picture* const picture = animation_->picture();
        if (picture->load(reinterpret_cast<const char*>(bytes.data()),
                          static_cast<std::uint32_t>(bytes.size()), "lot", nullptr,
                          true) != tvg::Result::Success) {
            return std::unexpected(LottieError::malformed);
        }
        const float duration = animation_->duration();
        frame_count_ = animation_->totalFrame();
        if (picture->size(&width_, &height_) != tvg::Result::Success || !positive(width_) ||
            !positive(height_) || !positive(duration) || !positive(frame_count_)) {
            return std::unexpected(LottieError::malformed);
        }
        const float extent = static_cast<float>(limits.max_extent);
        if (width_ > extent || height_ > extent ||
            frame_count_ > static_cast<float>(limits.max_frames)) {
            return std::unexpected(LottieError::limit_exceeded);
        }
        frame_rate_ = frame_count_ / duration;
        max_extent_ = limits.max_extent;
        if (canvas_->add(picture) != tvg::Result::Success) {
            return std::unexpected(LottieError::backend_failure);
        }
        return {};
    }

    [[nodiscard]] float width() const noexcept override {
        return width_;
    }
    [[nodiscard]] float height() const noexcept override {
        return height_;
    }
    [[nodiscard]] float frame_rate() const noexcept override {
        return frame_rate_;
    }
    [[nodiscard]] float frame_count() const noexcept override {
        return frame_count_;
    }

    [[nodiscard]] std::optional<LottieSegment> marker(std::string_view name) const override {
        const std::uint32_t count = animation_->markersCnt();
        for (std::uint32_t i = 0; i < count; ++i) {
            LottieSegment segment;
            const char* const found = animation_->marker(i, &segment.begin, &segment.end);
            if (found != nullptr && name == found) {
                return segment;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] std::vector<LottieMarker> markers() const override {
        std::vector<LottieMarker> found;
        const std::uint32_t count = animation_->markersCnt();
        for (std::uint32_t i = 0; i < count; ++i) {
            LottieSegment segment;
            if (const char* const name = animation_->marker(i, &segment.begin, &segment.end)) {
                found.push_back({name, segment});
            }
        }
        return found;
    }

    [[nodiscard]] std::expected<void, LottieError> render(float frame, std::uint32_t width,
                                                          std::uint32_t height, LottieFit fit,
                                                          std::span<std::uint8_t> rgba) override {
        if (width == 0 || height == 0 || width > max_extent_ || height > max_extent_ ||
            rgba.size() < std::size_t{width} * height * 4U || !std::isfinite(frame)) {
            return std::unexpected(LottieError::invalid_argument);
        }
        // ThorVG wants 32-bit pixels; the caller's bytes need not be aligned.
        pixels_.assign(std::size_t{width} * height, 0U);
        if (canvas_->target(pixels_.data(), width, width, height, tvg::ColorSpace::ABGR8888S) !=
            tvg::Result::Success) {
            return std::unexpected(LottieError::backend_failure);
        }
        float scale_x = static_cast<float>(width) / width_;
        float scale_y = static_cast<float>(height) / height_;
        if (fit != LottieFit::fill) {
            const float scale =
                fit == LottieFit::cover ? std::max(scale_x, scale_y) : std::min(scale_x, scale_y);
            scale_x = scale_y = scale;
        }
        tvg::Picture* const picture = animation_->picture();
        static_cast<void>(picture->size(width_ * scale_x, height_ * scale_y));
        static_cast<void>(
            picture->translate((static_cast<float>(width) - width_ * scale_x) * 0.5F,
                               (static_cast<float>(height) - height_ * scale_y) * 0.5F));
        // "Insufficient condition" is ThorVG's answer for the frame it already shows.
        static_cast<void>(animation_->frame(std::clamp(frame, 0.0F, frame_count_ - 1.0F)));
        if (canvas_->update() != tvg::Result::Success ||
            canvas_->draw(true) != tvg::Result::Success ||
            canvas_->sync() != tvg::Result::Success) {
            return std::unexpected(LottieError::backend_failure);
        }
        std::memcpy(rgba.data(), pixels_.data(), pixels_.size() * sizeof(std::uint32_t));
        return {};
    }

private:
    [[nodiscard]] static bool positive(float value) noexcept {
        return std::isfinite(value) && value > 0.0F;
    }

    tvg::LottieAnimation* animation_ = nullptr;
    tvg::SwCanvas* canvas_ = nullptr;
    std::vector<std::uint32_t> pixels_;
    float width_ = 0.0F;
    float height_ = 0.0F;
    float frame_rate_ = 0.0F;
    float frame_count_ = 0.0F;
    std::uint32_t max_extent_ = 0;
};

} // namespace

std::expected<std::unique_ptr<LottieAnimation>, LottieError>
load_lottie_thorvg(std::span<const std::byte> bytes, const LottieLimits& limits) {
    try {
        if (const auto graph = check_lottie_graph(bytes); !graph) {
            return std::unexpected(graph.error());
        }
        auto animation = std::make_unique<ThorvgLottie>();
        if (const auto opened = animation->open(bytes, limits); !opened) {
            return std::unexpected(opened.error());
        }
        return std::unique_ptr<LottieAnimation>(std::move(animation));
    } catch (const std::bad_alloc&) {
        return std::unexpected(LottieError::backend_failure);
    }
}

} // namespace tessera::rendering::path
