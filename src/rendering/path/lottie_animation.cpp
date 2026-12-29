// SPDX-License-Identifier: MIT
//
// The checks every document passes before a backend sees it.

#include "tessera/rendering/path/lottie_animation.hpp"
#include "thorvg_lottie_loader.hpp"

namespace tessera::rendering::path {
namespace {

// The nesting of objects and arrays outside strings, which is what a recursive parser recurses on.
[[nodiscard]] std::expected<void, LottieError> check_shape(std::span<const std::byte> bytes,
                                                           std::uint32_t max_depth) noexcept {
    std::uint32_t depth = 0;
    bool in_string = false;
    bool escaped = false;
    bool opened = false;
    for (const std::byte byte : bytes) {
        const char c = static_cast<char>(byte);
        if (in_string) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                in_string = false;
            }
        } else if (c == '"') {
            in_string = true;
        } else if (c == '{' || c == '[') {
            if (!opened && c != '{') {
                return std::unexpected(LottieError::malformed);
            }
            opened = true;
            if (++depth > max_depth) {
                return std::unexpected(LottieError::limit_exceeded);
            }
        } else if (c == '}' || c == ']') {
            if (depth == 0) {
                return std::unexpected(LottieError::malformed);
            }
            --depth;
        } else if (c == '\0') {
            return std::unexpected(LottieError::malformed);
        }
    }
    if (!opened || depth != 0 || in_string) {
        return std::unexpected(LottieError::malformed);
    }
    return {};
}

} // namespace

std::string_view to_string(LottieError error) noexcept {
    switch (error) {
    case LottieError::unsupported:
        return "unsupported";
    case LottieError::invalid_argument:
        return "invalid_argument";
    case LottieError::input_too_large:
        return "input_too_large";
    case LottieError::malformed:
        return "malformed";
    case LottieError::limit_exceeded:
        return "limit_exceeded";
    case LottieError::backend_failure:
        return "backend_failure";
    }
    return "backend_failure";
}

std::expected<std::unique_ptr<LottieAnimation>, LottieError>
LottieAnimation::load(std::span<const std::byte> bytes, const LottieLimits& limits) {
    if (bytes.empty() || limits.max_input_bytes == 0 || limits.max_depth == 0 ||
        limits.max_frames == 0 || limits.max_extent == 0) {
        return std::unexpected(LottieError::invalid_argument);
    }
    if (bytes.size() > limits.max_input_bytes) {
        return std::unexpected(LottieError::input_too_large);
    }
    if (const auto shape = check_shape(bytes, limits.max_depth); !shape) {
        return std::unexpected(shape.error());
    }
#if defined(TESSERA_HAVE_THORVG)
    return load_lottie_thorvg(bytes, limits);
#else
    return std::unexpected(LottieError::unsupported);
#endif
}

} // namespace tessera::rendering::path
