// SPDX-License-Identifier: MIT

// A `Text` element and a multi-line `TextArea` wrap by default; a single-line `TextInput` and any
// other carrier only when PaintData opts in (a long paragraph was measured on two lines by layout
// but painted on one). The Notes editor's body area is the TextArea case: it holds markdown that
// ran off the right edge because the carrier did not wrap (issue #1276 follow-up).

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/text_wrap.hpp"

int main() {
    using tessera::ui::paint_wraps;
    using tessera::ui::PaintData;
    using tessera::ui::PaintWrap;

    bool ok = true;
    PaintData data;
    ok &= paint_wraps(tessera::ui::ElementKind::named("Text"), data);
    ok &= paint_wraps(tessera::ui::ElementKind::named("TextArea"), data);
    ok &= !paint_wraps(tessera::ui::ElementKind::named("TextInput"), data);
    ok &= !paint_wraps(tessera::ui::ElementKind::named("Button"), data);
    data.wrap = PaintWrap::Wrap;
    ok &= paint_wraps(tessera::ui::ElementKind::named("TextInput"), data);
    if (!ok) {
        tessera::testing::err() << "paint_wrap_policy: unexpected wrap decision\n";
    }
    return ok ? 0 : 1;
}
