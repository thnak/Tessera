// SPDX-License-Identifier: MIT
//
// AT-SPI2 Text offsets are Unicode code points, not UTF-8 bytes (slice T3a). These tests pin the
// conversion at the bridge boundary: `GetCharacterCount`, `GetText(start, end)` with code-point
// offsets, and the `(start, end)` run bounds of `GetTextAtOffset`, over a text field holding
// 1-, 2-, 3- and 4-byte sequences, a combining mark (a code point of its own, not part of the
// base character), and an empty field. Mid-code-point byte offsets only arise inside the
// converters, so the floor rule is exercised through `atspi_character_for_byte_offset` directly.
//
// The direct converter checks need `atspi_text_offsets.hpp` and the private text-layer include
// directory (see `tests/unit/a11y/CMakeLists.txt`); everything else drives the real D-Bus dispatch
// on `AtspiBridge` with no bus daemon.

#include "a11y_atspi_fixture.hpp"
#include "atspi_text_offsets.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace {

using namespace a11y_atspi_test;
using a11y_dbus_test::expect;
using a11y_dbus_test::expect_equal;
using tessera::dbus::MessageReader;
using tessera::ui::a11y::atspi_byte_offset_for_character;
using tessera::ui::a11y::atspi_character_count;
using tessera::ui::a11y::atspi_character_for_byte_offset;
using tessera::ui::a11y::kTextInterface;

// "a" (1 byte) + U+00E9 e-acute (2 bytes) + U+20AC euro sign (3 bytes) + U+1F600 grinning face
// (4 bytes) + "b" (1 byte): 9 bytes, 5 code points. Written as escapes so the fixture does not
// depend on the source file's encoding surviving an editor round-trip.
constexpr std::string_view kMixed = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80"
                                    "b";
// U+0065 U+0301: "e" + combining acute. Two code points inside one grapheme cluster; AT-SPI2
// counts both, so the count is 2 where a grapheme count would say 1.
constexpr std::string_view kCombining = "e\xCC\x81";
constexpr std::string_view kEmpty;

// Snapshot layout: 0 root, 1 text field "Mixed" (kMixed), 2 text field "Combining" (kCombining),
// 3 text field "Empty" (""). The empty field's node still answers Text calls: dispatch does not
// gate on the interface list, it gates on the method name.
A11ySnapshot make_mixed_snapshot() {
    A11ySnapshot snapshot;
    A11yNode root = make_node(Role::Generic, "Root", "", Rect{0.0f, 0.0f, 200.0f, 100.0f});
    root.id = 1;
    root.child_count = 3;
    root.children_mut()[0] = 1;
    root.children_mut()[1] = 2;
    root.children_mut()[2] = 3;

    A11yNode mixed = make_node(Role::TextField, "Mixed", kMixed, Rect{0.0f, 0.0f, 60.0f, 20.0f});
    mixed.id = 2;
    mixed.states = State::Focusable | State::Focused;

    A11yNode combining =
        make_node(Role::TextField, "Combining", kCombining, Rect{0.0f, 20.0f, 60.0f, 20.0f});
    combining.id = 3;

    A11yNode empty = make_node(Role::TextField, "Empty", kEmpty, Rect{0.0f, 40.0f, 60.0f, 20.0f});
    empty.id = 4;

    snapshot.nodes = {root, mixed, combining, empty};
    return snapshot;
}

bool character_count_is_codepoints(AtspiBridge& bridge) {
    struct Case {
        std::uint16_t node;
        std::int32_t expected;
        const char* label;
    };
    for (const Case test_case : {Case{1, 5, "mixed widths count as 5 code points, not 9 bytes"},
                                 Case{2, 2, "combining mark counts as its own code point"},
                                 Case{3, 0, "empty text counts zero"}}) {
        const Exchange result = exchange(
            bridge,
            Call{
                path_of(test_case.node), std::string(kTextInterface), "GetCharacterCount", "", {}});
        if (!is_return(result, "i")) {
            return false;
        }
        MessageReader reader(result.reply->body);
        if (!expect(reader.read_int32() == test_case.expected, test_case.label)) {
            return false;
        }
    }
    return true;
}

