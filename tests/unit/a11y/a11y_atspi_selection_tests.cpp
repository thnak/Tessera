// SPDX-License-Identifier: MIT
//
// AT-SPI2 Text caret/selection methods over the snapshot's selection payload (issue #1326 tail
// T3b). The snapshot carries per-node UTF-8 byte segments plus a caret; the bridge converts at the
// D-Bus boundary to code points, reports at most one selection per accessible (a multi-node
// selection is one segment per node), and queues SetCaretOffset/SetSelection as byte offsets for
// the UI thread. Deterministic: a hand-built snapshot, no bus daemon.

#include "a11y_atspi_fixture.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace {

using namespace a11y_atspi_test;
using a11y_dbus_test::expect;
using a11y_dbus_test::expect_equal;
using tessera::dbus::MessageReader;
using tessera::dbus::MessageWriter;
using tessera::ui::a11y::A11ySelectionSegment;
using tessera::ui::a11y::A11ySnapshot;
using tessera::ui::a11y::Action;
using tessera::ui::a11y::ActionRequest;
using tessera::ui::a11y::AtspiBridge;
using tessera::ui::a11y::kTextInterface;
using tessera::ui::a11y::Role;
using tessera::ui::a11y::TextSelectionRequest;

constexpr std::string_view kInvalidArgs = "org.freedesktop.DBus.Error.InvalidArgs";
constexpr std::string_view kProperties = "org.freedesktop.DBus.Properties";

// "a" (1 byte) + U+00E9 (2) + U+20AC (3) + U+1F600 (4) + "b" (1): 11 bytes, 5 code points.
constexpr std::string_view kMixed = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80"
                                    "b";

// Snapshot layout: 0 root, 1 "aé€😀b" (mixed), 2 "second", 3 "third". The selection covers node
// 1 bytes [1, 6) (é + €) and node 2 bytes [0, 3) ("sec"), with the caret at node 1 byte 6 (after
// €), so caret/selection offsets must convert code points, not bytes.
A11ySnapshot make_selection_snapshot() {
    A11ySnapshot snapshot;
    A11yNode root = make_node(Role::Generic, "Root", "", Rect{0.0f, 0.0f, 200.0f, 100.0f});
    root.id = 1;
    root.child_count = 3;
    root.children_mut()[0] = 1;
    root.children_mut()[1] = 2;
    root.children_mut()[2] = 3;

    A11yNode mixed = make_node(Role::Text, kMixed, "", Rect{0.0f, 0.0f, 60.0f, 20.0f});
    mixed.id = 2;
    A11yNode second = make_node(Role::Text, "second", "", Rect{0.0f, 20.0f, 60.0f, 20.0f});
    second.id = 3;
    A11yNode third = make_node(Role::Text, "third", "", Rect{0.0f, 40.0f, 60.0f, 20.0f});
    third.id = 4;

    snapshot.nodes = {root, mixed, second, third};
    snapshot.selection.caret_node = 2;
    snapshot.selection.caret = 6;
    snapshot.selection.segments[0] = A11ySelectionSegment{2, 1, 1, 6};
    snapshot.selection.segments[1] = A11ySelectionSegment{3, 1, 0, 3};
    snapshot.selection.count = 2;
    return snapshot;
}

bool caret_converts_code_points(AtspiBridge& bridge) {
    const Exchange on_caret =
        exchange(bridge, Call{path_of(1), std::string(kTextInterface), "GetCaretOffset", "", {}});
    if (!is_return(on_caret, "i")) {
        return false;
    }
    MessageReader caret_reader(on_caret.reply->body);
    if (!expect(caret_reader.read_int32() == 3,
                "caret byte 6 after 3 mixed-width code points is character 3")) {
        return false;
    }
    const Exchange elsewhere =
        exchange(bridge, Call{path_of(2), std::string(kTextInterface), "GetCaretOffset", "", {}});
    if (!is_return(elsewhere, "i")) {
        return false;
    }
    MessageReader elsewhere_reader(elsewhere.reply->body);
    return expect(elsewhere_reader.read_int32() == 0, "a node without the caret reports 0");
}

