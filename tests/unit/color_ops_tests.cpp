// SPDX-License-Identifier: MIT

// `hexToHsv` and `hsvToHex` (ir-v1-expr.md section 4.2): the shared conversions, and the
// evaluator's two calls over them.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/color_ops.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;
using tessera::ui::hex_to_hsv;
using tessera::ui::hsv_to_hex;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "color_ops: " << message << "\n";
        ++failures;
    }
}

bool near(double a, double b) {
    return std::fabs(a - b) < 0.01;
}

std::string round_trip(const std::string& text) {
    return hsv_to_hex(hex_to_hsv(text, 0), hex_to_hsv(text, 1), hex_to_hsv(text, 2),
                      hex_to_hsv(text, 3));
}

void test_parse() {
    expect(near(hex_to_hsv("#ff0000", 0), 0.0), "red hue");
    expect(near(hex_to_hsv("#00ff00", 0), 120.0), "green hue");
    expect(near(hex_to_hsv("#0000ff", 0), 240.0), "blue hue");
    expect(near(hex_to_hsv("#ff00ff", 0), 300.0), "a hue past red wraps to a positive angle");
    expect(near(hex_to_hsv("#808080", 1), 0.0), "a grey has no saturation");
    expect(near(hex_to_hsv("#000000", 2), 0.0), "black has no value");
    expect(near(hex_to_hsv("#ffffff80", 3), 128.0 * 100.0 / 255.0), "alpha is a percentage");
    expect(near(hex_to_hsv("  F0A ", 0), hex_to_hsv("#ff00aa", 0)),
           "shorthand, no #, case and space");
    for (const char* bad : {"", "#", "#12", "#12345", "#1234567", "red", "#gg0000", "##000000"}) {
        expect(near(hex_to_hsv(bad, 0), -1.0), std::string("not a colour: ") + bad);
    }
    expect(near(hex_to_hsv("#fff", 4), -1.0) && near(hex_to_hsv("#fff", -1), -1.0),
           "an unknown channel");
}

void test_format() {
    expect(hsv_to_hex(0.0, 100.0, 100.0, 100.0) == "#ff0000", "red");
    expect(hsv_to_hex(360.0, 100.0, 100.0, 100.0) == "#ff0000", "the hue wraps");
    expect(hsv_to_hex(-120.0, 100.0, 100.0, 100.0) == "#0000ff", "a negative hue wraps");
    expect(hsv_to_hex(120.0, 500.0, -5.0, 100.0) == "#000000", "the percentages clamp");
    expect(hsv_to_hex(std::nan(""), 0.0, 100.0, std::nan("")) == "#ffffff00", "NaN reads as 0");
    expect(hsv_to_hex(0.0, 0.0, 100.0, 50.0) == "#ffffff80", "alpha below 255 is written");
    expect(hsv_to_hex(0.0, 0.0, 100.0, 99.9) == "#ffffff", "an opaque alpha byte is left out");
}

// Every third step of each channel, so a colour survives the trip through HSV.
void test_round_trip() {
    constexpr const char* kDigits = "0123456789abcdef";
    int broken = 0;
    for (int r = 0; r < 256; r += 3) {
        for (int g = 0; g < 256; g += 3) {
            for (int b = 0; b < 256; b += 3) {
                std::string text = "#";
                for (const int byte : {r, g, b}) {
                    text += kDigits[byte >> 4];
                    text += kDigits[byte & 15];
                }
                broken += round_trip(text) == text ? 0 : 1;
            }
        }
    }
    expect(broken == 0, "colours changed by the round trip: " + std::to_string(broken));
    expect(round_trip("#3366cc40") == "#3366cc40", "alpha survives the round trip");
}

void test_evaluator() {
    eval::Evaluator ev;
    std::vector<ir::ExprPtr> parse;
    parse.push_back(ir::make_literal(std::string("#00ff00")));
    parse.push_back(ir::make_literal(std::int64_t{0}));
    const auto hue = ev.evaluate(*ir::make_call("hexToHsv", std::move(parse)), {});
    expect(hue && hue->is_number() && near(hue->number(), 120.0), "the evaluator parses");
    std::vector<ir::ExprPtr> format;
    for (const std::int64_t part : {240, 100, 100, 100}) {
        format.push_back(ir::make_literal(part));
    }
    const auto text = ev.evaluate(*ir::make_call("hsvToHex", std::move(format)), {});
    expect(text && text->as_string() != nullptr && *text->as_string() == "#0000ff",
           "the evaluator formats");
    std::vector<ir::ExprPtr> short_call;
    short_call.push_back(ir::make_literal(std::int64_t{1}));
    expect(!ev.evaluate(*ir::make_call("hsvToHex", std::move(short_call)), {}),
           "a wrong argument count is an error");
}

} // namespace

int main() {
    test_parse();
    test_format();
    test_round_trip();
    test_evaluator();
    return failures == 0 ? 0 : 1;
}
