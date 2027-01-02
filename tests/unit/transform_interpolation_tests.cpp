// SPDX-License-Identifier: MIT

#include "../../src/ui/animation/transform_interpolation.hpp"
#include "../../src/ui/animation/transform_typed.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/values/transform_parse.hpp"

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

// The typed path keeps `scale(s)` as one authored argument; both axes must still move.
bool uniform_scale_blends_both_axes() {
    using tessera::ui::style::TransformOp;
    using tessera::ui::style::TransformValue;
    TransformValue from;
    from.count = 1;
    from.ops[0].kind = TransformOp::Kind::Scale;
    from.ops[0].form = TransformOp::Form::Default;
    from.ops[0].argc = 1;
    from.ops[0].args[0] = 1.0f;
    from.ops[0].args[1] = 1.0f;
    TransformValue to = from;
    to.ops[0].args[0] = 2.0f;
    to.ops[0].args[1] = 2.0f;
    const auto blended = tessera::ui::animation::interpolate_transform_typed(from, to, 0.5);
    const auto from_none =
        tessera::ui::animation::interpolate_transform_typed(TransformValue{}, to, 0.5);
    const auto to_none =
        tessera::ui::animation::interpolate_transform_typed(to, TransformValue{}, 0.5);
    for (const auto* value : {&blended, &from_none, &to_none}) {
        if (!value->has_value() || (*value)->ops[0].args[0] != 1.5f ||
            (*value)->ops[0].args[1] != 1.5f) {
            return false;
        }
    }
    return true;
}

} // namespace

// A function's argument slots do not depend on how it was written: the y of `translateY()` and
// `scaleY()` moves, a missing second argument or function is the identity, and zero px pairs with
// %.
bool every_argument_slot_blends() {
    const auto is_half = [](const char* from, const char* to, const char* want) {
        std::string out;
        const auto a = tessera::ui::style::parse_transform_value(from);
        const auto b = tessera::ui::style::parse_transform_value(to);
        if (!a || !b) {
            return false;
        }
        const auto mixed = tessera::ui::animation::interpolate_transform_typed(*a, *b, 0.5);
        if (!mixed) {
            return false;
        }
        tessera::ui::animation::format_transform_typed_into(out, *mixed);
        if (out != want) {
            tessera::testing::err() << from << " -> " << to << ": " << out << "\n";
        }
        return out == want;
    };
    // The canonical text leaves px off.
    return is_half("translateY(0px)", "translateY(20px)", "translateY(10)") &&
           is_half("translateY(0px)", "translateY(-100%)", "translateY(-50%)") &&
           is_half("scaleY(1)", "scaleY(3)", "scaleY(2)") &&
           is_half("translate(0px)", "translate(0px, 20px)", "translate(0, 10)") &&
           is_half("translateX(0px)", "translateX(20px) translateY(20px)",
                   "translateX(10) translateY(10)");
}

bool individual_longhands_blend() {
    using tessera::ui::style::Declaration;
    tessera::ui::style::IndividualTransformValues values;
    const auto is_half = [&values](const char* property, const char* from, const char* to,
                                   const char* want) {
        Declaration sampled{property, from, false, 0};
        values = {};
        return tessera::ui::animation::blend_individual_transform(
                   sampled, Declaration{property, from, false, 0},
                   Declaration{property, to, false, 0}, 0.5, &values) &&
               sampled.value == want;
    };
    return is_half("translate", "none", "10px 20px", "5px 10px") && values.translate &&
           values.translate->y == 10.0f && !values.scale &&
           is_half("translate", "0px", "-100% 0px", "-50% 0px") &&
           is_half("scale", "1", "3 5", "2 3") && values.scale && values.scale->y == 3.0f &&
           // px against % needs the box: the nearer endpoint.
           is_half("translate", "10px", "50%", "50%") && values.translate->x_percent;
}

int main() {
    if (!expect(every_argument_slot_blends(), "every argument slot blends") ||
        !expect(individual_longhands_blend(), "individual longhands blend")) {
        return 6;
    }
    if (!expect(uniform_scale_blends_both_axes(), "uniform scale blends x and y")) {
        return 5;
    }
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