bool selection_count_is_per_node(AtspiBridge& bridge) {
    struct Case {
        std::uint16_t node;
        std::int32_t expected;
        const char* label;
    };
    for (const Case test_case :
         {Case{1, 1, "first selected node reports one selection"},
          Case{2, 1, "second selected node reports its own"},
          Case{0, 0, "the root selected nothing"}, Case{3, 0, "an unselected node reports none"}}) {
        const Exchange result = exchange(
            bridge,
            Call{path_of(test_case.node), std::string(kTextInterface), "GetNSelections", "", {}});
        if (!is_return(result, "i")) {
            return false;
        }
        MessageReader reader(result.reply->body);
        if (!expect(reader.read_int32() == test_case.expected, test_case.label)) {
            return false;
        }
    }
    // GetSelectionCount is the same answer under the name this bridge has served since T3a.
    const Exchange alias = exchange(
        bridge, Call{path_of(1), std::string(kTextInterface), "GetSelectionCount", "", {}});
    if (!is_return(alias, "i")) {
        return false;
    }
    MessageReader alias_reader(alias.reply->body);
    return expect(alias_reader.read_int32() == 1, "GetSelectionCount aliases GetNSelections");
}

bool selection_offsets_convert_and_errors_are_honest(AtspiBridge& bridge) {
    // Node 1 selected bytes [1, 6): characters 1..3 (é, €).
    const Exchange first =
        exchange(bridge, Call{path_of(1), std::string(kTextInterface), "GetSelection", "i",
                              [](MessageWriter& writer) { writer.write_int32(0); }});
    if (!is_return(first, "(ii)")) {
        return false;
    }
    MessageReader first_reader(first.reply->body);
    if (!expect(first_reader.read_int32() == 1, "mixed-width segment starts at character 1") ||
        !expect(first_reader.read_int32() == 3, "and ends at character 3")) {
        return false;
    }
    // Node 2 selected bytes [0, 3): characters 0..3.
    const Exchange second =
        exchange(bridge, Call{path_of(2), std::string(kTextInterface), "GetSelection", "i",
                              [](MessageWriter& writer) { writer.write_int32(0); }});
    if (!is_return(second, "(ii)")) {
        return false;
    }
    MessageReader second_reader(second.reply->body);
    if (!expect(second_reader.read_int32() == 0, "second segment starts at 0") ||
        !expect(second_reader.read_int32() == 3, "and ends at 3")) {
        return false;
    }
    // A second selection number is not a state this accessible has.
    const Exchange bad_index =
        exchange(bridge, Call{path_of(1), std::string(kTextInterface), "GetSelection", "i",
                              [](MessageWriter& writer) { writer.write_int32(1); }});
    if (!is_error(bad_index, kInvalidArgs)) {
        return false;
    }
    // Asking for a range on a node whose count said 0 is an error, not an invented pair.
    const Exchange none =
        exchange(bridge, Call{path_of(3), std::string(kTextInterface), "GetSelection", "i",
                              [](MessageWriter& writer) { writer.write_int32(0); }});
    return is_error(none, kInvalidArgs);
}

bool caret_property_matches_the_method(AtspiBridge& bridge) {
    const Exchange result = exchange(
        bridge, Call{path_of(1), std::string(kProperties), "Get", "ss", [](MessageWriter& writer) {
                         writer.write_string(std::string(kTextInterface));
                         writer.write_string("CaretOffset");
                     }});
    if (!is_return(result, "v")) {
        return false;
    }
    MessageReader reader(result.reply->body);
    const auto signature = reader.read_variant_signature();
    return expect(signature.has_value() && *signature == "i", "CaretOffset is an int32 variant") &&
           expect(reader.read_int32() == 3, "and equals GetCaretOffset");
}

bool set_caret_converts_and_queues(AtspiBridge& bridge) {
    const Exchange result =
        exchange(bridge, Call{path_of(1), std::string(kTextInterface), "SetCaretOffset", "i",
                              [](MessageWriter& writer) { writer.write_int32(2); }});
    if (!is_return(result, "b")) {
        return false;
    }
    MessageReader reader(result.reply->body);
    if (!expect(reader.read_bool(), "a valid caret move is accepted")) {
        return false;
    }
    ActionRequest batch[4]{};
    const std::size_t taken = bridge.take_actions(batch);
    if (!expect(taken == 1, "one queued caret request")) {
        return false;
    }
    return expect(batch[0].node == 1, "for the addressed index") &&
           expect(batch[0].action == Action::None, "carrying no engine action") &&
           expect(batch[0].selection == TextSelectionRequest::Caret, "as a caret move") &&
           expect(batch[0].selection_start == 3, "character 2 is byte 3 (after é)") &&
           expect(batch[0].selection_end == 3, "a caret is collapsed");
}

