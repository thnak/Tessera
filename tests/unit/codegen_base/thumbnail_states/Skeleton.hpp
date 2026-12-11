// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Skeleton` in the `library_thumbnail_states` fixture. The TSX has only
// inline handlers, so there is nothing to define.

#pragma once

#include "Skeleton.g.hpp"

namespace thumbnail_states {

class Skeleton final : public gen::SkeletonBase<Skeleton> {
private:
    friend struct gen::SkeletonBase<Skeleton>;
};

} // namespace thumbnail_states
