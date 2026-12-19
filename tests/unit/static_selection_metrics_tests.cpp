// SPDX-License-Identifier: MIT
//
// Slice T4: a lent paint metrics source reaches the static-selection bridge. The window driver
// lends its text stack's `FontPaintTextMetrics` (the source paint lays text out with) through
// the host's `selection_metrics` slot, so caret geometry follows the painted face instead of
// the deterministic stub. This suite proves the lend with a deterministic wide-advance source:
// the same press point lands on different byte offsets with the stub, with the wide source,
// after clearing the lend (stub again), and after a same-slot replacement (the device-loss
// re-lend shape). A second fixture drives the real `AppHost::set_selection_metrics` seam with
// the same source. No wall clock (scripted timestamps), no system fonts (the lent source is
// arithmetic over the stub), no randomness.

#include "static_selection_bridge.hpp"
#include "tessera/app/host.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/text/font_feature_values.hpp"
#include "tessera/ui/text/font_features.hpp"
#include "tessera/ui/text/font_metrics.hpp"
#include "tessera/ui/text/text_layout.hpp"

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace {

using tessera::ui::ElementKind;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Modifier;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::PointerButton;
using tessera::ui::StaticSelectionBridge;
using tessera::ui::paint::PaintTextMetricsSource;
using tessera::ui::paint::StubPaintTextMetrics;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;
using tessera::ui::text::FontMetrics;
using tessera::ui::text::TextConstraints;
using tessera::ui::text::TextLayout;
using tessera::ui::text::TextStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "static_selection_metrics: " << message << "\n";
    }
    return condition;
}

// A per-node computed-style stub, the same shape the slice-2 tests use.
class StubStyles final : public StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }
    void set_feature_values(tessera::ui::style::FontFeatureValuesTable table) {
        feature_values_ = std::move(table);
    }
    const tessera::ui::style::FontFeatureValuesTable* font_feature_values() const override {
        return feature_values_.empty() ? nullptr : &feature_values_;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
    tessera::ui::style::FontFeatureValuesTable feature_values_;
};

ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
}

PaintData text_payload(std::string_view text) {
    PaintData data;
    data.kind = PaintKind::Text;
    data.text.assign(text);
    return data;
}

// The lent source: every code point advances a fixed wide amount, so a hit lands on a
// different byte than the stub's 0.5 em advance for the same point. Line boxes come from the
// stub layout (one nowrap line for the fixture text), so only the advance differs - exactly
// the property the bridge must honour. The id is distinct from the stub's 0, like the real
// face's `kPaintMetricsId`.
class WideMetrics final : public PaintTextMetricsSource {
public:
    static constexpr float kAdvance = 32.0f;

    [[nodiscard]] std::uint32_t id() const override {
        return 77;
    }
    [[nodiscard]] FontMetrics metrics(const TextStyle& style) const override {
        return tessera::ui::text::StubFontMetricsProvider{}.metrics(style);
    }
    [[nodiscard]] float advance(std::string_view text, const TextStyle&) const override {
        float width = 0.0f;
        for (const char byte : text) {
            if ((static_cast<unsigned char>(byte) & 0xC0U) != 0x80U) {
                width += kAdvance;
            }
        }
        return width;
    }
    [[nodiscard]] TextLayout layout(std::string_view text, const TextStyle& style,
                                    const TextConstraints& constraints) const override {
        return StubPaintTextMetrics{}.layout(text, style, constraints);
    }
};

bool has_feature(tessera::ui::text::FontFeaturesId id, const char (&tag)[5]) {
    using namespace tessera::ui::text;
    const FontFeatures features = resolve_font_features(id);
    const std::uint32_t wanted = font_feature_tag(tag[0], tag[1], tag[2], tag[3]);
    for (std::size_t i = 0; i < features.count; ++i) {
        if (features.items[i].tag == wanted && features.items[i].value != 0) {
            return true;
        }
    }
    return false;
}

float alias_advance(std::string_view text, const TextStyle& style, const void*) {
    // 4 px per byte when `salt` resolved through the table, 8 px otherwise.
    return static_cast<float>(text.size()) * (has_feature(style.features, "salt") ? 4.0f : 8.0f);
}

// Feature-dependent metrics source: its advances change when the style's named alternate
// resolves against the sheet's `@font-feature-values` table.
class AliasMetrics final : public PaintTextMetricsSource {
public:
    [[nodiscard]] std::uint32_t id() const override {
        return 78;
    }
    [[nodiscard]] FontMetrics metrics(const TextStyle& style) const override {
        return tessera::ui::text::StubFontMetricsProvider{}.metrics(style);
    }
    [[nodiscard]] float advance(std::string_view text, const TextStyle& style) const override {
        return alias_advance(text, style, nullptr);
    }
    [[nodiscard]] TextLayout layout(std::string_view text, const TextStyle& style,
                                    const TextConstraints& constraints) const override {
        return tessera::ui::text::layout_text_measured(text, style, metrics(style), constraints,
                                                       &alias_advance, nullptr);
    }
};

