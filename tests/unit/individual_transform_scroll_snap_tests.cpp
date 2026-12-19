// SPDX-License-Identifier: MIT
//
// Issue #1308: the individual `translate`/`rotate`/`scale` properties (composition order,
// grammar, 3D rejection) and the CSS Scroll Snap properties (grammar, shorthand expansion,
// initial values, `@supports`). `scroll-snap-stop` is validated and computed only; the rest of
// the family drives the controller (see scroll_snap_tests).

#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"
#include "tessera/ui/style/transform/transform.hpp"

#include <cmath>
#include <string>
#include <string_view>

namespace {

using tessera::rendering::rhi::Mat3;
using tessera::ui::style::compute_transform;
using tessera::ui::style::Declaration;
using tessera::ui::style::IndividualTransforms;
using tessera::ui::style::PropertyRegistry;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "individual_transform_scroll_snap: " << message << "\n";
    }
    return condition;
}

bool near_point(const Mat3& matrix, float x, float y, float want_x, float want_y) {
    float out_x = 0.0f;
    float out_y = 0.0f;
    matrix.transform_point(x, y, out_x, out_y);
    return std::abs(out_x - want_x) < 0.01f && std::abs(out_y - want_y) < 0.01f;
}

bool supported(const PropertyRegistry& registry, std::string_view text) {
    const auto parsed = tessera::ui::style::parse_supports_condition(text);
    return parsed.ok && tessera::ui::style::evaluate_supports(parsed.condition, registry);
}

bool accepted(const PropertyRegistry& registry, const char* property, const char* value) {
    const auto result = registry.expand(Declaration{property, value, false, 0});
    return !result.declarations.empty() && result.diagnostics.empty();
}

bool composition() {
    const auto both =
        compute_transform("none", "0 0", IndividualTransforms{"10px 0", "none", "2"}, 100, 100);
    // scale first (1 -> 2), then translate: (1, 1) -> (2, 2) -> (12, 2).
    const auto list =
        compute_transform("scale(2)", "0 0", IndividualTransforms{"10px 0", "", ""}, 100, 100);
    // The list is applied before translate, which is outside it: the move is not doubled.
    const auto rotated =
        compute_transform("none", "", IndividualTransforms{"none", "90deg", "none"}, 100, 100);
    const auto percent =
        compute_transform("none", "0 0", IndividualTransforms{"50% 10%", "", ""}, 200, 100);
    const auto scale_percent =
        compute_transform("none", "0 0", IndividualTransforms{"", "", "50% 200%"}, 100, 100);
    const auto z_rotate =
        compute_transform("none", "", IndividualTransforms{"", "z 90deg", ""}, 100, 100);
    return expect(both && near_point(*both, 1, 1, 12, 2), "translate after scale") &&
           expect(list && near_point(*list, 1, 1, 12, 2), "translate is outside the list") &&
           expect(rotated && near_point(*rotated, 0, 0, 100, 0), "rotate about the center") &&
           expect(percent && near_point(*percent, 0, 0, 100, 10), "translate percentages") &&
           expect(scale_percent && near_point(*scale_percent, 10, 10, 5, 20),
                  "scale percentages") &&
           expect(z_rotate && near_point(*z_rotate, 0, 0, 100, 0), "rotate z is the 2D rotation");
}

bool grammar() {
    using tessera::ui::style::valid_individual_transform;
    return expect(valid_individual_transform("translate", "none") &&
                      valid_individual_transform("translate", "10px") &&
                      valid_individual_transform("translate", "10px 20%") &&
                      !valid_individual_transform("translate", "1px 2px 3px") &&
                      !valid_individual_transform("translate", "10"),
                  "translate grammar") &&
           expect(valid_individual_transform("rotate", "45deg") &&
                      valid_individual_transform("rotate", "z 0.25turn") &&
                      !valid_individual_transform("rotate", "x 45deg") &&
                      !valid_individual_transform("rotate", "45"),
                  "rotate grammar (3D axes rejected)") &&
           expect(valid_individual_transform("scale", "2") &&
                      valid_individual_transform("scale", "1.5 50%") &&
                      !valid_individual_transform("scale", "1 2 3") &&
                      !valid_individual_transform("scale", "big"),
                  "scale grammar") &&
           expect(!valid_individual_transform("transform", "none"), "only the three names");
}

