// SPDX-License-Identifier: MIT

#include "win32_text_store_model.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

using tessera::hal::win32::AcpRange;
using tessera::hal::win32::StoreChange;
using tessera::hal::win32::StoreEvent;
using tessera::hal::win32::TextStoreModel;
using Kind = StoreEvent::Kind;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "win32_text_store_model: " << message << "\n";
    }
    return condition;
}

bool surrounding_maps_bytes_to_units() {
    TextStoreModel model;
    // "a" + U+1F600 (surrogate pair) + "é": byte offsets 0,1,5,7; unit offsets 0,1,3,4.
    const std::string text = "a\xF0\x9F\x98\x80\xC3\xA9";
    const StoreChange change = model.set_surrounding(text, 5, 1);
    return expect(change == StoreChange::Text, "first publish is a text change") &&
           expect(model.length() == 4, "document length is UTF-16 units") &&
           expect(model.selection() == AcpRange{1, 3}, "selection is ordered, in units") &&
           expect(model.set_surrounding(text, 5, 1) == StoreChange::None, "same publish: none") &&
           expect(model.set_surrounding(text, 7, 7) == StoreChange::Selection,
                  "moved caret is a selection change") &&
           expect(model.set_surrounding("a\xF0\x9F\x98\x80", 3, 3) == StoreChange::Text &&
                      model.selection() == AcpRange{1, 1},
                  "a cursor inside a sequence snaps to its start");
}

bool plain_insert_commits() {
    TextStoreModel model;
    model.set_surrounding("ab", 2, 2);
    model.insert_at_selection(u"c");
    const auto events = model.take_events();
    return expect(events.size() == 1 && events[0].kind == Kind::Commit && events[0].text == u"c",
                  "text inserted outside a composition is one commit") &&
           expect(model.selection() == AcpRange{3, 3}, "caret follows the insertion") &&
           expect(model.take_events().empty(), "events are drained");
}

bool composition_flow() {
    TextStoreModel model;
    model.set_surrounding("ab", 1, 1);
    // An IME opens a composition: insert at the selection, then StartComposition over it.
    const AcpRange inserted = model.insert_at_selection(u"x");
    model.composition_started(inserted);
    auto events = model.take_events();
    if (!expect(events.size() == 2 && events[0].kind == Kind::CompositionStart &&
                    events[1].kind == Kind::CompositionUpdate && events[1].text == u"x" &&
                    events[1].cursor == 1,
                "the first preedit is not committed; start then update") ||
        !expect(model.text({0, model.length()}) == u"axb",
                "the preedit sits inline in the store")) {
        return false;
    }
    // Telex rewrites the preedit: SetText over the composition range.
    model.replace(model.composition(), u"\u00E2");
    events = model.take_events();
    if (!expect(events.size() == 1 && events[0].kind == Kind::CompositionUpdate &&
                    events[0].text == u"\u00E2",
                "one update per edit batch")) {
        return false;
    }
    // Space commits: the range text becomes the result, then the composition ends.
    model.composition_ended();
    events = model.take_events();
    return expect(events.size() == 2 && events[0].kind == Kind::Commit &&
                      events[0].text == u"\u00E2" && events[1].kind == Kind::CompositionEnd,
                  "end commits the range text then ends") &&
           expect(!model.composing(), "composition closed") &&
           expect(model.text({0, model.length()}) == u"a\u00E2b", "committed text stays");
}

bool cancel_emits_only_end() {
    TextStoreModel model;
    model.set_surrounding("", 0, 0);
    model.composition_started(model.insert_at_selection(u"x"));
    (void)model.take_events();
    model.replace(model.composition(), u"");
    model.composition_ended();
    const auto events = model.take_events();
    return expect(events.size() == 1 && events[0].kind == Kind::CompositionEnd,
                  "a composition emptied before it ends commits nothing");
}

bool surrounding_ignored_while_composing() {
    TextStoreModel model;
    model.set_surrounding("ab", 1, 1);
    model.composition_started(model.insert_at_selection(u"x"));
    return expect(model.set_surrounding("ab", 1, 1) == StoreChange::None &&
                      model.text({0, model.length()}) == u"axb",
                  "a publish mid-composition does not drop the preedit");
}

bool replace_shifts_following_positions() {
    TextStoreModel model;
    model.set_surrounding("abcdef", 4, 4);
    const AcpRange range = model.replace({1, 3}, u"XYZ");
    return expect(range == AcpRange{1, 4}, "replacement range covers the new text") &&
           expect(model.selection() == AcpRange{5, 5}, "caret after the range shifts by +1") &&
           expect(model.text({0, model.length()}) == u"aXYZdef", "document updated") &&
           expect(model.clamp({-3, 99}) == AcpRange{0, 7}, "clamp bounds a range");
}

} // namespace

int main() {
    return surrounding_maps_bytes_to_units() && plain_insert_commits() && composition_flow() &&
                   cancel_emits_only_end() && surrounding_ignored_while_composing() &&
                   replace_shifts_following_positions()
               ? 0
               : 1;
}
