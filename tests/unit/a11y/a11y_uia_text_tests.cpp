// SPDX-License-Identifier: MIT
//
// UI Automation TextPattern semantics (issue #1326 tail T3a): pattern advertisement (the AT-SPI
// Text-interface rule), code-point range arithmetic (Move/Expand/Compare/endpoint moves),
// snapshot selection segments, and the queued Select caret/range requests. Everything here is
// platform neutral; the Windows COM adapter is a thin wrapper over the same functions.

#include "a11y_uia_fake_apartment.hpp"
#include "a11y_uia_test_support.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/accessibility/uia_bridge.hpp"
#include "tessera/ui/accessibility/uia_mapping.hpp"
#include "tessera/ui/accessibility/uia_provider.hpp"
#include "tessera/ui/accessibility/uia_text_range.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string_view>

namespace {

using namespace a11y_uia_test;
using tessera::ui::a11y::A11yNode;
using tessera::ui::a11y::A11ySelection;
using tessera::ui::a11y::A11ySelectionSegment;
using tessera::ui::a11y::A11ySnapshot;
using tessera::ui::a11y::Action;
using tessera::ui::a11y::has_pattern;
using tessera::ui::a11y::kUiaTextPatternId;
using tessera::ui::a11y::pattern_id;
using tessera::ui::a11y::patterns_for;
using tessera::ui::a11y::Role;
using tessera::ui::a11y::TextSelectionRequest;
using tessera::ui::a11y::uia_selection_range;
using tessera::ui::a11y::uia_text;
using tessera::ui::a11y::uia_text_length;
using tessera::ui::a11y::uia_text_range_all;
using tessera::ui::a11y::uia_text_range_compare;
using tessera::ui::a11y::uia_text_range_expand;
using tessera::ui::a11y::uia_text_range_move;
using tessera::ui::a11y::uia_text_range_move_endpoint;
using tessera::ui::a11y::uia_text_range_move_endpoint_to;
using tessera::ui::a11y::uia_text_slice;
using tessera::ui::a11y::UiaActionRequest;
using tessera::ui::a11y::UiaBridge;
using tessera::ui::a11y::UiaBridgeConfig;
using tessera::ui::a11y::UiaError;
using tessera::ui::a11y::UiaPatterns;
using tessera::ui::a11y::UiaProvider;
using tessera::ui::a11y::UiaTextEndpoint;
using tessera::ui::a11y::UiaTextRange;
using tessera::ui::a11y::UiaTextUnit;

// "a" (1 byte) + U+00E9 (2) + U+20AC (3) + U+1F600 (4) + "b" (1): 11 bytes, 5 code points.
constexpr std::string_view kMixed = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80"
                                    "b";

bool expect_uia_range(const UiaTextRange& range, std::uint16_t node, std::int32_t start,
                      std::int32_t end, const char* message) {
    if (range.node == node && range.start == start && range.end == end) {
        return true;
    }
    tessera::testing::err() << "a11y uia text: " << message << " (node=" << range.node
                            << ", range=[" << range.start << ", " << range.end << "))\n";
    return false;
}

// Root (id 10), mixed text (id 20), text field (id 30), button (id 40). The selection covers
// index 1 bytes [1, 6) (é + €) and the caret sits after € (byte 6).
A11ySnapshot make_scene() {
    A11yNode root = make_node(Role::Generic, "Root");
    root.id = 10;
    A11yNode text = make_node(Role::Text, kMixed);
    text.id = 20;
    A11yNode field = make_node(Role::TextField, "Email", "hello");
    field.id = 30;
    field.actions = Action::SetValue | Action::Focus;
    A11yNode button = make_node(Role::Button, "Save");
    button.id = 40;
    button.actions = Action::Press | Action::Focus;
    link_children(root, {1, 2, 3});
    A11ySnapshot snapshot = snapshot_of({root, text, field, button});
    snapshot.selection.caret_node = 20;
    snapshot.selection.caret = 6;
    snapshot.selection.segments[0] = A11ySelectionSegment{20, 1, 1, 6};
    snapshot.selection.count = 1;
    return snapshot;
}

bool pattern_advertisement() {
    const A11yNode text = make_node(Role::Text, "Hello");
    const A11yNode empty_text = make_node(Role::Text, "");
    const A11yNode button = make_node(Role::Button, "Save");
    const A11yNode field = make_node(Role::TextField, "Email", "hello");
    const A11yNode empty_field = make_node(Role::TextField, "Email", "");
    return expect(has_pattern(patterns_for(text), UiaPatterns::Text),
                  "a text node advertises Text") &&
           expect(!has_pattern(patterns_for(empty_text), UiaPatterns::Text),
                  "empty text advertises nothing") &&
           expect(!has_pattern(patterns_for(button), UiaPatterns::Text),
                  "a non-textual role never advertises Text") &&
           expect(has_pattern(patterns_for(field), UiaPatterns::Text),
                  "a text field's value is its text") &&
           expect(!has_pattern(patterns_for(empty_field), UiaPatterns::Text),
                  "an empty field has no Text pattern") &&
           expect(pattern_id(UiaPatterns::Text) == kUiaTextPatternId,
                  "the Text pattern id matches the SDK value") &&
           expect_equal(uia_text(field), "hello", "an editable role exposes its value") &&
           expect_equal(uia_text(text), "Hello", "every other role exposes its name");
}

bool code_point_offsets() {
    return expect(uia_text_length(kMixed) == 5, "five code points, not eleven bytes") &&
           expect_equal(uia_text_slice(kMixed, 1, 3), "\xC3\xA9\xE2\x82\xAC",
                        "a slice walks code points, never bytes") &&
           expect_equal(uia_text_slice(kMixed, -2, 99), kMixed, "slices clamp") &&
           expect(uia_text_slice(kMixed, 4, 2).empty(), "a reversed slice is empty") &&
           expect_uia_range(uia_text_range_all(1, kMixed), 1, 0, 5, "the whole-text range");
}

bool selection_segments() {
    UiaProvider provider;
    A11ySnapshot snapshot = make_scene();
    provider.set_snapshot(snapshot);
    const A11ySnapshot& current = provider.snapshot();
    UiaTextRange range{};
    const bool selected = uia_selection_range(current.selection, 1, current.nodes[1],
                                              uia_text(current.nodes[1]), range);
    if (!expect(selected, "the node's segment becomes a range") ||
        !expect_uia_range(range, 1, 1, 3, "bytes 1..6 are code points 1..3")) {
        return false;
    }
    // A segment naming a node the tree does not have matches nothing.
    A11ySelection stale;
    stale.segments[0] = A11ySelectionSegment{999, 1, 0, 4};
    stale.count = 1;
    UiaTextRange ignored{};
    if (!expect(
            !uia_selection_range(stale, 1, current.nodes[1], uia_text(current.nodes[1]), ignored),
            "a stale segment is never served")) {
        return false;
    }
    // A segment wholly past the exposed text is an empty range, not an invented one.
    A11ySelection past = current.selection;
    past.segments[0] = A11ySelectionSegment{20, 1, 11, 12};
    return expect(
               !uia_selection_range(past, 1, current.nodes[1], uia_text(current.nodes[1]), ignored),
               "an out-of-text segment is empty") &&
           expect(current.selection.caret_node == 20 && current.selection.caret == 6,
                  "the caret travels with the snapshot");
}

bool move_and_clamp() {
    constexpr std::string_view words = "one two three";
    std::int32_t moved = 0;
    UiaTextRange range =
        uia_text_range_move(kMixed, UiaTextRange{0, 0, 5}, UiaTextUnit::Character, 99, moved);
    if (!expect_uia_range(range, 0, 5, 5, "a character move clamps at the end") ||
        !expect_eq(moved, 5, "and reports the five code points traversed")) {
        return false;
    }
    range = uia_text_range_move(kMixed, UiaTextRange{0, 3, 4}, UiaTextUnit::Character, -9, moved);
    if (!expect_uia_range(range, 0, 0, 0, "a backward character move clamps at zero") ||
        !expect_eq(moved, -3, "and reports the negative movement")) {
        return false;
    }
    range = uia_text_range_move(words, UiaTextRange{0, 0, 0}, UiaTextUnit::Word, 2, moved);
    if (!expect_uia_range(range, 0, 7, 7, "two words land at the end of \"two\"") ||
        !expect_eq(moved, 2, "two word units moved")) {
        return false;
    }
    range = uia_text_range_move(words, UiaTextRange{0, 13, 13}, UiaTextUnit::Word, -1, moved);
    if (!expect_uia_range(range, 0, 8, 8, "back one word reaches \"three\"") ||
        !expect_eq(moved, -1, "one word unit moved")) {
        return false;
    }
    range = uia_text_range_move(words, UiaTextRange{0, 5, 9}, UiaTextUnit::Document, 1, moved);
    if (!expect_uia_range(range, 0, 13, 13, "document forward collapses at the end") ||
        !expect_eq(moved, 1, "one document unit")) {
        return false;
    }
    range = uia_text_range_move(words, UiaTextRange{0, 5, 9}, UiaTextUnit::Document, -1, moved);
    if (!expect_uia_range(range, 0, 0, 0, "document backward collapses at the start") ||
        !expect_eq(moved, -1, "one document unit backward")) {
        return false;
    }
    range = uia_text_range_move(words, UiaTextRange{0, 5, 9}, UiaTextUnit::Format, 3, moved);
    return expect_uia_range(range, 0, 5, 5, "an unmodelled unit only collapses") &&
           expect_eq(moved, 0, "format moves nothing");
}

bool expand_ranges() {
    UiaTextRange range =
        uia_text_range_expand(kMixed, UiaTextRange{0, 1, 1}, UiaTextUnit::Character);
    if (!expect_uia_range(range, 0, 1, 2, "a caret expands to one code point")) {
        return false;
    }
    constexpr std::string_view words = "one two three";
    // Inside "two" (indices 4..7).
    range = uia_text_range_expand(words, UiaTextRange{0, 5, 6}, UiaTextUnit::Word);
    if (!expect_uia_range(range, 0, 4, 7, "a word expands to its run")) {
        return false;
    }
    range = uia_text_range_expand(words, UiaTextRange{0, 2, 5}, UiaTextUnit::Paragraph);
    if (!expect_uia_range(range, 0, 0, 13, "paragraph is the whole text")) {
        return false;
    }
    range = uia_text_range_expand(words, UiaTextRange{0, 2, 5}, UiaTextUnit::Format);
    return expect_uia_range(range, 0, 2, 5, "format is not modelled");
}

bool compare_and_endpoints() {
    if (!expect_eq(uia_text_range_compare(kMixed, UiaTextRange{0, 1, 3}, UiaTextEndpoint::Start,
                                          UiaTextRange{0, 2, 4}, UiaTextEndpoint::Start),
                   -1, "an earlier start compares less") ||
        !expect_eq(uia_text_range_compare(kMixed, UiaTextRange{0, 1, 3}, UiaTextEndpoint::End,
                                          UiaTextRange{0, 2, 3}, UiaTextEndpoint::End),
                   0, "equal endpoints compare equal") ||
        !expect_eq(uia_text_range_compare(kMixed, UiaTextRange{0, 4, 5}, UiaTextEndpoint::Start,
                                          UiaTextRange{0, 1, 2}, UiaTextEndpoint::Start),
                   1, "a later start compares greater") ||
        !expect_eq(uia_text_range_compare(kMixed, UiaTextRange{2, 0, 1}, UiaTextEndpoint::Start,
                                          UiaTextRange{1, 0, 1}, UiaTextEndpoint::Start),
                   1, "different nodes compare by snapshot index")) {
        return false;
    }
    UiaTextRange range{0, 1, 3};
    const std::int32_t moved = uia_text_range_move_endpoint(kMixed, range, UiaTextEndpoint::End,
                                                            UiaTextUnit::Character, 1);
    if (!expect_eq(moved, 1, "the end moves one code point") ||
        !expect_uia_range(range, 0, 1, 4, "the end is now four")) {
        return false;
    }
    // Moving the start past the end collapses the range at the end.
    const std::int32_t crossed = uia_text_range_move_endpoint(kMixed, range, UiaTextEndpoint::Start,
                                                              UiaTextUnit::Character, 99);
    if (!expect_eq(crossed, 3, "the start is clamped to the end") ||
        !expect_uia_range(range, 0, 4, 4, "and the range collapses")) {
        return false;
    }
    uia_text_range_move_endpoint_to(kMixed, range, UiaTextEndpoint::Start, UiaTextRange{0, 0, 1},
                                    UiaTextEndpoint::End);
    if (!expect_uia_range(range, 0, 1, 4, "the start moves to the target's end")) {
        return false;
    }
    UiaTextRange other_node{1, 0, 1};
    uia_text_range_move_endpoint_to(kMixed, range, UiaTextEndpoint::Start, other_node,
                                    UiaTextEndpoint::End);
    return expect_uia_range(range, 0, 1, 4, "cross-node endpoint moves are refused");
}

bool queueing_selection() {
    UiaProvider provider;
    A11ySnapshot snapshot = make_scene();
    provider.set_snapshot(snapshot);

    if (!expect(provider.request_selection(1, TextSelectionRequest::Range, 1, 6).has_value(),
                "a range request queues")) {
        return false;
    }
    std::array<UiaActionRequest, 4> batch{};
    std::size_t taken = provider.take_actions(batch);
    if (!expect_eq(static_cast<std::int64_t>(taken), 1, "one request drained") ||
        !expect_eq(static_cast<std::int64_t>(batch[0].node), 1, "for the addressed node") ||
        !expect(batch[0].action == Action::None, "carrying no engine action") ||
        !expect(batch[0].selection == TextSelectionRequest::Range, "as a range") ||
        !expect_eq(static_cast<std::int64_t>(batch[0].selection_start), 1, "start byte") ||
        !expect_eq(static_cast<std::int64_t>(batch[0].selection_end), 6, "end byte")) {
        return false;
    }

    // A caret is a collapsed range, and the src side clamps to the exposed text (11 bytes).
    if (!expect(provider.request_selection(1, TextSelectionRequest::Caret, 99, 99).has_value(),
                "a caret request queues")) {
        return false;
    }
    taken = provider.take_actions(batch);
    if (!expect_eq(static_cast<std::int64_t>(taken), 1, "one caret drained") ||
        !expect(batch[0].selection == TextSelectionRequest::Caret, "as a caret") ||
        !expect_eq(static_cast<std::int64_t>(batch[0].selection_start), 11,
                   "clamped to the mixed text's 11 bytes") ||
        !expect_eq(static_cast<std::int64_t>(batch[0].selection_end), 11, "collapsed")) {
        return false;
    }

    // A reversed range normalizes, and two moves on one node coalesce: the newest wins.
    if (!expect(provider.request_selection(1, TextSelectionRequest::Range, 6, 1).has_value(),
                "a reversed range is accepted") ||
        !expect(provider.request_selection(1, TextSelectionRequest::Range, 2, 4).has_value(),
                "a second move on the node")) {
        return false;
    }
    if (!expect_eq(static_cast<std::int64_t>(provider.queued_actions()), 1, "the move coalesced") ||
        !expect_eq(static_cast<std::int64_t>(provider.coalesced_actions()), 1,
                   "one coalesced request")) {
        return false;
    }
    taken = provider.take_actions(batch);
    if (!expect_eq(static_cast<std::int64_t>(taken), 1, "one coalesced request drains") ||
        !expect_eq(static_cast<std::int64_t>(batch[0].selection_start), 2, "newest start") ||
        !expect_eq(static_cast<std::int64_t>(batch[0].selection_end), 4, "newest end")) {
        return false;
    }

    // No text pattern, no caret: a non-textual node and an unknown index are refused.
    const auto button = provider.request_selection(3, TextSelectionRequest::Range, 0, 1);
    const auto unknown = provider.request_selection(77, TextSelectionRequest::Range, 0, 1);
    const auto none = provider.request_selection(1, TextSelectionRequest::None, 0, 1);
    return expect(!button.has_value() && button.error() == UiaError::PatternNotSupported,
                  "a non-textual node rejects a selection") &&
           expect(!unknown.has_value() && unknown.error() == UiaError::UnknownNode,
                  "an unknown node is reported") &&
           expect(!none.has_value() && none.error() == UiaError::PatternNotSupported,
                  "an empty request type is refused") &&
           expect_eq(static_cast<std::int64_t>(provider.queued_actions()), 0,
                     "nothing else queued");
}

bool bridge_carries_selection() {
    auto apartment = std::make_unique<a11y_uia_test::FakeApartment>();
    UiaBridgeConfig config;
    config.idle_wait_ms = 1000;
    config.shutdown_wait_ms = 5000;
    UiaBridge bridge(config, std::move(apartment));
    if (!expect(bridge.start().has_value(), "the bridge starts") ||
        !expect(bridge.step().has_value(), "the apartment initializes")) {
        return false;
    }
    bridge.publish(make_scene());
    if (!expect(bridge.step().has_value(), "the snapshot is adopted")) {
        return false;
    }
    UiaTextRange range{};
    bool selected = false;
    const auto queried = bridge.run_on_bridge([&](UiaProvider& provider) {
        const A11yNode* node = provider.node(1);
        selected = node != nullptr && uia_selection_range(provider.snapshot().selection, 1, *node,
                                                          uia_text(*node), range);
    });
    return expect(queried.has_value(), "the bridge-thread query runs") &&
           expect(selected, "the selection survives the handoff") &&
           expect_uia_range(range, 1, 1, 3, "with code-point offsets");
}

} // namespace

int main() {
    if (!pattern_advertisement()) {
        return 1;
    }
    if (!code_point_offsets()) {
        return 2;
    }
    if (!selection_segments()) {
        return 3;
    }
    if (!move_and_clamp()) {
        return 4;
    }
    if (!expand_ranges()) {
        return 5;
    }
    if (!compare_and_endpoints()) {
        return 6;
    }
    if (!queueing_selection()) {
        return 7;
    }
    if (!bridge_carries_selection()) {
        return 8;
    }
    tessera::testing::out() << "a11y_uia_text: ok\n";
    return 0;
}
