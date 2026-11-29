// SPDX-License-Identifier: MIT
//
// Developer-owned half of `IconGlyph` in the `library_toggle_uncontrolled` fixture (#1048). The TSX
// has only inline handlers, so there is nothing to define.

#pragma once

#include "IconGlyph.g.hpp"

namespace toggle_uncontrolled {

class IconGlyph final : public gen::IconGlyphBase<IconGlyph> {
private:
    friend struct gen::IconGlyphBase<IconGlyph>;
};

} // namespace toggle_uncontrolled
