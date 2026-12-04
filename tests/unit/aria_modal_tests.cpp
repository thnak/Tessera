// SPDX-License-Identifier: MIT
//
// The process-wide `aria-modal` count and the accessibility build that skips its search for a modal
// dialog while the count is zero. The count must never read zero while a node holds the attribute
// (the build would miss a dialog and leave the page behind it reachable); reading high is safe.

#include "a11y_test_helpers.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <memory>

using namespace a11y_test;
using tessera::ui::scene_aria_modal_count;

namespace {

bool count_follows_the_attribute() {
    const std::uint32_t base = scene_aria_modal_count();
    {
        Node node(1);
        if (!expect(scene_aria_modal_count() == base, "a node without aria changes nothing")) {
            return false;
        }
        node.set_aria("aria-label", "Dialog");
        if (!expect(scene_aria_modal_count() == base, "another attribute is not counted")) {
            return false;
        }
        node.set_aria("aria-modal", "true");
        if (!expect(scene_aria_modal_count() == base + 1, "setting the attribute counts it")) {
            return false;
        }
        node.set_aria("aria-modal", "false");
        if (!expect(scene_aria_modal_count() == base + 1, "replacing the value counts nothing")) {
            return false;
        }
        node.clear_aria();
        if (!expect(scene_aria_modal_count() == base, "clearing the table uncounts it")) {
            return false;
        }
        node.clear_aria();
        if (!expect(scene_aria_modal_count() == base, "clearing twice does not go below")) {
            return false;
        }
        node.set_aria("aria-modal", "true");
        if (!expect(scene_aria_modal_count() == base + 1, "setting it again counts again")) {
            return false;
        }
    }
    return expect(scene_aria_modal_count() == base, "a node that dies holding it uncounts it");
}

bool build_finds_the_dialog_only_when_one_exists() {
    Node root(1);
    root.set_bounds({0, 0, 400, 400});
    Node& before = child(root, 2);
    before.set_element_kind("Text");
    before.set_bounds({0, 0, 100, 20});
    Node& dialog = child(root, 3);
    dialog.set_role("dialog");
    dialog.set_bounds({0, 100, 200, 100});
    Node& inside = child(dialog, 4);
    inside.set_element_kind("Text");
    inside.set_bounds({0, 100, 100, 20});
    StubStyles styles;
    A11ySnapshot snapshot;
    const BuildStats plain = build(root, styles, snapshot);
    if (!expect(plain.skipped_inert == 0, "nothing is inert while no dialog is modal")) {
        return false;
    }

    dialog.set_aria("aria-modal", "true");
    const BuildStats modal = build(root, styles, snapshot);
    if (!expect(modal.skipped_inert > 0, "a node before the modal dialog becomes inert")) {
        return false;
    }

    dialog.clear_aria();
    const BuildStats lifted = build(root, styles, snapshot);
    return expect(lifted.skipped_inert == 0, "removing the attribute lifts the inertness") &&
           expect(lifted.emitted == plain.emitted, "the same nodes are emitted as before");
}

} // namespace

int main() {
    if (!count_follows_the_attribute() || !build_finds_the_dialog_only_when_one_exists()) {
        return 1;
    }
    return 0;
}
