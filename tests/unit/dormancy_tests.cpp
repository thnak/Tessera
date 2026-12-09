// SPDX-License-Identifier: MIT
//
// content-visibility (ADR-087 slice 1): `auto` parks a node whose box is outside its scrollport
// plus one scrollport on each side and wakes it on the way back, `hidden` always parks, a
// stylesheet without the property costs nothing, and a parked node keeps the height it was measured
// at.

#include "tessera/ui/dormancy.hpp"
#include "tessera/ui/scene/dirty_pass.hpp"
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
    std::uint64_t visible_id = 0; // one row whose mode is `visible` whatever the others say
    std::size_t computed = 0;     // how many styles the passes asked for

    style::ComputedStyle compute(const Node& node) override {
        ++computed;
        style::ComputedStyle style;
        if (node.id() >= 100 && node.id() < 200) {
            style.set("content-visibility", node.id() == hidden_id    ? "hidden"
                                            : node.id() == visible_id ? "visible"
                                                                      : mode_for_rows);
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

// A wide parent (a table body) is walked through its vertical index once a pass has seen every
// row: a pass that follows a scroll or a restyle of one row asks for the rows near the scrollport,
// the awake ones and the restyled one, not for the other thousand, and parks and wakes exactly what
// a walk of every row does.
void scroll_by(Page& page, float dy) {
    for (std::size_t i = 0; i < page.rows.size(); ++i) {
        page.rows[i]->set_bounds({0.0f, 50.0f * static_cast<float>(i) + dy, 100.0f, 50.0f});
    }
}

// What the frame's dirty pass leaves behind: a scene nothing has marked since.
void settle(Page& page) {
    DirtyPass pass(1 << 20);
    pass.clear(page.root, Dirty::All);
}

bool wide_parent_pass_asks_only_for_the_rows_that_can_change() {
    Page pruned(100);
    Page full(100);
    Dormancy by_index;
    Dormancy by_walk;
    const auto sheet = sheet_with_property();
    by_index.bind(sheet);
    by_walk.bind(sheet);
    FakeStyles styles;
    FakeStyles twin;
    const rhi::Rect viewport{0.0f, 0.0f, 100.0f, 100.0f};
    const Dormancy::RestyleScope nothing{true, {}, {}};
    (void)by_index.update(pruned.root, styles, viewport, nothing);
    (void)by_walk.update(full.root, twin, viewport);
    settle(pruned);
    settle(full);
    bool ok =
        expect(parked_rows(pruned) == parked_rows(full), "the first pass parks the same rows");

    // Nothing moved: the second pass resolves the root and a handful of rows, not a hundred.
    styles.computed = 0;
    const Dormancy::Result idle = by_index.update(pruned.root, styles, viewport, nothing);
    ok = ok && expect(!idle.changed(), "nothing moved, nothing changed") &&
         expect(styles.computed < 25, "an idle pass does not ask for every row");

    // A scroll far down: the rows that left the window park, the ones that entered wake.
    scroll_by(pruned, -2500.0f);
    scroll_by(full, -2500.0f);
    settle(pruned);
    settle(full);
    styles.computed = 0;
    const Dormancy::Result moved = by_index.update(pruned.root, styles, viewport, nothing);
    const Dormancy::Result moved_full = by_walk.update(full.root, twin, viewport);
    ok = ok &&
         expect(parked_rows(pruned) == parked_rows(full), "a scroll leaves the same rows awake") &&
         expect(moved.parked == moved_full.parked && moved.woken == moved_full.woken,
                "and reports the same change") &&
         expect(moved.parked > 0 && moved.woken > 0, "the scroll moved the window") &&
         expect(styles.computed < 60, "the scroll pass asks for the window, not for every row");

    // One parked row far outside the window turns `visible` and is named by the restyle.
    styles.visible_id = 100 + 90;
    twin.visible_id = 100 + 90;
    const Node* changed[] = {pruned.rows[90]};
    const Dormancy::RestyleScope one{true, {}, changed};
    (void)by_index.update(pruned.root, styles, viewport, one);
    (void)by_walk.update(full.root, twin, viewport);
    return ok &&
           expect(parked_rows(pruned) == parked_rows(full),
                  "a restyled row outside the window is still seen") &&
           expect(!pruned.rows[90]->parked(), "and wakes");
}

// An unknown restyle (a rebuilt tree) and a restyled ancestor are walked in full.
bool wide_parent_walks_every_row_when_the_restyle_is_unknown() {
    Page page(100);
    Dormancy dormancy;
    const auto sheet = sheet_with_property();
    dormancy.bind(sheet);
    FakeStyles styles;
    const rhi::Rect viewport{0.0f, 0.0f, 100.0f, 100.0f};
    (void)dormancy.update(page.root, styles, viewport, Dormancy::RestyleScope{true, {}, {}});
    styles.mode_for_rows = "visible";
    const Dormancy::Result unknown = dormancy.update(page.root, styles, viewport);
    bool ok = expect(unknown.woken == 96, "an unknown restyle wakes every parked row");
    styles.mode_for_rows = "auto";
    const Node* roots[] = {&page.root};
    const Dormancy::Result by_root =
        dormancy.update(page.root, styles, viewport, Dormancy::RestyleScope{true, roots, {}});
    return ok && expect(by_root.parked == 96, "a restyled root walks every row below it");
}

// A row added to the wide parent between passes is part of the next one.
bool wide_parent_sees_a_row_added_between_passes() {
    Page page(100);
    Dormancy dormancy;
    const auto sheet = sheet_with_property();
    dormancy.bind(sheet);
    FakeStyles styles;
    const rhi::Rect viewport{0.0f, 0.0f, 100.0f, 100.0f};
    const Dormancy::RestyleScope nothing{true, {}, {}};
    (void)dormancy.update(page.root, styles, viewport, nothing);
    Node& added = page.root.add_child(std::make_unique<Node>(150));
    added.set_bounds({0.0f, 6000.0f, 100.0f, 50.0f});
    added.add_child(std::make_unique<Node>(5000));
    const Dormancy::Result result = dormancy.update(page.root, styles, viewport, nothing);
    return expect(added.parked() && result.parked == 1,
                  "a row added after the record is walked and parks");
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
    ok = wide_parent_pass_asks_only_for_the_rows_that_can_change() && ok;
    ok = wide_parent_walks_every_row_when_the_restyle_is_unknown() && ok;
    ok = wide_parent_sees_a_row_added_between_passes() && ok;
    if (!ok) {
        return 1;
    }
    std::cout << "dormancy: ok\n";
    return 0;
}