bool get_text_slices_by_codepoint(AtspiBridge& bridge) {
    struct Case {
        std::int32_t start;
        std::int32_t end;
        std::string_view expected;
        const char* label;
    };
    // Code-point offsets into kMixed: 0='a', 1=U+00E9, 2=U+20AC, 3=U+1F600, 4='b'.
    for (const Case test_case :
         {Case{0, 5, kMixed, "whole range by code points"},
          Case{1, 2, "\xC3\xA9", "2-byte code point alone"},
          Case{2, 3, "\xE2\x82\xAC", "3-byte code point alone"},
          Case{3, 4, "\xF0\x9F\x98\x80", "4-byte code point alone"},
          Case{1, 4, "\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80", "multibyte run stays whole"},
          Case{4, 5, "b", "trailing ASCII"}, Case{2, 2, "", "empty range at a boundary"},
          Case{3, 1, "", "reversed range stays empty"},
          Case{-3, 99, kMixed, "out-of-range offsets clamp to the text"}}) {
        const Exchange result = exchange(
            bridge, Call{path_of(1), std::string(kTextInterface), "GetText", "ii",
                         [start = test_case.start, end = test_case.end](MessageWriter& writer) {
                             writer.write_int32(start);
                             writer.write_int32(end);
                         }});
        if (!is_return(result, "s")) {
            return false;
        }
        MessageReader reader(result.reply->body);
        if (!expect_equal(reader.read_string(), test_case.expected, test_case.label)) {
            return false;
        }
    }
    // The combining sequence slices between base and mark: code points, not clusters.
    const Exchange combining = exchange(bridge, Call{path_of(2), std::string(kTextInterface),
                                                     "GetText", "ii", [](MessageWriter& writer) {
                                                         writer.write_int32(0);
                                                         writer.write_int32(1);
                                                     }});
    if (!is_return(combining, "s")) {
        return false;
    }
    MessageReader combining_reader(combining.reply->body);
    return expect_equal(combining_reader.read_string(), "e",
                        "combining mark is a separate code point, not part of the base");
}

bool get_text_at_offset_run_bounds_are_codepoints(AtspiBridge& bridge) {
    const Exchange result =
        exchange(bridge, Call{path_of(1), std::string(kTextInterface), "GetTextAtOffset", "iu",
                              [](MessageWriter& writer) {
                                  writer.write_int32(1);
                                  writer.write_uint32(0);
                              }});
    if (!is_return(result, "(sii)")) {
        return false;
    }
    MessageReader reader(result.reply->body);
    (void)reader.begin_struct();
    const std::string_view text = reader.read_string();
    const std::int32_t start = reader.read_int32();
    const std::int32_t end = reader.read_int32();
    reader.end_struct();
    return expect_equal(text, kMixed, "run text is the whole field") &&
           expect(start == 0, "run starts at code point 0") &&
           expect(end == 5, "run ends at code point 5 (11 bytes would be the byte count)");
}

bool empty_text_answers_zero_and_empty(AtspiBridge& bridge) {
    const Exchange count = exchange(
        bridge, Call{path_of(3), std::string(kTextInterface), "GetCharacterCount", "", {}});
    if (!is_return(count, "i")) {
        return false;
    }
    MessageReader count_reader(count.reply->body);
    if (!expect(count_reader.read_int32() == 0, "empty character count")) {
        return false;
    }
    const Exchange slice = exchange(bridge, Call{path_of(3), std::string(kTextInterface), "GetText",
                                                 "ii", [](MessageWriter& writer) {
                                                     writer.write_int32(0);
                                                     writer.write_int32(5);
                                                 }});
    if (!is_return(slice, "s")) {
        return false;
    }
    MessageReader slice_reader(slice.reply->body);
    return expect_equal(slice_reader.read_string(), "", "empty text slices to empty");
}

