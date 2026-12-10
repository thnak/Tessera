// SPDX-License-Identifier: MIT

#include "../../src/ui/animation/transform_interpolation.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>

namespace {

using tessera::ui::animation::interpolate_transform;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "transform_interpolation: " << message << "\n";
    }
    return condition;
}

bool is(const std::optional<std::string>& value, const char* want) {
    return value.has_value() && *value == want;
}

} // namespace

int main() {
    // A rotation turns through the circle (it used to hold the first value until the half-way
    // mark).
    if (!expect(is(interpolate_transform("rotate(0deg)", "rotate(360deg)", 0.25), "rotate(90deg)"),
                "rotate quarter") ||
        !expect(is(interpolate_transform("rotate(0deg)", "rotate(360deg)", 0.0), "rotate(0deg)"),
                "rotate start") ||
        !expect(is(interpolate_transform("rotate(0deg)", "rotate(360deg)", 1.0), "rotate(360deg)"),
                "rotate end")) {
        return 1;
    }
    // Function by function, argument by argument.
    if (!expect(is(interpolate_transform("translate(0px, 10px) scale(1)",
                                         "translate(20px, 30px) scale(2)", 0.5),
                   "translate(10px, 20px) scale(1.5)"),
                "list of functions")) {
        return 2;
    }
    // `none` pairs with the identity of the other side.
    if (!expect(is(interpolate_transform("none", "scale(3)", 0.5), "scale(2)"), "none to scale") ||
        !expect(is(interpolate_transform("translateX(10px)", "none", 0.5), "translateX(5px)"),
                "translate to none") ||
        !expect(is(interpolate_transform("none", "none", 0.5), "none"), "none to none")) {
        return 3;
    }
    // Different shapes, mismatched units and matrices stay discrete.
    if (!expect(!interpolate_transform("rotate(0deg)", "scale(2)", 0.5), "different functions") ||
        !expect(!interpolate_transform("rotate(0deg) scale(1)", "rotate(10deg)", 0.5),
                "different lengths") ||
        !expect(!interpolate_transform("translate(1px)", "translate(1em)", 0.5), "unit mismatch") ||
        !expect(!interpolate_transform("matrix(1,0,0,1,0,0)", "matrix(1,0,0,1,5,0)", 0.5),
                "matrix") ||
        !expect(!interpolate_transform("rotate(", "rotate(1deg)", 0.5), "malformed")) {
        return 4;
    }
    tessera::testing::out() << "transform_interpolation: ok\n";
    return 0;
}
