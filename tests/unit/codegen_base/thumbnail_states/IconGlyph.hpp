// SPDX-License-Identifier: MIT
//
// Developer-owned half of `IconGlyph` in the `library_thumbnail_states` fixture. The TSX has only
// inline handlers, so there is nothing to define.

#pragma once

#include "IconGlyph.g.hpp"

namespace thumbnail_states {

class IconGlyph final : public gen::IconGlyphBase<IconGlyph> {
private:
    friend struct gen::IconGlyphBase<IconGlyph>;
};

} // namespace thumbnail_states
