// SPDX-License-Identifier: MIT
//
// A secure field's plaintext stays in its edit buffer: the painted text, the offsets paint and hit
// testing use, the input method's purpose and the accessibility tree see bullets, one per grapheme.

#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/text/secure_mask.hpp"
#include "text_input_runtime_fixture.hpp"

#include <string>

namespace {

using namespace tessera::test::text_input;
using ui::Event;
using ui::EventType;
namespace key = ui::key;

std::string bullets(std::size_t count) {
    std::string out;
    for (std::size_t i = 0; i < count; ++i) {
        out += ui::text::kSecureMaskGlyph;
    }
    return out;
}

void install_payload(Fixture& fixture) {
    ui::PaintData data;
    data.kind = ui::PaintKind::Text;
    fixture.input->set_paint_data(std::move(data));
}

const ui::PaintData& painted(const Fixture& fixture) {
    return *fixture.input->paint_data();
}

bool one_bullet_per_grapheme() {
    // "a", "e" + combining acute, a ZWJ family, a flag (two regional indicators).
    const std::string text = "a"
                             "e\xCC\x81"
                             "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9"
                             "\xF0\x9F\x87\xBB\xF0\x9F\x87\xB3";
    if (!expect(ui::text::mask_secure_text(text) == bullets(4), "one bullet per cluster")) {
        return false;
    }
    for (std::size_t cluster = 0; cluster <= 4; ++cluster) {
        const std::size_t offset = ui::text::unmasked_offset(text, cluster * 3);
        if (!expect(ui::text::masked_offset(text, offset) == cluster * 3, "offsets round-trip")) {
            return false;
        }
    }
    return expect(ui::text::masked_offset(text, 2) == 3, "inside a cluster snaps to its bullet") &&
           expect(ui::text::unmasked_offset(text, 12) == text.size(), "end maps to end");
}

bool painted_text_and_offsets_are_masked() {
    Fixture fixture;
    install_payload(fixture);
    fixture.controller.set_secure(true);
    (void)fixture.controller.set_text("p\xC3\xA4ss word");
    fixture.runtime.publish_decoration();
    if (!expect(painted(fixture).text == bullets(9), "the painted value is bullets") ||
        !expect(painted(fixture).decoration()->caret_byte_offset == 27, "caret after the mask")) {
        return false;
    }
    Event left = key_event(key::kArrowLeft, ui::Modifier::Shift);
    fixture.runtime.handle_event(left);
    if (!expect(painted(fixture).decoration()->selection_begin == 24 &&
                    painted(fixture).decoration()->selection_end == 27,
                "the selection covers one bullet") ||
        !expect(fixture.runtime.buffer_offset(6) == 3, "a hit on the mask is a buffer offset") ||
        !expect(fixture.runtime.painted_offset(3) == 6, "and back")) {
        return false;
    }
    // A word move goes to the line's edge: no word boundary shows.
    Event end = key_event(key::kEnd);
    fixture.runtime.handle_event(end);
    Event word = key_event(key::kArrowLeft, ui::Modifier::Control);
    fixture.runtime.handle_event(word);
    return expect(fixture.controller.buffer().caret() == 0, "word left is Home in a secure field");
}

bool preedit_is_masked() {
    Fixture fixture;
    install_payload(fixture);
    fixture.controller.set_secure(true);
    (void)fixture.controller.set_text("ab");
    Event start = payload_event(EventType::CompositionStart, "");
    fixture.runtime.handle_event(start);
    Event update = payload_event(EventType::CompositionUpdate, "xyz");
    fixture.runtime.handle_event(update);
    const auto& decoration = *painted(fixture).decoration();
    return expect(decoration.composition_active && decoration.preedit_text == bullets(3),
                  "the composition is bullets") &&
           expect(decoration.preedit_begin == 6, "and starts after the masked text") &&
           expect(painted(fixture).text == bullets(2), "over a masked value");
}

bool purpose_follows_secure() {
    Fixture fixture;
    install_payload(fixture);
    fixture.runtime.set_purpose(tessera::hal::TextInputPurpose::Email);
    (void)fixture.controller.set_text("secret");
    fixture.controller.set_secure(true);
    fixture.runtime.publish_decoration();
    if (!expect(fixture.runtime.purpose() == tessera::hal::TextInputPurpose::Password,
                "secure means Password")) {
        return false;
    }
    fixture.controller.set_secure(false);
    fixture.runtime.publish_decoration();
    return expect(fixture.runtime.purpose() == tessera::hal::TextInputPurpose::Email,
                  "revealing restores the field's own purpose") &&
           expect(painted(fixture).text == "secret", "and the text");
}

class NoStyles final : public ui::a11y::StyleProvider {
public:
    ui::style::ComputedStyle compute(const ui::Node&) override {
        return {};
    }
};

bool accessibility_reads_the_mask() {
    Fixture fixture;
    install_payload(fixture);
    fixture.input->set_element_kind("TextInput");
    fixture.controller.set_secure(true);
    (void)fixture.controller.set_text("hunter2");
    fixture.runtime.publish_decoration();
    NoStyles styles;
    ui::a11y::A11ySnapshot snapshot;
    (void)ui::a11y::build_a11y_tree(fixture.root, styles, snapshot);
    bool seen = false;
    for (std::size_t i = 0; i < snapshot.nodes.size(); ++i) {
        const ui::a11y::A11yNode& node = snapshot.nodes[i];
        const std::string value(ui::a11y::value_of(node));
        const std::string name(ui::a11y::name_of(node));
        if (!expect(value.find("hunter2") == std::string::npos &&
                        name.find("hunter2") == std::string::npos,
                    "no plaintext in the tree")) {
            return false;
        }
        seen = seen || value == bullets(7);
    }
    return expect(seen, "the field's value is the mask");
}

} // namespace

int main() {
    bool ok = one_bullet_per_grapheme();
    ok = painted_text_and_offsets_are_masked() && ok;
    ok = preedit_is_masked() && ok;
    ok = purpose_follows_secure() && ok;
    ok = accessibility_reads_the_mask() && ok;
    return ok ? 0 : 1;
}
