// SPDX-License-Identifier: MIT
//
// Wave C runtime tests, part 3: AlertDialog through the generated `WaveCPage` over the window's
// overlay host (docs/specs/components/AlertDialog.md section 8; issue #1248).

#include "wavec_fixture.hpp"

namespace wavec {

namespace {

using ui::OverlayLayer;
namespace key = tessera::ui::key;

std::string join_labels(Fixture& f, ui::Node& within) {
    std::string out;
    for (const ui::Node* node :
         f.all([](const ui::Node& n) { return n.role() == "button"; }, &within)) {
        out += (out.empty() ? "" : ",") + aria(*node, "aria-label");
    }
    return out;
}

} // namespace

void test_alert_dialog() {
    Fixture f;
    check(f.ok(), "alertdialog: the fixture builds");
    if (!f.ok()) {
        return;
    }
    ui::Node* opener = f.by_role("button", "Delete notebook");
    check(opener != nullptr, "alertdialog: the opener button exists");
    check(f.open_in(OverlayLayer::Modal) == 0, "alertdialog closed: no modal entry");
    check(f.by_role("alertdialog", "Delete notebook?") == nullptr,
          "alertdialog closed: no alertdialog in the tree");
    if (opener == nullptr) {
        return;
    }

    f.focus(*opener);
    f.key(key::kEnter);
    check(f.page().alertOpen(), "alertdialog: the opener sets open");
    check(f.open_in(OverlayLayer::Modal) == 1, "alertdialog open: one modal-layer entry");
    ui::Node* layer = f.layer(OverlayLayer::Modal);
    ui::Node* box =
        layer != nullptr ? f.by_role("alertdialog", "Delete notebook?", layer) : nullptr;
    check(box != nullptr, "alertdialog open: an alertdialog named by the title");
    if (box == nullptr) {
        return;
    }
    check(aria(*box, "aria-describedby") != "<absent>" && aria(*box, "aria-describedby") != "",
          "alertdialog: aria-describedby is set for a non-empty description");
    check(has_class(*box, "tald-danger"), "alertdialog: the variant class follows variant");
    std::string buttons = join_labels(f, *box);
    check(buttons == "Delete,Keep", "alertdialog: Delete then Keep, no Close: " + buttons);
    ui::Node* ack = f.by_role("button", "Delete", box);
    check(ack != nullptr && f.focused() == ack,
          "alertdialog: initial focus is the acknowledge action");
    for (int i = 0; i < 4; ++i) {
        f.key(key::kTab);
        check(is_within(f.focused(), layer), "alertdialog: Tab stays inside");
    }

    // A press outside never dismisses an alert.
    f.click_at(790.0f, 630.0f);
    check(f.page().alertOpen() && f.open_in(OverlayLayer::Modal) == 1,
          "alertdialog: a press outside does not dismiss it");

    // Escape counts as Cancel when there is a Cancel action.
    f.key(key::kEscape);
    check(!f.page().alertOpen() && f.open_in(OverlayLayer::Modal) == 0,
          "alertdialog: Escape with a cancel action closes it");
    check(f.page().alertLog() == "cancel",
          "alertdialog: Escape ran onCancel once: " + f.page().alertLog());
    check(f.focused() == opener, "alertdialog: focus returns to the opener");

    f.focus(*opener);
    f.key(key::kEnter);
    layer = f.layer(OverlayLayer::Modal);
    ui::Node* keep = layer != nullptr ? f.by_role("button", "Keep", layer) : nullptr;
    check(keep != nullptr, "alertdialog: Keep exists on reopen");
    if (keep != nullptr) {
        f.click(*keep);
        check(!f.page().alertOpen() && f.open_in(OverlayLayer::Modal) == 0 &&
                  f.page().alertLog() == "cancel",
              "alertdialog: Keep runs onCancel and closes");
    }

    f.focus(*opener);
    f.key(key::kEnter);
    layer = f.layer(OverlayLayer::Modal);
    ack = layer != nullptr ? f.by_role("button", "Delete", layer) : nullptr;
    check(ack != nullptr, "alertdialog: Delete exists on reopen");
    if (ack != nullptr) {
        f.click(*ack);
        check(!f.page().alertOpen() && f.open_in(OverlayLayer::Modal) == 0 &&
                  f.page().alertLog() == "ack",
              "alertdialog: Delete runs onAcknowledge and closes");
    }

    // No cancel action: Escape closes nothing, only the acknowledge action does.
    ui::Node* lock = f.by_role("button", "Session expired");
    check(lock != nullptr, "alertdialog: the second opener exists");
    if (lock == nullptr) {
        return;
    }
    f.focus(*lock);
    f.key(key::kEnter);
    check(f.page().lockOpen() && f.open_in(OverlayLayer::Modal) == 1,
          "alertdialog without cancel: opens");
    layer = f.layer(OverlayLayer::Modal);
    box = layer != nullptr ? f.by_role("alertdialog", "Session expired", layer) : nullptr;
    check(box != nullptr && join_labels(f, *box) == "Sign in" && has_class(*box, "tald-warning"),
          "alertdialog without cancel: only the acknowledge action, default warning variant");
    f.key(key::kEscape);
    check(f.page().lockOpen() && f.open_in(OverlayLayer::Modal) == 1,
          "alertdialog without cancel: Escape closes nothing");
    f.click_at(790.0f, 630.0f);
    check(f.page().lockOpen(), "alertdialog without cancel: an outside press closes nothing");
    ui::Node* signin = layer != nullptr ? f.by_role("button", "Sign in", layer) : nullptr;
    if (signin != nullptr) {
        f.click(*signin);
        check(!f.page().lockOpen() && f.open_in(OverlayLayer::Modal) == 0,
              "alertdialog without cancel: the acknowledge action closes it");
    } else {
        check(false, "alertdialog without cancel: Sign in exists");
    }
    // The info variant colours the border differently while keeping the same contract.
    ui::Node* backup = f.by_role("button", "Backup ready");
    check(backup != nullptr, "alertdialog info: the opener exists");
    if (backup != nullptr) {
        f.click(*backup);
        check(f.page().infoOpen() && f.open_in(OverlayLayer::Modal) == 1,
              "alertdialog info: opens");
        layer = f.layer(OverlayLayer::Modal);
        ui::Node* info =
            layer != nullptr ? f.by_role("alertdialog", "Backup ready", layer) : nullptr;
        check(info != nullptr && has_class(*info, "tald-info") && join_labels(f, *info) == "OK",
              "alertdialog info: a tald-info alertdialog with one acknowledge action");
        ui::Node* ok = layer != nullptr ? f.by_role("button", "OK", layer) : nullptr;
        if (ok != nullptr) {
            f.click(*ok);
        }
        check(!f.page().infoOpen() && f.open_in(OverlayLayer::Modal) == 0,
              "alertdialog info: OK acknowledges and closes");
    }
}

} // namespace wavec
