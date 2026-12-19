// SPDX-License-Identifier: MIT

#pragma once

#include <string_view>

// The image decode target of the generate() call active on this thread: a structured `Image
// sources` group whose `type` the target cannot decode is left out of the emitted payload (#1299
// decision 2, #1359). Installed from `CodegenOptions::image_target` by generate(); a direct
// emitter call sees the empty baseline (PNG/JPEG/WebP).
namespace tessera::compiler::codegen::internal {

inline thread_local std::string_view g_image_target;

[[nodiscard]] inline std::string_view active_image_target() noexcept {
    return g_image_target;
}

class ImageTargetScope {
public:
    explicit ImageTargetScope(std::string_view target) noexcept
        : previous_(g_image_target) {
        g_image_target = target;
    }
    ~ImageTargetScope() {
        g_image_target = previous_;
    }
    ImageTargetScope(const ImageTargetScope&) = delete;
    ImageTargetScope& operator=(const ImageTargetScope&) = delete;

private:
    std::string_view previous_;
};

} // namespace tessera::compiler::codegen::internal
