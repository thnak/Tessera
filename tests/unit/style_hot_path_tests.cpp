// SPDX-License-Identifier: MIT
//
// The style hot paths the perf-hotpath pass rewrote must keep their results: the table-driven
// `is_inherited_property` and the cursor walk of `layout_digest`
// (docs/design/performance-findings.md).

#include "tessera/ui/style/cascade.hpp"
#include "tessera/ui/style/layout_digest.hpp"

#include <initializer_list>
#include <iostream>
#include <utility>

namespace {

using tessera::ui::style::ComputedStyle;
using tessera::ui::style::is_inherited_property;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "style_hot_path: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    // 4. is_inherited_property: the table-driven lookup must agree with the documented set. Every
    // registered name, the font-* family, custom properties and the near misses on either side.
    {
        const char* const inherited_names[] = {"border-collapse",
                                               "border-spacing",
                                               "caption-side",
                                               "color",
                                               "color-scheme",
                                               "cursor",
                                               "direction",
                                               "font",
                                               "font-family",
                                               "font-size",
                                               "font-stretch",
                                               "font-style",
                                               "font-variant",
                                               "font-weight",
                                               "letter-spacing",
                                               "line-height",
                                               "list-style-position",
                                               "list-style-type",
                                               "pointer-events",
                                               "text-align",
                                               "text-decoration-color",
                                               "text-decoration-line",
                                               "text-decoration-style",
                                               "text-decoration-thickness",
                                               "text-transform",
                                               "user-select",
                                               "visibility",
                                               "white-space",
                                               "word-spacing",
                                               "writing-mode",
                                               "font-feature-settings",
                                               "font-variant-caps",
                                               "--brand",
                                               "--"};
        for (const char* name : inherited_names) {
            if (!expect(is_inherited_property(name), name)) {
                return 1;
            }
        }
        const char* const plain_names[] = {"",          "-",       "-x",    "colors",  "colo",
                                           "Color",     "display", "width", "zoom",    "border",
                                           "cursors",   "fon",     "fonts", "z-index", "visibilit",
                                           "word-spac", "wri",     "a",     "text",    "{"};
        for (const char* name : plain_names) {
            if (!expect(!is_inherited_property(name), name)) {
                return 2;
            }
        }
    }

    // 5. The layout digest walks the effective style with one forward cursor over the layout
    // property set: a change to the first and the last member must still move it, a paint-only
    // property after the last member must not, and insertion order must not matter.
    {
        const auto digest_of =
            [](std::initializer_list<std::pair<const char*, const char*>> props) {
                ComputedStyle style;
                for (const auto& [name, value] : props) {
                    style.set(name, value);
                }
                return tessera::ui::style::layout_digest(style);
            };
        const auto base = digest_of({{"display", "block"}, {"width", "10px"}});
        if (!expect(base == digest_of({{"width", "10px"}, {"display", "block"}}),
                    "layout digest ignores insertion order") ||
            !expect(base !=
                        digest_of(
                            {{"display", "block"}, {"width", "10px"}, {"align-content", "center"}}),
                    "the first layout property moves the digest") ||
            !expect(base != digest_of(
                                {{"display", "block"}, {"width", "10px"}, {"word-spacing", "2px"}}),
                    "the last layout property moves the digest") ||
            !expect(base == digest_of({{"display", "block"},
                                       {"width", "10px"},
                                       {"z-index", "3"},
                                       {"color", "red"},
                                       {"background-color", "blue"}}),
                    "paint-only properties do not move the digest")) {
            return 3;
        }
    }

    std::cout << "style_hot_path: ok\n";
    return 0;
}
