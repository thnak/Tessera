// SPDX-License-Identifier: MIT
//
// content-visibility (ADR-087 slice 1): `auto` parks a node whose box is outside its scrollport
// plus one scrollport on each side and wakes it on the way back, `hidden` always parks, a
// stylesheet without the property costs nothing, and a parked node keeps the height it was measured
// at.

#include "tessera/ui/dormancy.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"

#include <iostream>
#include <memory>
#include <string>

namespace {

using namespace tessera::ui;
using frame::Dormancy;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "dormancy: " << message << "\n";
    }
    return condition;
}

// Rows are ids 100 and up; the mode of each is looked up by id.
class FakeStyles final : public paint::StyleProvider {
public:
    std::string mode_for_rows = "auto";
    std::uint64_t hidden_id = 0;

    style::ComputedStyle compute(const Node& node) override {
        style::ComputedStyle style;
        if (node.id() >= 100 && node.id() < 200) {
            style.set("content-visibility", node.id() == hidden_id ? "hidden" : mode_for_rows);
            style.set("contain-intrinsic-size", "auto 40px");
        }
        return style;
    }
};

struct Page {
    Node root{1};
    std::vector<Node*> rows;
    explicit Page(int count) {
        root.set_bounds({0.0f, 0.0f, 100.0f, 100.0f});
        for (int i = 0; i < count; ++i) {
            Node& row = root.add_child(std::make_unique<Node>(100 + i));
            row.set_bounds({0.0f, 50.0f * static_cast<float>(i), 100.0f, 50.0f});
            row.add_child(std::make_unique<Node>(1000 + 2 * i));
            row.add_child(std::make_unique<Node>(1001 + 2 * i));
            rows.push_back(&row);
        }
    }
};

// A sheet that mentions the property, so `bind` enables the pass.
style::CompiledStyleSheet sheet_with_property() {
    return style::compile_stylesheet(".row { content-visibility: auto; }");
}

bool auto_follows_the_scrollport() {
    Page page(10);
    Dormancy dormancy;
    const auto sheet = sheet_with_property();
    dormancy.bind(sheet);
    FakeStyles styles;
    const rhi::Rect viewport{0.0f, 0.0f, 100.0f, 100.0f};
    const Dormancy::Result first = dormancy.update(page.root, styles, viewport);
    // The scrollport is [0, 100); with one scrollport of margin each side the window is [-100,
    // 200).
    bool ok =
        expect(dormancy.enabled(), "the sheet declares the property") &&
        expect(!page.rows[0]->parked() && !page.rows[3]->parked(),
               "rows inside the window stay awake") &&
        expect(page.rows[4]->parked() && page.rows[9]->parked(), "rows beyond the window park") &&
        expect(first.parked == 6 && first.woken == 0, "six rows parked, none woken");
    // The content scrolls: the same rows move up by 250.
    for (int i = 0; i < 10; ++i) {
        page.rows[static_cast<std::size_t>(i)]->set_bounds(
            {0.0f, 50.0f * static_cast<float>(i) - 250.0f, 100.0f, 50.0f});
    }
    const Dormancy::Result second = dormancy.update(page.root, styles, viewport);
    ok = ok && expect(page.rows[0]->parked(), "a row that left the window parks") &&
         expect(!page.rows[4]->parked() && !page.rows[7]->parked(),
                "rows that entered the window wake") &&
         expect(second.woken > 0 && second.parked > 0, "the pass reports both");
    // Nothing moved: nothing to do.
    const Dormancy::Result third = dormancy.update(page.root, styles, viewport);
    return ok && expect(!third.changed(), "a second pass over the same layout changes nothing");
}

bool hidden_always_parks_and_visible_wakes() {
    Page page(3);
    Dormancy dormancy;
    const auto sheet = sheet_with_property();
    dormancy.bind(sheet);
    FakeStyles styles;
    styles.hidden_id = 101;
    const rhi::Rect viewport{0.0f, 0.0f, 100.0f, 100.0f};
    (void)dormancy.update(page.root, styles, viewport);
    bool ok = expect(page.rows[1]->parked(), "hidden parks inside the window") &&
              expect(!page.rows[0]->parked(), "auto inside the window stays awake");
    styles.hidden_id = 0;
    styles.mode_for_rows = "visible";
    (void)dormancy.update(page.root, styles, viewport);
    return ok && expect(!page.rows[1]->parked(), "visible wakes a parked node");
}

bool stylesheet_without_property_is_free() {
    Page page(3);
    Dormancy dormancy;
    const auto sheet = style::compile_stylesheet(".row { color: red; }");
    dormancy.bind(sheet);
    FakeStyles styles;
    const Dormancy::Result result =
        dormancy.update(page.root, styles, rhi::Rect{0.0f, 0.0f, 100.0f, 100.0f});
    return expect(!dormancy.enabled(), "no declaration, no pass") &&
           expect(!result.changed(), "and nothing parked");
}

