// SPDX-License-Identifier: MIT
//
// Wave C runtime tests, part 1: Dialog, Popover, Tooltip and Menu through the generated `WaveCPage`
// over the window's overlay host (docs/specs/components/{Dialog,Popover,Tooltip,Menu}.md section
// 8).

#include "wavec_fixture.hpp"

namespace wavec {

namespace {

using ui::OverlayLayer;
namespace key = tessera::ui::key;

std::vector<std::string> button_labels(Fixture& f, ui::Node& within) {
    std::vector<std::string> labels;
    for (const ui::Node* node :
         f.all([](const ui::Node& n) { return n.role() == "button"; }, &within)) {
        labels.push_back(aria(*node, "aria-label"));
    }
    return labels;
}

std::string join(const std::vector<std::string>& values) {
    std::string out;
    for (const std::string& value : values) {
        out += (out.empty() ? "" : ",") + value;
    }
    return out;
}

} // namespace

void test_dialog() {
    Fixture f;
    check(f.ok(), "dialog: the fixture builds");
    if (!f.ok()) {
        return;
    }
    ui::Node* opener = f.by_role("button", "Delete project");
    check(opener != nullptr, "dialog: the opener button exists");
    check(f.open_in(OverlayLayer::Modal) == 0, "dialog closed: no entry in the modal layer");
    check(f.by_role("region", "Delete project?") == nullptr,
          "dialog closed: no region in the tree");
    if (opener == nullptr) {
        return;
    }

    f.click(*opener);
    check(f.page().dialogOpen(), "dialog: the opener sets open");
    check(f.page().dialogLog() == "opened", "dialog: the opener sets the log");
    check(f.open_in(OverlayLayer::Modal) == 1, "dialog open: one modal-layer entry");
    ui::Node* layer = f.layer(OverlayLayer::Modal);
    ui::Node* region = layer != nullptr ? f.by_role("region", "Delete project?", layer) : nullptr;
    check(region != nullptr, "dialog open: a region named by the title in the modal layer");
    if (region == nullptr) {
        return;
    }
    check(aria(*region, "aria-describedby") != "<absent>" &&
              aria(*region, "aria-describedby") != "",
          "dialog: aria-describedby is set for a non-empty description");
    check(has_class(*region, "tdlg-md"), "dialog: the default size class is tdlg-md");
    check(!has_class(*region, "tdlg-flush"), "dialog: the default dialog is not flushed");
    const ui::Node* heading =
        f.find([](const ui::Node& n) { return n.role() == "heading"; }, region);
    check(heading != nullptr && aria(*heading, "aria-level") == "2", "dialog: a level 2 heading");
    check(join(button_labels(f, *region)) == "Close,Cancel,Delete",
          "dialog: buttons Close, Cancel, Delete in order: " + join(button_labels(f, *region)));
    check(is_within(f.focused(), layer), "dialog: focus moved inside on open");
    for (int i = 0; i < 6; ++i) {
        f.key(key::kTab);
        check(is_within(f.focused(), layer), "dialog: Tab stays inside the dialog");
    }
    f.key(key::kTab, ui::Modifier::Shift);
    check(is_within(f.focused(), layer), "dialog: Shift+Tab stays inside the dialog");

    f.key(key::kEscape);
    check(!f.page().dialogOpen(), "dialog: Escape reaches onClose, which closes");
    check(f.page().dialogLog() == "close", "dialog: Escape ran onClose once");
    check(f.open_in(OverlayLayer::Modal) == 0, "dialog: the entry closes after Escape");

    // Opened from the keyboard, focus returns to the opener on close. (A pointer press on the
    // button's label focuses nothing: ENGINE, see the spec's section 9.)
    f.focus(*opener);
    f.key(key::kEnter);
    check(f.open_in(OverlayLayer::Modal) == 1 &&
              is_within(f.focused(), f.layer(OverlayLayer::Modal)),
          "dialog: Enter on the focused opener opens it and moves focus in");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Modal) == 0 && f.focused() == opener,
          "dialog: focus returns to the opener on close");

    // A press outside a modal does not dismiss it.
    f.click(*opener);
    check(f.open_in(OverlayLayer::Modal) == 1, "dialog: reopens");
    f.click_at(790.0f, 630.0f);
    check(f.page().dialogOpen() && f.open_in(OverlayLayer::Modal) == 1,
          "dialog: a press outside does not dismiss it");

    for (const char* name : {"Close", "Cancel", "Delete"}) {
        layer = f.layer(OverlayLayer::Modal);
        ui::Node* button = layer != nullptr ? f.by_role("button", name, layer) : nullptr;
        check(button != nullptr, std::string("dialog: button ") + name + " exists");
        if (button == nullptr) {
            return;
        }
        f.click(*button);
        const std::string expected = std::string(name) == "Close"    ? "close"
                                     : std::string(name) == "Cancel" ? "secondary"
                                                                     : "primary";
        check(!f.page().dialogOpen() && f.open_in(OverlayLayer::Modal) == 0,
              std::string("dialog: ") + name + " closes it");
        check(f.page().dialogLog() == expected,
              std::string("dialog: ") + name + " ran its callback once: " + f.page().dialogLog());
        f.click(*opener);
    }

    // `flush`: the hero band bleeds to the box edges while text regions keep their inset.
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Modal) == 0, "dialog flush: the padded dialog closes first");
    ui::Node* welcome = f.by_role("button", "Welcome");
    check(welcome != nullptr, "dialog flush: the hero opener exists");
    if (welcome == nullptr) {
        return;
    }
    f.click(*welcome);
    check(f.open_in(OverlayLayer::Modal) == 1, "dialog flush: one modal entry");
    layer = f.layer(OverlayLayer::Modal);
    ui::Node* flushed = layer != nullptr ? f.by_role("region", "Welcome", layer) : nullptr;
    check(flushed != nullptr && has_class(*flushed, "tdlg-flush") && has_class(*flushed, "tdlg-lg"),
          "dialog flush: the region carries tdlg-flush and its size class tdlg-lg");
    if (flushed == nullptr) {
        return;
    }
    ui::Node* hero = f.by_class("tdhh", flushed);
    ui::Node* header = f.by_class("tdlg-header", flushed);
    ui::Node* body = f.by_class("tdlg-body", flushed);
    check(hero != nullptr && header != nullptr && body != nullptr,
          "dialog flush: the hero band, header and body exist");
    if (hero != nullptr && header != nullptr && body != nullptr) {
        const auto box = flushed->world_bounds();
        const auto band = hero->world_bounds();
        const auto head = header->world_bounds();
        const auto body_box = body->world_bounds();
        // The band is flush with the body (its left edge is the body's, and both start at the
        // box's content edge), while the header keeps its --space-5 inset inside the content.
        const auto near = [](float a, float b) { return a > b - 1.0f && a < b + 1.0f; };
        check(near(band.x, body_box.x) && near(band.x, box.x + 1.0f),
              "dialog flush: the band bleeds to the box edge: band.x=" + std::to_string(band.x) +
                  " body.x=" + std::to_string(body_box.x) + " box.x=" + std::to_string(box.x));
        // The header box spans the content width; its padding insets its content (the title).
        ui::Node* title = f.by_class("tdlg-title", header);
        check(title != nullptr, "dialog flush: the header title exists");
        if (title != nullptr) {
            const auto title_box = title->world_bounds();
            check(
                near(title_box.x, box.x + 1.0f + 20.0f) && near(title_box.x, head.x + 20.0f),
                "dialog flush: the header keeps its inset: title.x=" + std::to_string(title_box.x) +
                    " head.x=" + std::to_string(head.x) + " box.x=" + std::to_string(box.x));
        }
        // Since ADR-136 the hero's host is `display: contents`, so the band is the body's own flex
        // item and stretches to its full width - the flush the name promises. Before, the host was
        // a shrink-to-fit row around the band and the band came out 6px narrower than the body in
        // this fixture (its content width plus its own padding), which this check used to pin.
        check(near(band.width, body_box.width),
              "dialog flush: the band spans the whole body: band.w=" + std::to_string(band.width) +
                  " body.w=" + std::to_string(body_box.width));
    }
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Modal) == 0, "dialog flush: Escape closes it");

    // A Dialog with closeLabel="" and no action labels: no buttons, size sm, Escape still closes.
    ui::Node* notice = f.by_role("button", "Notice");
    check(notice != nullptr, "dialog compact: the opener exists");
    if (notice == nullptr) {
        return;
    }
    f.focus(*notice);
    f.key(key::kEnter);
    layer = f.layer(OverlayLayer::Modal);
    ui::Node* small = layer != nullptr ? f.by_role("region", "Notice", layer) : nullptr;
    check(small != nullptr && has_class(*small, "tdlg-sm") && !has_class(*small, "tdlg-flush"),
          "dialog compact: a tdlg-sm region with no close control");
    if (small != nullptr) {
        check(join(button_labels(f, *small)).empty(),
              "dialog compact: no close button and no footer buttons: " +
                  join(button_labels(f, *small)));
        check(f.find([](const ui::Node& n) { return n.role() == "heading"; }, small) != nullptr,
              "dialog compact: the title heading stays");
    }
    f.key(key::kEscape);
    check(!f.page().compactOpen() && f.open_in(OverlayLayer::Modal) == 0,
          "dialog compact: Escape closes it");

    // dismissOnEscape={false}, dismissOnOutside={true} (ADR-100): Escape does nothing, the outside
    // press reaches onClose, and Done reaches onPrimary.
    ui::Node* configure = f.by_role("button", "Configure");
    check(configure != nullptr, "dialog flags: the opener exists");
    if (configure == nullptr) {
        return;
    }
    f.focus(*configure);
    f.key(key::kEnter);
    check(f.page().dismissOpen() && f.page().dismissLog() == "opened" &&
              f.open_in(OverlayLayer::Modal) == 1,
          "dialog flags: opens");
    f.key(key::kEscape);
    check(f.page().dismissOpen() && f.open_in(OverlayLayer::Modal) == 1 &&
              f.page().dismissLog() == "opened",
          "dialog flags: Escape is disabled");
    f.click_at(790.0f, 630.0f);
    check(!f.page().dismissOpen() && f.open_in(OverlayLayer::Modal) == 0 &&
              f.page().dismissLog() == "close",
          "dialog flags: an outside press dismisses and runs onClose once");
    f.focus(*configure);
    f.key(key::kEnter);
    layer = f.layer(OverlayLayer::Modal);
    ui::Node* done = layer != nullptr ? f.by_role("button", "Done", layer) : nullptr;
    check(done != nullptr, "dialog flags: Done exists");
    if (done != nullptr) {
        f.click(*done);
        check(!f.page().dismissOpen() && f.open_in(OverlayLayer::Modal) == 0 &&
                  f.page().dismissLog() == "primary",
              "dialog flags: Done runs onPrimary once and closes");
    }
}

