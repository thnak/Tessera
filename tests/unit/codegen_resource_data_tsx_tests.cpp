// SPDX-License-Identifier: MIT
//
// `useResource` over a list of records, a record and an optional record from TSX, end to end
// (#1525, ADR-108). `Inbox.g.hpp` is generated at build time (codegen_resource_data_tsx_emit);
// this test binds each resource view to a `FakeResource` double, publishes typed values through
// it and checks what the component renders: the empty value before the first publish, a list
// template over `mail.data`, a field of a record `.data`, an optional's coalesce, and a view bound
// to the wrong type reading as absent.

#include "tessera/testing/err_stream.hpp"
#include "Inbox.hpp"
#include "demo/services.hpp"
#include "tessera/ui/pending/fake_resource.hpp"
#include "tessera/ui/pending/resource_view.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace pend = tessera::ui::pending;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string text_of(const tessera::ui::Node& view, std::size_t index) {
    const auto& children = view.children();
    if (index >= children.size() || !children[index]->paint_data().has_value()) {
        return "<none>";
    }
    return children[index]->paint_data()->text;
}

} // namespace

int main() {
    pend::FakeResource mail_double;
    pend::FakeResource top_double;
    pend::FakeResource maybe_double;
    resdata::Inbox inbox;
    tessera::ui::Node root(900);
    inbox.build(root);
    inbox.bind_res_mail(pend::ResourceView::of(mail_double));
    inbox.bind_res_top(pend::ResourceView::of(top_double));
    inbox.bind_res_maybe(pend::ResourceView::of(maybe_double));
    inbox.update();
    const tessera::ui::Node& view = *root.children().front();
    const tessera::ui::Node& list = *view.children()[3];

    check(text_of(view, 0) == "idle", "before any fetch the status is idle");
    check(text_of(view, 1) == "0 items", "an absent list has no elements");
    check(text_of(view, 2).empty(), "a field of an absent record reads as the zero value");
    check(list.children().empty(), "the list template realizes nothing for an absent list");
    check(text_of(view, 4) == "nothing", "an absent optional falls back through the coalesce");
    check(inbox.res_mail_data().empty(), "the typed accessor is empty before the first publish");

    const std::uint64_t first = mail_double.begin_fetch();
    inbox.pending_sync();
    inbox.update();
    check(text_of(view, 0) == "loading", "a fetch with no data is loading");
    const std::vector<resdata::gen::Item> items{{1, "alpha"}, {2, "beta"}};
    check(mail_double.resolve_value(first, items), "the double accepts the completion");
    inbox.pending_sync();
    inbox.update();
    check(text_of(view, 0) == "success", "a published list is success");
    check(text_of(view, 1) == "2 items", "the length of the list reads through the accessor");
    check(list.children().size() == 2 && text_of(list, 0) == "alpha" && text_of(list, 1) == "beta",
          "the list template realizes one item per published element");
    check(inbox.res_mail_data().size() == 2, "the typed accessor reads the published list");

    const std::vector<resdata::gen::Item> more{{3, "gamma"}};
    const std::uint64_t second = mail_double.begin_fetch();
    inbox.pending_sync();
    inbox.update();
    check(text_of(view, 0) == "refreshing" && list.children().size() == 2,
          "a refresh keeps the previous list on screen");
    check(mail_double.resolve_value(second, more), "the refresh completes");
    inbox.pending_sync();
    inbox.update();
    check(list.children().size() == 1 && text_of(list, 0) == "gamma",
          "the list template follows the new list");

    const resdata::gen::Item head{9, "head"};
    check(top_double.resolve_value(top_double.begin_fetch(), head), "the record completes");
    inbox.pending_sync();
    inbox.update();
    check(text_of(view, 2) == "head", "a field of a record-typed data reads through the accessor");

    const std::optional<resdata::gen::Item> maybe = resdata::gen::Item{7, "present"};
    check(maybe_double.resolve_value(maybe_double.begin_fetch(), maybe), "the optional completes");
    inbox.pending_sync();
    inbox.update();
    check(text_of(view, 4) == "present", "a present optional prints its field");

    // A view that publishes another type reads as absent, never as a wrong value.
    const std::vector<int> wrong{1, 2, 3};
    pend::FakeResource wrong_double;
    inbox.bind_res_mail(pend::ResourceView::of(wrong_double));
    check(wrong_double.resolve_value(wrong_double.begin_fetch(), wrong),
          "the wrong double resolves");
    inbox.pending_sync();
    inbox.update();
    check(inbox.res_mail_data().empty() && list.children().empty(),
          "a value of another type reads as absent");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen resource data tsx tests passed\n";
    return 0;
}
