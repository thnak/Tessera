// SPDX-License-Identifier: MIT
//
// The foundation value layer on its own: this executable links only tessera_value (no style area,
// no scene), so it proves the layer is self-contained. It covers the colour text and blend that
// readers use, the interned keyword table, and the boundary readers that stay empty until a parser
// installs itself.

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/gradient.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <optional>
#include <string_view>

namespace {

using namespace tessera::ui::style;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "value_codec: " << message << "\n";
    }
    return condition;
}

bool test_readers_are_empty_without_a_parser() {
    bool ok = expect(!color_from_text("red").ok, "no colour parser installed: not ok");
    ok = expect(!aggregate_value_from_text(AggregateKind::Filter, "blur(2px)").has_value(),
                "no aggregate parser installed: nullopt") &&
         ok;
    ok = expect(clip_path_value_from_text("inset(1px)").invalid,
                "no clip-path parser installed: invalid") &&
         ok;
    return ok;
}

bool test_installed_parser_is_read() {
    install_color_text_parser([](std::string_view text) {
        ColorParseResult result;
        result.ok = text == "stub";
        result.color = ColorRgba{1.0f, 0.0f, 0.0f, 1.0f};
        return result;
    });
    bool ok = expect(color_from_text("stub").ok, "the installed colour parser answers");
    ok = expect(!color_from_text("other").ok, "and refuses what it refuses") && ok;
    install_color_text_parser(nullptr);
    return expect(!color_from_text("stub").ok, "uninstalling restores the empty reader") && ok;
}

bool test_keyword_table_interns_case_insensitively() {
    KeywordTable table;
    const std::uint32_t first = table.intern("Auto");
    bool ok = expect(table.intern("auto") == first, "one entry for two spellings");
    ok = expect(table.text(first) == "auto", "stored lower case") && ok;
    return expect(table.text(99).empty(), "an index outside the table reads empty") && ok;
}

bool test_colour_text_and_blend() {
    bool ok = expect(format_color(ColorRgba{1.0f, 0.0f, 0.0f, 1.0f}) == "rgb(255, 0, 0)",
                     "an opaque colour prints as rgb()");
    ok = expect(format_color(ColorRgba{0.0f, 0.0f, 0.0f, 0.5f}) == "rgba(0, 0, 0, 0.5)",
                "a translucent colour prints with its alpha") &&
         ok;
    const ColorRgba mid = interpolate_color(ColorRgba{0.0f, 0.0f, 0.0f, 1.0f},
                                            ColorRgba{1.0f, 1.0f, 1.0f, 1.0f}, 0.5f);
    return expect(mid.r > 0.49f && mid.r < 0.51f && mid.a == 1.0f, "the midpoint blends") && ok;
}

bool test_stop_fix_up() {
    std::array<std::optional<float>, kMaxGradientStops> positions{};
    detail::fix_up_stop_offsets(positions, 3);
    return expect(positions[0] == 0.0f && positions[2] == 1.0f && positions[1].has_value() &&
                      *positions[1] > 0.49f && *positions[1] < 0.51f,
                  "missing first and last stops are 0 and 1, the middle one is spread");
}

} // namespace

int main() {
    bool ok = test_readers_are_empty_without_a_parser();
    ok = test_installed_parser_is_read() && ok;
    ok = test_keyword_table_interns_case_insensitively() && ok;
    ok = test_colour_text_and_blend() && ok;
    ok = test_stop_fix_up() && ok;
    return ok ? 0 : 1;
}