void test_popover() {
    Fixture f;
    if (!f.ok()) {
        check(false, "popover: the fixture builds");
        return;
    }
    ui::Node* trigger = f.by_role("button", "Filters");
    check(trigger != nullptr, "popover: the trigger button exists");
    if (trigger == nullptr) {
        return;
    }
    check(aria(*trigger, "aria-expanded") == "false", "popover closed: aria-expanded=false");
    check(f.open_in(OverlayLayer::Overlay) == 0, "popover closed: no overlay entry");

    f.click(*trigger);
    check(aria(*trigger, "aria-expanded") == "true", "popover: click sets aria-expanded=true");
    check(f.open_in(OverlayLayer::Overlay) == 1, "popover open: one overlay-layer entry");
    ui::Node* layer = f.layer(OverlayLayer::Overlay);
    ui::Node* panel = layer != nullptr ? f.by_role("dialog", "Filters", layer) : nullptr;
    check(panel != nullptr, "popover open: a dialog named by the label");
    if (panel == nullptr) {
        return;
    }
    check(is_within(f.focused(), panel), "popover open: focus is inside the panel");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0, "popover: Escape closes it");
    f.focus(*trigger);
    f.key(key::kEnter);
    check(f.open_in(OverlayLayer::Overlay) == 1, "popover: Enter on the trigger opens it");
    f.key(key::kEscape);
    check(f.focused() == trigger, "popover: focus returns to the trigger after Escape");
    f.click(*trigger);
    layer = f.layer(OverlayLayer::Overlay);
    panel = layer != nullptr ? f.by_role("dialog", "Filters", layer) : nullptr;
    if (panel == nullptr) {
        check(false, "popover: reopens");
        return;
    }
    check(!panel->children().empty() && has_class(*panel->children().front(), "tpop-arrow"),
          "popover: showArrow puts tpop-arrow first in the panel");

    f.click(*trigger);
    check(aria(*trigger, "aria-expanded") == "false" && f.open_in(OverlayLayer::Overlay) == 0,
          "popover: a second click on the trigger closes it");

    f.click(*trigger);
    f.key(key::kEscape);
    check(aria(*trigger, "aria-expanded") == "false" && f.open_in(OverlayLayer::Overlay) == 0,
          "popover: Escape closes it and the state returns to closed");

    f.click(*trigger);
    check(f.open_in(OverlayLayer::Overlay) == 1, "popover: reopens");
    f.click_at(790.0f, 630.0f);
    check(aria(*trigger, "aria-expanded") == "false" && f.open_in(OverlayLayer::Overlay) == 0,
          "popover: a press outside closes it");
}

