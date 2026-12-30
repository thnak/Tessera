// SPDX-License-Identifier: MIT
// Developer class of the `ImageListProbe` fixture (ADR-040, V-36): the image codegen TSX test
// compiles the generated base of a list template whose `img src` reads the loop record.
#pragma once

#include "ImageListProbe.g.hpp"

namespace demo {

class ImageListProbe final : public gen::ImageListProbeBase<ImageListProbe> {
private:
    friend struct gen::ImageListProbeBase<ImageListProbe>;
};

} // namespace demo
