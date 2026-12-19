// SPDX-License-Identifier: MIT
//
// `calc()`, `min()`, `max()` and `clamp()` as a `filter` argument (issue #1309): typed operands,
// the four operators, nesting, and the declarations that stay invalid (mixed types, context units,
// division by zero, a negative blur or amount).

#include "tessera/foundation/value/filter_value.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/values/filter_parse.hpp"

#include <cmath>
#include <string>

namespace {

using namespace tessera::ui::style;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "filter_calc: " << message << "\n";
    }
    return condition;
}

bool first_is(const std::string& value, FilterFunction::Kind kind, float amount,
              bool sigma = false) {
    const FilterParseResult parsed = parse_filter(value);
    const bool ok =
        parsed.ok() && parsed.filter.count == 1 && parsed.filter.functions[0].kind == kind &&
        std::fabs((sigma ? parsed.filter.functions[0].sigma : parsed.filter.functions[0].amount) -
                  amount) < 1e-3f;
    return expect(ok, "should evaluate to " + std::to_string(amount) + ": " + value);
}

bool invalid(const std::string& value) {
    return expect(!parse_filter(value).ok(), "should be invalid: " + value);
}

bool valid_forms() {
    using Kind = FilterFunction::Kind;
    bool ok = true;
    ok = first_is("blur(calc(2px + 3px))", Kind::Blur, 5.0f, true) && ok;
    ok = first_is("blur(calc(2px * 3))", Kind::Blur, 6.0f, true) && ok;
    ok = first_is("blur(calc(3 * 2px))", Kind::Blur, 6.0f, true) && ok;
    ok = first_is("blur(calc(12px / 4))", Kind::Blur, 3.0f, true) && ok;
    ok = first_is("blur(calc((1px + 2px) * 2))", Kind::Blur, 6.0f, true) && ok;
    ok = first_is("blur(CALC( 10px - 4px ))", Kind::Blur, 6.0f, true) && ok;
    ok = first_is("blur(calc(1px + calc(2px + 3px)))", Kind::Blur, 6.0f, true) && ok;
    ok = first_is("blur(min(2px, 6px))", Kind::Blur, 2.0f, true) && ok;
    ok = first_is("blur(max(2px, 6px, 4px))", Kind::Blur, 6.0f, true) && ok;
    ok = first_is("blur(clamp(1px, 10px, 4px))", Kind::Blur, 4.0f, true) && ok;
    ok = first_is("blur(clamp(5px, 1px, 9px))", Kind::Blur, 5.0f, true) && ok;
    ok = first_is("brightness(calc(1 + 0.5))", Kind::Brightness, 1.5f) && ok;
    ok = first_is("saturate(calc(50% * 3))", Kind::Saturate, 1.5f) && ok;
    ok = first_is("grayscale(calc(25% + 25%))", Kind::Grayscale, 0.5f) && ok;
    ok = first_is("grayscale(calc(300% - 100%))", Kind::Grayscale, 1.0f) && ok; // clamps at 1
    ok = first_is("hue-rotate(calc(90deg + 0.25turn))", Kind::HueRotate, 180.0f) && ok;
    ok = first_is("hue-rotate(calc(1turn / 4))", Kind::HueRotate, 90.0f) && ok;
    const FilterParseResult shadow =
        parse_filter("drop-shadow(calc(1px + 1px) min(3px, 9px) calc(2px * 2) red)");
    ok = expect(shadow.ok() && shadow.filter.functions[0].offset_x == 2.0f &&
                    shadow.filter.functions[0].offset_y == 3.0f &&
                    shadow.filter.functions[0].sigma == 4.0f,
                "drop-shadow lengths may be calc()") &&
         ok;
    // A calc() that lands on the identity is dropped like the literal.
    ok = expect(parse_filter("brightness(calc(0.5 + 0.5))").filter.count == 0,
                "calc identity dropped") &&
         ok;
    return ok;
}

bool invalid_forms() {
    bool ok = true;
    for (const char* value : {"blur(calc(1px + 2))",
                              "blur(calc(1em))",
                              "blur(calc(1px + 1%))",
                              "blur(calc(50%))",
                              "blur(calc(1px / 0))",
                              "blur(calc(2px * 3px))",
                              "blur(calc(1px+2px))",
                              "blur(calc(-1px))",
                              "blur(calc(1px + ))",
                              "blur(calc(1px",
                              "blur(calc())",
                              "blur(min(1px, 2))",
                              "blur(min())",
                              "blur(clamp(1px, 2px))",
                              "brightness(calc(1 + 50%))",
                              "brightness(calc(-1))",
                              "hue-rotate(calc(1 + 2))",
                              "hue-rotate(calc(1deg + 1px))",
                              "blur(calc(var(--x)))",
                              "blur(foo(1px))",
                              "blur(calc(1px 2px))"}) {
        ok = invalid(value) && ok;
    }
    std::string deep = "1px";
    for (int i = 0; i < 40; ++i) {
        deep = "calc(" + deep + ")";
    }
    ok = invalid("blur(" + deep + ")") && ok;
    return ok;
}

} // namespace

int main() {
    const bool ok = valid_forms() && invalid_forms();
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "filter_calc: ok\n";
    return 0;
}