bool caret_and_selection_stubs_stay_honest(AtspiBridge& bridge) {
    // Slice T3b territory: no caret/selection payload in the snapshot yet, so the bridge must
    // keep refusing rather than claiming a position. These assertions pin that contract until the
    // payload (and the code-point conversion behind it) lands.
    {
        const Exchange result = exchange(
            bridge, Call{path_of(1), std::string(kTextInterface), "GetCaretOffset", "", {}});
        if (!is_return(result, "i")) {
            return false;
        }
        MessageReader reader(result.reply->body);
        if (!expect(reader.read_int32() == 0, "caret stub reports 0 until T3b")) {
            return false;
        }
    }
    {
        const Exchange result =
            exchange(bridge, Call{path_of(1), std::string(kTextInterface), "SetCaretOffset", "i",
                                  [](MessageWriter& writer) { writer.write_int32(3); }});
        if (!is_return(result, "b")) {
            return false;
        }
        MessageReader reader(result.reply->body);
        if (!expect(!reader.read_bool(), "caret set is refused until T3b")) {
            return false;
        }
    }
    {
        const Exchange result = exchange(
            bridge, Call{path_of(1), std::string(kTextInterface), "GetSelectionCount", "", {}});
        if (!is_return(result, "i")) {
            return false;
        }
        MessageReader reader(result.reply->body);
        if (!expect(reader.read_int32() == 0, "selection count stub reports 0 until T3b")) {
            return false;
        }
    }
    const Exchange result =
        exchange(bridge, Call{path_of(1), std::string(kTextInterface), "GetSelection", "", {}});
    if (!is_return(result, "a(ii)")) {
        return false;
    }
    MessageReader reader(result.reply->body);
    return expect(reader.read_array_header('(').has_value(), "selection array") &&
           expect(reader.array_done(), "selection stub is empty until T3b") &&
           expect(reader.finish_array().has_value(), "selection array ends");
}

bool converter_boundaries_and_mid_codepoint_floor() {
    // Character -> byte: every boundary of kMixed lands on a code-point start.
    struct Forward {
        std::int32_t character;
        std::size_t expected;
    };
    for (const Forward test_case :
         {Forward{0, 0}, Forward{1, 1}, Forward{2, 3}, Forward{3, 6}, Forward{4, 10},
          Forward{5, 11}, Forward{-1, 0}, Forward{99, 11}}) {
        if (!expect(atspi_byte_offset_for_character(kMixed, test_case.character) ==
                        test_case.expected,
                    "character offset converts to its byte boundary (clamped)")) {
            return false;
        }
    }
    // Byte -> character: a byte offset inside a code point floors to the character index of the
    // code point containing it (only whole code points before it count).
    struct Backward {
        std::size_t byte;
        std::int32_t expected;
    };
    for (const Backward test_case :
         {Backward{0, 0}, Backward{1, 1}, Backward{2, 1}, Backward{3, 2}, Backward{4, 2},
          Backward{5, 2}, Backward{6, 3}, Backward{7, 3}, Backward{8, 3}, Backward{9, 3},
          Backward{10, 4}, Backward{11, 5}, Backward{99, 5}}) {
        if (!expect(atspi_character_for_byte_offset(kMixed, test_case.byte) == test_case.expected,
                    "byte offset floors to the containing code point")) {
            return false;
        }
    }
    // Round trip: byte -> character -> byte lands on the containing code point's start.
    for (std::size_t byte = 0; byte <= kMixed.size(); ++byte) {
        const std::int32_t character = atspi_character_for_byte_offset(kMixed, byte);
        const std::size_t back = atspi_byte_offset_for_character(kMixed, character);
        if (!expect(back <= byte, "round trip never passes the byte offset")) {
            return false;
        }
    }
    if (!expect(atspi_character_count(kEmpty) == 0, "empty count") ||
        !expect(atspi_byte_offset_for_character(kEmpty, 3) == 0, "empty has only offset 0") ||
        !expect(atspi_character_for_byte_offset(kEmpty, 3) == 0, "empty byte offset is 0")) {
        return false;
    }
    // Combining mark: code points are counted individually in both directions.
    return expect(atspi_character_count(kCombining) == 2, "combining sequence is 2 code points") &&
           expect(atspi_byte_offset_for_character(kCombining, 1) == 1,
                  "second code point starts after the base") &&
           expect(atspi_character_for_byte_offset(kCombining, 2) == 1,
                  "byte inside the combining mark floors to the mark's index");
}

} // namespace

int main() {
    tessera::ui::a11y::BridgeConfig config;
    config.bus_address = "unix:path=/tmp/a11y";
    AtspiBridge bridge{config};
    bridge.publish(make_mixed_snapshot());
    bridge.set_bus_name(":1.42");

    if (!character_count_is_codepoints(bridge)) {
        return 1;
    }
    if (!get_text_slices_by_codepoint(bridge)) {
        return 2;
    }
    if (!get_text_at_offset_run_bounds_are_codepoints(bridge)) {
        return 3;
    }
    if (!empty_text_answers_zero_and_empty(bridge)) {
        return 4;
    }
    if (!caret_and_selection_stubs_stay_honest(bridge)) {
        return 5;
    }
    if (!converter_boundaries_and_mid_codepoint_floor()) {
        return 6;
    }
    std::cout << "a11y_atspi_text_offsets: ok\n";
    return 0;
}
