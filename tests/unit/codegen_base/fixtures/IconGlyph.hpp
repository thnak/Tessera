// SPDX-License-Identifier: MIT
//
// Developer-owned class of the IconGlyph runtime fixture (issue #1654, ADR-040): the bases come
// from `library_topnav_lowering_tests --write`; this class is never regenerated.

#pragma once

#include "IconGlyph.g.hpp"

namespace topnav_demo {

class IconGlyph final : public gen::IconGlyphBase<IconGlyph> {
public:
private:
    friend struct gen::IconGlyphBase<IconGlyph>;
};

} // namespace topnav_demo
