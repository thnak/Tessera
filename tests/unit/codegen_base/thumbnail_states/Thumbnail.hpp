// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Thumbnail` in the `library_thumbnail_states` fixture. The TSX has only
// inline handlers, so there is nothing to define.

#pragma once

#include "Thumbnail.g.hpp"

namespace thumbnail_states {

class Thumbnail final : public gen::ThumbnailBase<Thumbnail> {
private:
    friend struct gen::ThumbnailBase<Thumbnail>;
};

} // namespace thumbnail_states
