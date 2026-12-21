// SPDX-License-Identifier: MIT

#pragma once

namespace tessera::rendering::gpu {

// The carved-out box of a box shadow in local px: centre relative to the quad centre and half size.
// All zero subtracts nothing (every primitive other than a shadow quad). Declared at namespace
// scope, not inside the renderer, so a default argument may use it (a nested class's default member
// initializers are not available while the enclosing class is still incomplete).
struct ShadowCarveBox {
    float x = 0;
    float y = 0;
    float half_width = 0;
    float half_height = 0;
};

} // namespace tessera::rendering::gpu