void test_tooltip() {
    Fixture f;
    if (!f.ok()) {
        check(false, "tooltip: the fixture builds");
        return;
    }
    ui::Node* wrapper = f.by_class("ttip-trigger");
    check(wrapper != nullptr, "tooltip: the trigger wrapper exists");
    if (wrapper == nullptr) {
        return;
    }
    const std::string hint_id = aria(*wrapper, "aria-describedby");
    check(hint_id != "<absent>" && !hint_id.empty(), "tooltip rest: aria-describedby is set");
    check(f.open_in(OverlayLayer::Tooltip) == 0, "tooltip rest: no tooltip entry");

    f.hover(*wrapper);
    check(f.open_in(OverlayLayer::Tooltip) == 1, "tooltip: pointer enter opens an entry");
    ui::Node* layer = f.layer(OverlayLayer::Tooltip);
    // The host's content root also has role tooltip (id "tooltip"); the component's own node is the
    // one the trigger's aria-describedby names.
    ui::Node* tip = layer != nullptr
                        ? f.find(
                              [&](const ui::Node& n) {
                                  return n.role() == "tooltip" && n.element_id() == hint_id;
                              },
                              layer)
                        : nullptr;
    check(tip != nullptr,
          "tooltip: a node with role tooltip carries the id the trigger describes by");
    if (tip != nullptr) {
        check(has_class(*tip, "ttip-normal"), "tooltip: the default delay class");
        check(f.find(
                  [](const ui::Node& n) {
                      return n.paint_data().has_value() && n.paint_data()->text == "Save the file";
                  },
                  tip) != nullptr,
              "tooltip: the hint text");
    }
    check(f.focused() == nullptr || !is_within(f.focused(), layer),
          "tooltip: the layer never takes focus");

    f.hover_at(790.0f, 630.0f);
    check(f.open_in(OverlayLayer::Tooltip) == 0, "tooltip: pointer leave closes it");

    f.hover(*wrapper);
    check(f.open_in(OverlayLayer::Tooltip) == 1, "tooltip: shows again");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Tooltip) == 0, "tooltip: Escape dismisses it");

    // Keyboard focus on the wrapped control shows the hint too (Focus/Blur bindings bubble to
    // the wrapper): focus the Save button inside the trigger wrapper, then blur it.
    ui::Node* save = f.by_role("button", "Save", wrapper);
    check(save != nullptr, "tooltip: the wrapped Save button exists");
    if (save == nullptr) {
        return;
    }
    f.focus(*save);
    check(f.open_in(OverlayLayer::Tooltip) == 1, "tooltip: keyboard focus opens the hint");
    f.hover_at(790.0f, 630.0f);
    check(f.open_in(OverlayLayer::Tooltip) == 1,
          "tooltip: pointer leave while focused keeps the hint");
    // Focus leaving hides it (the wrapper itself is not focusable, so focus moves to the next
    // button on the page).
    ui::Node* other = f.by_role("button", "Delete project");
    check(other != nullptr, "tooltip: another button exists to take focus");
    if (other != nullptr) {
        f.focus(*other);
        check(f.open_in(OverlayLayer::Tooltip) == 0, "tooltip: blur closes the hint");
    }
}