bool registry_rows() {
    const PropertyRegistry registry;
    const auto initial = [&](const char* name) {
        const auto* info = registry.find(name);
        return info != nullptr ? info->initial : std::string("<missing>");
    };
    bool ok = expect(initial("translate") == "none" && initial("rotate") == "none" &&
                         initial("scale") == "none",
                     "individual transform initials");
    ok = expect(initial("scroll-snap-type") == "none" && initial("scroll-snap-align") == "none" &&
                    initial("scroll-snap-stop") == "normal" &&
                    initial("scroll-margin-top") == "0" && initial("scroll-padding-left") == "auto",
                "scroll snap initials") &&
         ok;
    ok =
        expect(accepted(registry, "translate", "1px 2px") && accepted(registry, "scale", "2") &&
                   !accepted(registry, "scale", "1 2 3") && !accepted(registry, "rotate", "x 3deg"),
               "individual transform declarations") &&
        ok;
    ok = expect(accepted(registry, "scroll-snap-type", "y mandatory") &&
                    accepted(registry, "scroll-snap-type", "none") &&
                    !accepted(registry, "scroll-snap-type", "mandatory") &&
                    !accepted(registry, "scroll-snap-type", "x y") &&
                    accepted(registry, "scroll-snap-align", "start center") &&
                    !accepted(registry, "scroll-snap-align", "start center end") &&
                    accepted(registry, "scroll-snap-stop", "always") &&
                    !accepted(registry, "scroll-snap-stop", "sometimes"),
                "scroll-snap grammars") &&
         ok;
    ok = expect(accepted(registry, "scroll-margin-top", "-4px") &&
                    !accepted(registry, "scroll-padding-top", "-4px") &&
                    accepted(registry, "scroll-padding-top", "auto") &&
                    accepted(registry, "scroll-padding-top", "10%") &&
                    !accepted(registry, "scroll-margin-left", "4"),
                "scroll inset longhands") &&
         ok;
    const auto margin = registry.expand(Declaration{"scroll-margin", "1px 2px", false, 0});
    ok = expect(margin.declarations.size() == 4 &&
                    margin.declarations[0].property == "scroll-margin-top" &&
                    margin.declarations[1].value == "2px" && margin.declarations[3].value == "2px",
                "scroll-margin expands as a box shorthand") &&
         ok;
    const auto bad = registry.expand(Declaration{"scroll-padding", "1px nope", false, 0});
    return expect(bad.declarations.empty() && bad.diagnostics.size() == 1,
                  "an invalid shorthand drops the declaration") &&
           ok;
}

bool supports() {
    const PropertyRegistry registry;
    return expect(supported(registry, "(translate: 10px 5px)") &&
                      supported(registry, "(rotate: 1turn)") && supported(registry, "(scale: 2)") &&
                      !supported(registry, "(rotate: x 1turn)") &&
                      !supported(registry, "(translate: 1px 2px 3px)"),
                  "@supports follows the individual transform grammar") &&
           expect(supported(registry, "(scroll-snap-type: x proximity)") &&
                      !supported(registry, "(scroll-snap-type: diagonal)") &&
                      supported(registry, "(scroll-margin: 4px 8px)") &&
                      supported(registry, "(scroll-padding-top: auto)") &&
                      !supported(registry, "(scroll-padding: -1px)") &&
                      supported(registry, "(scroll-snap-align: center)"),
                  "@supports follows the scroll-snap grammar") &&
           expect(!supported(registry, "(perspective: 100px)") &&
                      supported(registry, "(animation-timeline: view())") &&
                      supported(registry, "(animation-timeline: scroll())") &&
                      !supported(registry, "(animation-timeline: --hero)"),
                  "3D stays unsupported; scroll()/view() timelines are supported (subset)");
}

} // namespace

int main() {
    bool ok = true;
    ok = composition() && ok;
    ok = grammar() && ok;
    ok = registry_rows() && ok;
    ok = supports() && ok;
    if (!ok) {
        tessera::testing::err() << "individual_transform_scroll_snap: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "individual_transform_scroll_snap: ok\n";
    return 0;
}