// Bridge-level fixture: the bridge reads styles and metrics through stable slots, so a test
// can lend, clear and replace the metrics source without rebuilding the bridge - the window
// driver's device-generation dance in miniature.
struct Fixture {
    Node root{1};
    Node* label = nullptr; // id 2: "abcde" in a 300x24 box at the origin

    StubStyles styles;
    StyleProvider* styles_slot = &styles;
    const PaintTextMetricsSource* metrics_slot = nullptr;
    tessera::hal::MemoryClipboard clipboard;
    WideMetrics wide;
    AliasMetrics alias;
    StaticSelectionBridge bridge{};
    InputRouter router;

    Fixture() {
        root.set_bounds({0, 0, 400, 200});
        auto owner = std::make_unique<Node>(2);
        label = owner.get();
        label->set_element_kind(ElementKind::Text);
        label->set_bounds({0, 0, 300, 24});
        label->set_paint_data(text_payload("abcde"));
        root.add_child(std::move(owner));
        styles.set(2, styled({{"font-size", "16px"}}));
        bridge = tessera::ui::make_static_selection_bridge(&styles_slot, &metrics_slot, &clipboard);
        router.set_static_selection_bridge(bridge);
    }
    ~Fixture() {
        router.set_static_selection_bridge({});
        tessera::ui::destroy_static_selection_bridge(bridge);
    }

    // One scripted press at (x, 12); returns the settled caret byte offset from the published
    // decoration (a collapsed selection still publishes its caret).
    std::size_t press_caret(float x, double t) {
        InputEvent event;
        event.type = InputEventType::PointerDown;
        event.x = x;
        event.y = 12.0f;
        event.pointer_id = 1;
        event.button = PointerButton::Left;
        event.is_primary = true;
        event.timestamp_s = t;
        (void)router.dispatch(root, event);
        InputEvent release = event;
        release.type = InputEventType::PointerUp;
        release.timestamp_s = t + 0.01;
        (void)router.dispatch(root, release);
        // A collapsed caret publishes no decoration (publish() gates on a readable range), so
        // the settled router range is the caret read-back - the slice-2 fixtures' fallback.
        const auto& settled = router.static_selection();
        return settled.node == label->id() ? settled.begin : static_cast<std::size_t>(-1);
    }
};

// The stub at 16px advances 8px per code point, so x=20 is past offsets 0..2 (boundaries near
// 4, 12, 20) and lands at 2 or 3; the wide source advances 32px, so the same point is inside
// the first glyph and lands at 0 or 1. The assertions pin the ORDER (wide < stub), not a
// tie-break-sensitive exact byte, and both sides are measured live rather than assumed.
bool test_lent_metrics_change_caret_offsets() {
    Fixture fixture;
    constexpr float kPoint = 20.0f;
    const std::size_t stub_caret = fixture.press_caret(kPoint, 1.0);
    bool ok = expect(stub_caret >= 2 && stub_caret <= 3,
                     "the stub reads x=20 as byte 2..3 at 16px (0.5 em advance)");

    fixture.metrics_slot = &fixture.wide;
    const std::size_t wide_caret = fixture.press_caret(kPoint, 3.0);
    ok = expect(wide_caret <= 1, "the lent wide source reads x=20 as byte 0..1 (32px advance)") &&
         ok;
    ok = expect(wide_caret < stub_caret,
                "the same point lands on an earlier byte under the lent metrics") &&
         ok;

    // Clearing the lend restores the stub byte-for-byte, in the same bridge (the re-read slot).
    fixture.metrics_slot = nullptr;
    const std::size_t cleared_caret = fixture.press_caret(kPoint, 5.0);
    ok =
        expect(cleared_caret == stub_caret, "clearing the slot restores the stub offset exactly") &&
        ok;

    // A drag under the lent source copies the bytes the WIDE geometry selected: press inside
    // glyph 1, drag inside glyph 3, copy "bc" - under the stub the same two points select
    // bytes 2..5 of "abcde" ("cde"), so the copied text proves which geometry drove the drag.
    // The press stays down (no release) so the move is a drag, not a hover.
    fixture.metrics_slot = &fixture.wide;
    {
        InputEvent press;
        press.type = InputEventType::PointerDown;
        press.x = 40.0f;
        press.y = 12.0f;
        press.pointer_id = 1;
        press.button = PointerButton::Left;
        press.is_primary = true;
        press.timestamp_s = 7.0;
        (void)fixture.router.dispatch(fixture.root, press);
    }
    InputEvent drag;
    drag.type = InputEventType::PointerMove;
    drag.x = 100.0f;
    drag.y = 12.0f;
    drag.pointer_id = 1;
    drag.button = PointerButton::Left;
    drag.is_primary = true;
    drag.timestamp_s = 7.1;
    (void)fixture.router.dispatch(fixture.root, drag);
    InputEvent release = drag;
    release.type = InputEventType::PointerUp;
    release.timestamp_s = 7.2;
    (void)fixture.router.dispatch(fixture.root, release);
    InputEvent copy;
    copy.type = InputEventType::KeyDown;
    copy.key = 'C';
    copy.modifiers = Modifier::Control;
    copy.is_primary = true;
    copy.timestamp_s = 8.0;
    (void)fixture.router.dispatch(fixture.root, copy);
    ok = expect(fixture.clipboard.text() == "bc",
                "a drag under the lent metrics copies the wide-geometry bytes") &&
         ok;
    return ok;
}