void test_menu() {
    Fixture f;
    if (!f.ok()) {
        check(false, "menu: the fixture builds");
        return;
    }
    ui::Node* trigger = f.by_role("button", "Actions");
    check(trigger != nullptr, "menu: the trigger button exists");
    if (trigger == nullptr) {
        return;
    }
    check(aria(*trigger, "aria-expanded") == "false", "menu closed: aria-expanded=false");
    f.click(*trigger);
    check(aria(*trigger, "aria-expanded") == "true", "menu: click sets aria-expanded=true");
    check(f.open_in(OverlayLayer::Overlay) == 1, "menu open: one overlay entry");
    ui::Node* layer = f.layer(OverlayLayer::Overlay);
    ui::Node* popup = layer != nullptr ? f.by_role("menu", "Actions", layer) : nullptr;
    check(popup != nullptr, "menu open: a role=menu named by the label");
    if (popup == nullptr) {
        return;
    }
    const auto item = [&](const char* name) { return f.by_role("menuitem", name, popup); };
    check(item("Open") != nullptr && item("Save") != nullptr && item("Delete") != nullptr &&
              item("Archive") != nullptr,
          "menu: the four items exist");
    check(f.find([](const ui::Node& n) { return has_class(n, "tmenu-sep"); }, popup) != nullptr &&
              aria(*f.find([](const ui::Node& n) { return has_class(n, "tmenu-sep"); }, popup),
                   "aria-hidden") == "true",
          "menu: the separator is hidden from the accessibility tree");
    check(item("Delete") != nullptr && aria(*item("Delete"), "aria-disabled") == "true",
          "menu: Delete is aria-disabled");
    check(f.focused() == item("Open"), "menu: focus moves to the first enabled item");

    f.key(key::kArrowDown);
    check(f.focused() == item("Save"), "menu: Down moves to Save");
    f.key(key::kArrowDown);
    check(f.focused() == item("Archive"), "menu: Down skips the disabled Delete");
    f.key(key::kArrowUp);
    check(f.focused() == item("Save"), "menu: Up moves back");
    f.key(key::kEnd);
    check(f.focused() == item("Archive"), "menu: End jumps to the last enabled item");
    f.key(key::kHome);
    check(f.focused() == item("Open"), "menu: Home jumps to the first");
    f.text('a');
    check(f.focused() == item("Archive"), "menu: typing a focuses Archive");

    f.key(key::kEnter);
    check(f.page().picked() == "archive", "menu: Enter selects Archive: " + f.page().picked());
    check(f.open_in(OverlayLayer::Overlay) == 0 && aria(*trigger, "aria-expanded") == "false",
          "menu: choosing an item closes the menu");

    // ArrowDown on the focused trigger opens; Escape closes and restores focus.
    f.focus(*trigger);
    f.key(key::kArrowDown);
    check(f.open_in(OverlayLayer::Overlay) == 1, "menu: ArrowDown on the trigger opens it");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.focused() == trigger,
          "menu: Escape closes and focus returns to the trigger");

    // Click an item: onSelect once and the menu closes.
    f.click(*trigger);
    popup = f.by_role("menu", "Actions", f.layer(OverlayLayer::Overlay));
    ui::Node* open_item = popup != nullptr ? f.by_role("menuitem", "Open", popup) : nullptr;
    check(open_item != nullptr, "menu: reopens with Open present");
    if (open_item != nullptr) {
        f.click(*open_item);
        check(f.page().picked() == "open", "menu: clicking Open selects it: " + f.page().picked());
        check(f.open_in(OverlayLayer::Overlay) == 0, "menu: the click closes the menu");
    }

    // A disabled item never selects. KNOWN (spec section 9): the click still closes the menu.
    f.click(*trigger);
    popup = f.by_role("menu", "Actions", f.layer(OverlayLayer::Overlay));
    ui::Node* delete_item = popup != nullptr ? f.by_role("menuitem", "Delete", popup) : nullptr;
    if (delete_item != nullptr) {
        f.click(*delete_item);
        check(f.page().picked() == "open", "menu: a disabled item does not select");
    }
    check(f.page().picked() != "delete", "menu: Delete never selected");

    // Outside press closes.
    if (f.open_in(OverlayLayer::Overlay) == 0) {
        f.click(*trigger);
    }
    f.click_at(790.0f, 630.0f);
    check(f.open_in(OverlayLayer::Overlay) == 0, "menu: a press outside closes it");
}

} // namespace wavec
