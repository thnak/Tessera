// SPDX-License-Identifier: MIT
//
// Catalogue runtime tests, part 1: the content, layout pages through the
// generated components, with real input, layout and overlays (wavec_fixture.hpp). Each check is
// what a person using the page would notice; the component contracts have their own library tests.

#include "catalogue_tests.hpp"

namespace catalogue {
namespace {

namespace key = tessera::ui::key;

template<typename Page> using Fixture = wavec::PageFixture<Page>;

void test_content() {
    Fixture<gallery::ContentPage> f;
    if (!f.ok()) {
        check(false, "content: the page builds");
        return;
    }
    f.click(*f.by_role("link", "1, RFC 9110"));
    check(f.page().follows() == 1, "citation: a press follows it");
    f.click(*f.by_role("link", "Withdrawn"));
    check(f.page().follows() == 1, "citation: a disabled one does nothing");

    ui::Node* build = f.by_role("button", "Build");
    check(build != nullptr && aria(*build, "aria-expanded") == "false", "metadata: starts closed");
    f.click(*build);
    check(aria(*build, "aria-expanded") == "true", "metadata: a press opens the list");

    ui::Node* created = f.by_role("group", "Created");
    check(f.by_role("button", "8 Dec 2026 10:30", created) != nullptr,
          "timestamp: the formatted date is the visible text");
    check(f.by_role("button", "Never") != nullptr, "timestamp: no date shows the empty label");

    ui::Node* empty = f.by_role("group", "No picture");
    check(f.by_class("ticon-path", empty) != nullptr, "thumbnail: the empty frame draws an icon");
    f.click(*f.by_role("button", "Remove January"));
    check(f.by_role("group", "January") == nullptr, "thumbnail: remove takes it away");
}

void test_layout() {
    Fixture<gallery::LayoutPage> f;
    if (!f.ok()) {
        check(false, "layout: the page builds");
        return;
    }
    ui::Node* back = f.by_role("button", "Back");
    check(f.by_class("ticon-path", back) != nullptr, "app bar: the back button draws its icon");
    f.click(*back);
    check(f.page().backs() == 1, "app bar: back reports");

    f.frame();
    f.frame();
    ui::Node* labels = f.by_role("list", "Labels");
    ui::Node* more = f.by_role("status", "3 more", labels);
    check(more != nullptr && more->world_bounds().width > 0.0f,
          "overflow list: counts the items that do not fit: " +
              aria(*f.by_class("tofl-more", labels), "aria-label"));

    ui::Node* handle = f.by_role("slider", "Panel width");
    f.focus(*handle);
    f.key(key::kArrowRight);
    check(aria(*handle, "aria-valuenow") == "176" && f.page().width() == 176,
          "resizable: ArrowRight grows by one step: " + aria(*handle, "aria-valuenow"));
    f.key(key::kHome);
    check(aria(*handle, "aria-valuenow") == "80", "resizable: Home goes to the minimum");

    f.click(*f.by_role("option", "Drafts"));
    check(f.page().item() == 2 && aria(*f.by_role("option", "Drafts"), "aria-selected") == "true",
          "item: a press selects the option");
    f.click(*f.by_role("option", "Archive"));
    check(f.page().item() == 2, "item: a disabled option does nothing");
}

} // namespace
} // namespace catalogue

int main() {
    catalogue::test_content();
    catalogue::test_layout();
    catalogue::test_range_calendar();
    catalogue::test_banner_calendar();
    return wavec::failures == 0 ? 0 : 1;
}
