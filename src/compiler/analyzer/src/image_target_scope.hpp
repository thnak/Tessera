// SPDX-License-Identifier: MIT

#pragma once

#include <string_view>

// The image decode target of the front end pass active on this thread: the `<picture>` rewrite
// drops a `<source type>` the target cannot decode (#1299 decision 2). `expand_custom_hooks`
// installs the caller's `FrontEndOptions::image_target` for the shim pass; a direct `expand_shims`
// call (tests, tools) runs with the empty baseline (PNG/JPEG/WebP).
namespace tessera::compiler::jsx::internal {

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

} // namespace tessera::compiler::jsx::internal
