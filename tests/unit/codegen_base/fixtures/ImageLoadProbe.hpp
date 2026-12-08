// SPDX-License-Identifier: MIT
// Developer class of the `ImageLoadProbe` fixture (ADR-040, #1358): the image codegen TSX test
// (`codegen_image_tsx_runtime_tests`) compiles the generated base produced at build time by
// `codegen_image_tsx_emit` and builds it. One `Image` binds `onLoad` (typed with the winning source
// index) and one binds `onError`; this test drives the generated tracker through the node's
// borrowed `load_observer` and proves the handlers run from `flush_update()`, not paint.
#pragma once

#include "ImageLoadProbe.g.hpp"

namespace demo {

class ImageLoadProbe final : public gen::ImageLoadProbeBase<ImageLoadProbe> {
private:
    friend struct gen::ImageLoadProbeBase<ImageLoadProbe>;
};

} // namespace demo