bool set_caret_clamps(AtspiBridge& bridge) {
    const Exchange result =
        exchange(bridge, Call{path_of(1), std::string(kTextInterface), "SetCaretOffset", "i",
                              [](MessageWriter& writer) { writer.write_int32(99); }});
    if (!is_return(result, "b")) {
        return false;
    }
    MessageReader reader(result.reply->body);
    if (!expect(reader.read_bool(), "a past-the-end caret is clamped, not refused")) {
        return false;
    }
    ActionRequest batch[4]{};
    if (!expect(bridge.take_actions(batch) == 1, "clamped caret queued")) {
        return false;
    }
    return expect(batch[0].selection_start == 11 && batch[0].selection_end == 11,
                  "clamped to the mixed text's 11 bytes");
}

bool set_selection_converts_and_refuses_a_second(AtspiBridge& bridge) {
    // Characters [2, 4) in the mixed text are bytes [3, 10): € and the emoji.
    const Exchange result = exchange(bridge, Call{path_of(1), std::string(kTextInterface),
                                                  "SetSelection", "iii", [](MessageWriter& writer) {
                                                      writer.write_int32(0);
                                                      writer.write_int32(2);
                                                      writer.write_int32(4);
                                                  }});
    if (!is_return(result, "b")) {
        return false;
    }
    MessageReader reader(result.reply->body);
    if (!expect(reader.read_bool(), "selection 0 is accepted")) {
        return false;
    }
    ActionRequest batch[4]{};
    if (!expect(bridge.take_actions(batch) == 1, "one queued range")) {
        return false;
    }
    if (!expect(batch[0].selection == TextSelectionRequest::Range, "as a range") ||
        !expect(batch[0].selection_start == 3, "start byte") ||
        !expect(batch[0].selection_end == 10, "end byte")) {
        return false;
    }
    // A second selection is not something this accessible can hold.
    const Exchange second = exchange(bridge, Call{path_of(1), std::string(kTextInterface),
                                                  "SetSelection", "iii", [](MessageWriter& writer) {
                                                      writer.write_int32(1);
                                                      writer.write_int32(0);
                                                      writer.write_int32(2);
                                                  }});
    if (!is_return(second, "b")) {
        return false;
    }
    MessageReader second_reader(second.reply->body);
    return expect(!second_reader.read_bool(), "selection number 1 is refused");
}

bool stale_segment_is_never_served() {
    // A segment naming a node the tree does not have cannot match any accessible, so no
    // accessible reports stale selection data.
    A11ySnapshot snapshot = make_selection_snapshot();
    snapshot.selection.segments[0] = A11ySelectionSegment{999, 7, 0, 4};
    snapshot.selection.segments[1] = A11ySelectionSegment{1000, 7, 0, 4};
    AtspiBridge fresh;
    fresh.publish(snapshot);
    const Exchange result =
        exchange(fresh, Call{path_of(1), std::string(kTextInterface), "GetSelectionCount", "", {}});
    if (!is_return(result, "i")) {
        return false;
    }
    MessageReader reader(result.reply->body);
    return expect(reader.read_int32() == 0, "a stale node id matches nothing");
}

} // namespace

int main() {
    bool ok = true;

    AtspiBridge bridge;
    bridge.publish(make_selection_snapshot());
    bridge.set_bus_name(":1.42");
    ok = caret_converts_code_points(bridge) && ok;
    ok = selection_count_is_per_node(bridge) && ok;
    ok = selection_offsets_convert_and_errors_are_honest(bridge) && ok;
    ok = caret_property_matches_the_method(bridge) && ok;

    {
        AtspiBridge set_bridge;
        set_bridge.publish(make_selection_snapshot());
        ok = set_caret_converts_and_queues(set_bridge) && ok;
    }
    {
        AtspiBridge set_bridge;
        set_bridge.publish(make_selection_snapshot());
        ok = set_caret_clamps(set_bridge) && ok;
    }
    {
        AtspiBridge set_bridge;
        set_bridge.publish(make_selection_snapshot());
        ok = set_selection_converts_and_refuses_a_second(set_bridge) && ok;
    }
    ok = stale_segment_is_never_served() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "a11y_atspi_selection: ok\n";
    return 0;
}