// Issue #1011: the bridge's hit geometry resolves a named `font-variant-alternates` through the
// provider's `@font-feature-values` table, so a press lands on the byte paint actually drew.
bool test_alias_table_changes_caret_offsets() {
    Fixture fixture;
    fixture.metrics_slot = &fixture.alias;
    fixture.styles.set(2, styled({{"font-size", "16px"},
                                  {"font-family", "Fancy"},
                                  {"font-variant-alternates", "stylistic(fancy)"}}));
    const std::size_t plain = fixture.press_caret(9.0f, 1.0);
    bool ok = expect(plain == 1, "without the table the name selects nothing (8 px per byte)");
    tessera::ui::style::FontFeatureValuesTable table;
    table.insert("Fancy", tessera::ui::style::FontFeatureValuesKind::Stylistic, "fancy", {2});
    fixture.styles.set_feature_values(std::move(table));
    const std::size_t resolved = fixture.press_caret(9.0f, 3.0);
    ok = expect(resolved == 2, "with the table the alias resolves and the hit moves past byte 1") &&
         ok;
    return ok;
}

// Host-level fixture: the real `AppHost::set_selection_metrics` seam the window driver calls,
// with `attach_input_router` installing the bridge over the slot. The label is a static Text
// node with explicit bounds (no layout pass needed - the bridge hit-tests world bounds).
struct HostFixture {
    Node root{1};
    Node* label = nullptr;
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    tessera::app::AppHost host;
    InputRouter router;
    WideMetrics wide;

    HostFixture()
        : host(root, tessera::ui::style::compile_stylesheet(""), loop, host_config()) {
        root.set_bounds({0, 0, 400, 200});
        auto owner = std::make_unique<Node>(2);
        label = owner.get();
        label->set_element_kind(ElementKind::Text);
        label->set_bounds({0, 0, 300, 24});
        label->set_paint_data(text_payload("abcde"));
        root.add_child(std::move(owner));
        host.attach_input_router(router);
    }

    static tessera::app::HostConfig host_config() {
        tessera::app::HostConfig config;
        config.width = 400.0f;
        config.height = 200.0f;
        return config;
    }

    std::size_t press_caret(float x, double t) {
        InputEvent event;
        event.type = InputEventType::PointerDown;
        event.x = x;
        event.y = 12.0f;
        event.pointer_id = 1;
        event.button = PointerButton::Left;
        event.is_primary = true;
        event.timestamp_s = t;
        (void)router.dispatch(root, event);
        InputEvent release = event;
        release.type = InputEventType::PointerUp;
        release.timestamp_s = t + 0.01;
        (void)router.dispatch(root, release);
        // A collapsed caret publishes no decoration; the settled router range carries it.
        const auto& settled = router.static_selection();
        return settled.node == label->id() ? settled.begin : static_cast<std::size_t>(-1);
    }
};

// `set_selection_metrics` before/after/clear through the shipped host seam. The style driving
// the hit comes from the host's own cascade (font-size from the node's inline style), which is
// what a window app's bridge sees; the outcome ordering matches the bridge-level fixture.
bool test_host_lend_changes_caret_offsets() {
    HostFixture fixture;
    fixture.label->set_inline_style_text("font-size", "16px");
    constexpr float kPoint = 20.0f;
    const std::size_t stub_caret = fixture.press_caret(kPoint, 1.0);
    bool ok = expect(stub_caret >= 2 && stub_caret <= 3,
                     "a host that lent nothing keeps the stub offset at x=20");

    fixture.host.set_selection_metrics(&fixture.wide);
    const std::size_t wide_caret = fixture.press_caret(kPoint, 3.0);
    ok = expect(wide_caret <= 1 && wide_caret < stub_caret,
                "set_selection_metrics repoints the bridge at the lent source") &&
         ok;

    fixture.host.set_selection_metrics(nullptr);
    const std::size_t cleared_caret = fixture.press_caret(kPoint, 5.0);
    ok = expect(cleared_caret == stub_caret,
                "clearing through the setter restores the stub offset exactly") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = test_lent_metrics_change_caret_offsets() && ok;
    ok = test_alias_table_changes_caret_offsets() && ok;
    ok = test_host_lend_changes_caret_offsets() && ok;
    if (!ok) {
        tessera::testing::err() << "static_selection_metrics: failed\n";
        return 1;
    }
    tessera::testing::out() << "static_selection_metrics: ok\n";
    return 0;
}
