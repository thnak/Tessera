// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library IconGlyph fixture (ADR-040): the library component has no
// bind:: region, so the class only names itself. Never regenerated.

#pragma once

#include "IconGlyph.g.hpp"

namespace topnav_overflow_demo {

class IconGlyph final : public gen::IconGlyphBase<IconGlyph> {
public:
private:
    friend struct gen::IconGlyphBase<IconGlyph>;
};

} // namespace topnav_overflow_demo