bool parked_node_keeps_its_height() {
    Page page(10);
    Dormancy dormancy;
    const auto sheet = sheet_with_property();
    dormancy.bind(sheet);
    FakeStyles styles;
    (void)dormancy.update(page.root, styles, rhi::Rect{0.0f, 0.0f, 100.0f, 100.0f});
    style::ComputedStyle shaped = styles.compute(*page.rows[9]);
    dormancy.shape_style(*page.rows[9], shaped);
    const auto height = shaped.find("height");
    const auto sizing = shaped.find("box-sizing");
    style::ComputedStyle again = styles.compute(*page.rows[9]);
    dormancy.shape_style(*page.rows[9], again);
    return expect(height && *height == "50px",
                  "the parked row keeps the 50px it was measured at") &&
           expect(sizing && *sizing == "border-box", "as a border-box height") &&
           expect(shaped.has_identity(again.identity()) || *again.find("height") == "50px",
                  "equal rows share the shaped style or at least agree");
}

std::vector<bool> parked_rows(const Page& page) {
    std::vector<bool> state;
    for (const Node* row : page.rows) {
        state.push_back(row->parked());
    }
    return state;
}

// A restyle of one node, nothing moved: the scoped pass reaches the state the full walk would, and
// reports the same change.
bool scoped_pass_matches_the_full_walk_for_a_restyled_node() {
    Page scoped_page(10);
    Page full_page(10);
    Dormancy scoped;
    Dormancy full;
    const auto sheet = sheet_with_property();
    scoped.bind(sheet);
    full.bind(sheet);
    FakeStyles styles;
    const rhi::Rect viewport{0.0f, 0.0f, 100.0f, 100.0f};
    (void)scoped.update(scoped_page.root, styles, viewport);
    (void)full.update(full_page.root, styles, viewport);
    styles.hidden_id = 101; // a row inside the window becomes hidden
    const Node* changed[] = {scoped_page.rows[1]};
    const Dormancy::Result by_scope =
        scoped.update_scoped(scoped_page.root, styles, viewport, {}, changed);
    const Dormancy::Result by_walk = full.update(full_page.root, styles, viewport);
    return expect(parked_rows(scoped_page) == parked_rows(full_page),
                  "the same rows are parked as after a full walk") &&
           expect(scoped_page.rows[1]->parked(), "the restyled row parked") &&
           expect(by_scope.parked == by_walk.parked && by_scope.woken == by_walk.woken,
                  "and the pass reports the same change");
}

// A restyled subtree is walked below its root, with the origin its ancestors give.
bool scoped_pass_walks_a_restyled_subtree() {
    Page scoped_page(10);
    Page full_page(10);
    Dormancy scoped;
    Dormancy full;
    const auto sheet = sheet_with_property();
    scoped.bind(sheet);
    full.bind(sheet);
    FakeStyles styles;
    const rhi::Rect viewport{0.0f, 0.0f, 100.0f, 100.0f};
    (void)scoped.update(scoped_page.root, styles, viewport);
    (void)full.update(full_page.root, styles, viewport);
    styles.mode_for_rows = "visible"; // every parked row wakes
    const Node* roots[] = {&scoped_page.root};
    const Dormancy::Result by_scope =
        scoped.update_scoped(scoped_page.root, styles, viewport, roots, {});
    const Dormancy::Result by_walk = full.update(full_page.root, styles, viewport);
    return expect(parked_rows(scoped_page) == parked_rows(full_page), "the same rows are awake") &&
           expect(by_scope.woken == by_walk.woken && by_scope.woken == 6, "six parked rows woke");
}

// A node below a parked one is not reachable by the full walk, so the scoped pass leaves it alone.
bool scoped_pass_skips_a_node_under_a_parked_ancestor() {
    Page page(10);
    Dormancy dormancy;
    const auto sheet = sheet_with_property();
    dormancy.bind(sheet);
    FakeStyles styles;
    const rhi::Rect viewport{0.0f, 0.0f, 100.0f, 100.0f};
    (void)dormancy.update(page.root, styles, viewport);
    const Node* below[] = {page.rows[9]->children().front().get()};
    const Dormancy::Result result = dormancy.update_scoped(page.root, styles, viewport, {}, below);
    return expect(page.rows[9]->parked() && !result.changed(),
                  "a node under a parked row changes nothing");
}

} // namespace

int main() {
    bool ok = true;
    ok = auto_follows_the_scrollport() && ok;
    ok = hidden_always_parks_and_visible_wakes() && ok;
    ok = stylesheet_without_property_is_free() && ok;
    ok = parked_node_keeps_its_height() && ok;
    ok = scoped_pass_matches_the_full_walk_for_a_restyled_node() && ok;
    ok = scoped_pass_walks_a_restyled_subtree() && ok;
    ok = scoped_pass_skips_a_node_under_a_parked_ancestor() && ok;
    if (!ok) {
        return 1;
    }
    std::cout << "dormancy: ok\n";
    return 0;
}
