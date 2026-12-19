// SPDX-License-Identifier: MIT
//
// The parse counters (ADR-085 slice 0): a top-level colour parse counts once, however deeply the
// colour function nests, and a reset returns every kind to zero. Without the counters compiled in
// (TESSERA_PARSE_COUNTERS=OFF) the reads are 0 and the test checks only that.

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/color/color.hpp"

namespace {

using tessera::ui::style::kParseCountersEnabled;
using tessera::ui::style::parse_color;
using tessera::ui::style::parse_count;
using tessera::ui::style::ParseKind;
using tessera::ui::style::reset_parse_counts;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "parse_counters: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    reset_parse_counts();
    if (!expect(parse_count(ParseKind::Color) == 0, "starts at zero")) {
        return 1;
    }
    (void)parse_color("red");
    (void)parse_color("color-mix(in srgb, #f00 50%, rgb(0 0 255))");
    const std::uint64_t expected_colors = kParseCountersEnabled ? 2 : 0;
    if (!expect(parse_count(ParseKind::Color) == expected_colors,
                "each top-level parse_color counts once, nested colours do not")) {
        return 1;
    }
    if (!expect(parse_count(ParseKind::Length) == 0 && parse_count(ParseKind::Time) == 0,
                "other kinds are untouched by a colour parse")) {
        return 1;
    }
    reset_parse_counts();
    if (!expect(parse_count(ParseKind::Color) == 0, "reset clears the counts")) {
        return 1;
    }
    return 0;
}
