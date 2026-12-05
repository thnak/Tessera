// SPDX-License-Identifier: MIT
// Developer class of the `GalleryImg` fixture (ADR-040): the image codegen TSX test
// (`codegen_image_tsx_runtime_tests`) compiles the generated base produced at build time by
// `codegen_image_tsx_emit` and builds it, then paints the scene it mounts so a generated
// `<img srcSet sizes>` becomes a real `ImageDraw` with a selected candidate. Developer code goes in
// GalleryImg.hpp/.cpp; the base is regenerated wholesale.
#pragma once

#include "ImageTsxGallery.g.hpp"

namespace demo {

class GalleryImg final : public gen::ImageTsxGalleryBase<GalleryImg> {
private:
    friend struct gen::ImageTsxGalleryBase<GalleryImg>;
};

} // namespace demo
