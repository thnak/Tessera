// SPDX-License-Identifier: MIT
//
// The style hot paths the perf-hotpath pass rewrote must keep their results: the table-driven
// `is_inherited_property` and the cursor walk of `layout_digest`
// (docs/design/performance-findings.md).

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/layout_digest.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"

#include <cstddef>
#include <initializer_list>
#include <string>
#include <utility>

namespace {

using tessera::ui::style::ComputedStyle;
using tessera::ui::style::is_inherited_property;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "style_hot_path: " << message << "\n";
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

    // 5. compute_style inherits from the parent's delta only. The effective result must still be
    // the old one: every inherited property of the parent (declared or left at its default) is
    // the child's, and no non-inherited one is.
    {
        using tessera::ui::style::CascadeDeclaration;
        using tessera::ui::style::CascadeTable;
        using tessera::ui::style::Origin;
        using tessera::ui::style::PropertyRegistry;
        const PropertyRegistry registry;
        const auto declare = [](CascadeTable& table, const char* property, const char* value) {
            table.add(CascadeDeclaration{property, value, false, Origin::Author, {}, 1, {}});
        };
        CascadeTable parent_rules;
        declare(parent_rules, "color", "red");
        declare(parent_rules, "font-size", "20px");
        declare(parent_rules, "width", "50px");
        declare(parent_rules, "--accent", "teal");
        const ComputedStyle parent = registry.compute_with_initial(nullptr, parent_rules, nullptr);
        const ComputedStyle root = registry.compute_with_initial(nullptr, CascadeTable{}, nullptr);
        const ComputedStyle child = registry.compute_with_initial(&parent, CascadeTable{}, nullptr);
        bool same = true;
        std::size_t inherited_seen = 0;
        for (const auto& [name, value] : parent.properties()) {
            const auto inherited = child.find(name);
            if (is_inherited_property(name)) {
                ++inherited_seen;
                same = same && inherited != nullptr && *inherited == value;
            } else {
                const auto initial = root.find(name);
                same = same &&
                       ((inherited == nullptr && initial == nullptr) ||
                        (inherited != nullptr && initial != nullptr && *inherited == *initial));
            }
        }
        if (!expect(same, "a child holds the parent's inherited values and the initial rest") ||
            !expect(inherited_seen > 10, "the effective walk covered the inherited defaults") ||
            !expect(child.find("color") != nullptr && *child.find("color") == "rgb(255, 0, 0)" &&
                        child.find("font-size") != nullptr && *child.find("font-size") == "20px" &&
                        child.find("--accent") != nullptr && *child.find("--accent") == "teal",
                    "declared inherited values reach the child") ||
            !expect(child.delta().size() < parent.delta().size() + 1,
                    "the child's delta does not grow by the inherited defaults")) {
            return 4;
        }
    }

    {
        // A derived value is built once per shared style, survives copies, and is dropped by the
        // mutation that changes what it was derived from.
        ComputedStyle style;
        style.set("width", "10px");
        int builds = 0;
        const auto build = [&builds](const ComputedStyle& source) {
            ++builds;
            return source.find("width") != nullptr ? std::string(*source.find("width"))
                                                   : std::string("none");
        };
        const auto slot = ComputedStyle::DerivedSlot::Paint;
        const ComputedStyle copy = style;
        if (!expect(style.derived<std::string>(slot, build) == "10px" &&
                        copy.derived<std::string>(slot, build) == "10px" && builds == 1,
                    "copies of one style share its derived value") ||
            !expect(style.derived<std::string>(ComputedStyle::DerivedSlot::TextStyle, build) ==
                            "10px" &&
                        builds == 2,
                    "each slot is built on its own")) {
            return 5;
        }
        style.set("width", "20px"); // shared with `copy`: clones, the copy keeps its value
        if (!expect(style.derived<std::string>(slot, build) == "20px" && builds == 3 &&
                        copy.derived<std::string>(slot, build) == "10px" && builds == 3,
                    "a mutation rebuilds for the writer only")) {
            return 5;
        }
        style.set("width", "30px"); // sole holder: the cached value must not survive in place
        if (!expect(style.derived<std::string>(slot, build) == "30px",
                    "an in-place mutation drops the derived value")) {
            return 5;
        }
        const ComputedStyle empty;
        builds = 0;
        if (!expect(empty.derived<std::string>(slot, build) == "none" &&
                        empty.derived<std::string>(slot, build) == "none" && builds == 1,
                    "a style with no storage builds once")) {
            return 5;
        }
    }

    tessera::testing::out() << "style_hot_path: ok\n";
    return 0;
}
