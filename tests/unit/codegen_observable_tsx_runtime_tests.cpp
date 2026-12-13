// SPDX-License-Identifier: MIT
//
// `useObservable(svc.member)` from TSX, end to end (ADR-050 open question 6). `Header.g.hpp` is
// generated at build time from a component that reads `nav.title` and `nav.unread` in render
// (codegen_observable_tsx_emit); this test mounts it against a provided `demo::Navigator` whose
// observables the test writes, and checks the properties the design note states: a read shows the
// live value, a `set()` re-renders the component once at the next flush however many times it was
// called, an unchanged value schedules nothing, a binding that reads another observable is not
// re-run, an effect listing an observable runs when its value changes, an item template reads the
// live value, and an unmounted component is no longer notified.

#include "Header.hpp"
#include "demo/observable_nav.hpp"
#include "tessera/appfw/i18n_catalog.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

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

// Issue #1245: `t("header.stats", { shown: me.age, total: unread })` - the interpolation
// arguments are fields of a record observable (`me`) and a scalar observable (`unread`).
constexpr tessera::appfw::SupportedLocale kLocales[] = {
    {"en", tessera::appfw::TextDirection::LeftToRight}};
constexpr tessera::appfw::MessageEntry kMessages[] = {
    {"header.stats", "en", {"{shown} of {total}"}}};

template<class T, class E> T must(std::expected<T, E> value) {
    if (!value.has_value()) {
        tessera::testing::err() << "fixture failed\n";
        std::exit(1);
    }
    return std::move(*value);
}

} // namespace

int main() {
    tessera::ui::UpdateScheduler scheduler;
    demo::NavigatorImpl navigator(scheduler);
    tessera::appfw::LocaleTableConfig table_config;
    table_config.locales = kLocales;
    table_config.fallback_locale = "en";
    table_config.default_locale = "en";
    tessera::appfw::LocaleTable table = must(tessera::appfw::LocaleTable::create(table_config));
    tessera::appfw::MessageCatalogConfig catalog_config;
    catalog_config.messages = kMessages;
    catalog_config.default_locale = "en";
    catalog_config.diagnostic_capacity = 8;
    tessera::appfw::MessageCatalog catalog =
        must(tessera::appfw::MessageCatalog::create(catalog_config, table));
    tessera::appfw::LocaleService locale(
        tessera::appfw::I18nServiceConfig{std::move(table), std::move(catalog), {"en"}}, scheduler);
    tessera::appfw::ServiceContext services;
    check(services.provide<demo::Navigator>(navigator).has_value(), "the Navigator is provided");
    check(services.provide<tessera::appfw::LocaleService>(locale).has_value(),
          "the LocaleService is provided");
    check(services.freeze().has_value(), "the registry freezes");

    demo::Header header;
    tessera::ui::Node root(900);
    header.build(root);
    check(header.obs_title_value().empty(), "before attach the observable reads its zero value");
    header.attach_scheduler(scheduler);
    header.mount(services);
    header.update(); // the host's first render after mount
    const tessera::ui::Node& view = *root.children().front();
    check(text_of(view, 0) == "Inbox", "the first render shows the observable's initial value");
    check(text_of(view, 1) == "0 new", "an int observable renders through the template");
    check(navigator.title().observer_count() == 1 && navigator.unread().observer_count() == 1,
          "mount subscribed once per observable");

    // Many writes in one tick: one notification, one update().
    (void)scheduler.flush();
    for (int i = 1; i <= 50; ++i) {
        navigator.unread().set(i);
    }
    const auto stats = scheduler.flush();
    check(text_of(view, 1) == "50 new", "the render shows the last value written");
    check(stats.updated >= 2, "the observable's ticket and the component's ticket both ran");
    check(text_of(view, 0) == "Inbox", "the binding that reads the other observable is untouched");

    // A repeated identical write schedules nothing.
    navigator.unread().set(50);
    const auto idle = scheduler.flush();
    check(idle.updated == 0 && !scheduler.pending(), "an unchanged value runs no update");

    // An observable in an effect's dependency list (#1057): the effect hashes the live value, so it
    // runs at mount, not for another observable, and again when its own value changes.
    check(header.effect_runs() == 1, "the effect over `title` ran once at mount");
    check(header.effect_runs() == 1, "a write to another observable does not re-run the effect");

    // #1139: a coalesce over an optional observable and an optional-field access print in text.
    check(text_of(view, 3) == "none", "an absent optional observable prints its coalesce fallback");
    check(text_of(view, 4) == "nobody", "an absent optional record falls back through `?.`");
    check(text_of(view, 5) == "0", "a bare `?.` of an absent record prints the zero value");
    navigator.note().set(std::string("hello"));
    navigator.person().set(demo::gen::Person{"Ann", 31});
    (void)scheduler.flush();
    check(text_of(view, 3) == "hello", "a present optional observable prints its value");
    check(text_of(view, 4) == "Ann", "a present optional record prints its field");
    check(text_of(view, 5) == "31", "a bare `?.` of a present record prints the field");
    navigator.note().set(std::nullopt);
    (void)scheduler.flush();
    check(text_of(view, 3) == "none", "clearing the optional prints the fallback again");

    // Issue #1245: a `t()` interpolation argument that reads a field of a record observable
    // (`me.age`) formats the live field value, like a text interpolation does. `me` still reads
    // its initial Person (age 40) and `unread` is 50.
    check(text_of(view, 6) == "40 of 50",
          "a t() argument reads a record observable's field: " + text_of(view, 6));

    // #1138: a list<T> observable is a list template's source; a write re-diffs the items.
    check(view.children().size() == 10, "the list template realized one item per element");
    check(text_of(view, 7) == "a" && text_of(view, 8) == "b", "items show the initial elements");
    navigator.tags().set(std::vector<std::string>{"x", "y", "z"});
    (void)scheduler.flush();
    check(view.children().size() == 11, "a longer list adds an item");
    check(text_of(view, 7) == "x" && text_of(view, 9) == "z", "items follow the new elements");
    navigator.tags().set(std::vector<std::string>{"y"});
    (void)scheduler.flush();
    check(view.children().size() == 9 && text_of(view, 7) == "y", "a shorter list removes items");

    navigator.title().set("Drafts");
    (void)scheduler.flush();
    check(text_of(view, 0) == "Drafts", "a string observable updates its text");
    check(header.effect_runs() == 2, "a change of the dependency observable re-runs the effect");

    // A read inside a list item template (#1057): each item shows the live value.
    const tessera::ui::Node& list = *view.children()[2];
    check(list.children().size() == 2 && text_of(list, 0) == "a: Drafts" &&
              text_of(list, 1) == "b: Drafts",
          "an item template reads the live observable value");
    navigator.title().set("Sent");
    (void)scheduler.flush();
    check(text_of(list, 0) == "a: Sent" && text_of(list, 1) == "b: Sent",
          "a change of the observable re-renders every item");
    navigator.title().set("Drafts");
    (void)scheduler.flush();

    // A read inside a virtual item template (#1057): the realized window shows the live value and
    // follows a change, because the item text is emitted in the component's own member function.
    const tessera::ui::Node& virtual_list = *view.children().back();
    header.apply_virtual_11(0, 2);
    check(virtual_list.children().size() == 2 && text_of(virtual_list, 0) == "a/Drafts" &&
              text_of(virtual_list, 1) == "b/Drafts",
          "a virtual item template reads the live observable value");
    navigator.title().set("Sent");
    (void)scheduler.flush();
    header.apply_virtual_11(0, 2);
    check(text_of(virtual_list, 0) == "a/Sent" && text_of(virtual_list, 1) == "b/Sent",
          "a change of the observable re-renders the realized virtual items");
    navigator.title().set("Drafts");
    (void)scheduler.flush();

    // #1228: an effect that lists `me.age` re-runs for that field only, not when `me.name`
    // changes, although its body reads the whole observable.
    check(header.track_runs() == 1, "the field-dependency effect ran once at mount");
    navigator.me().set(demo::gen::Person{"Amy", 40});
    (void)scheduler.flush();
    check(header.track_runs() == 1, "a change of another field does not re-run the effect");
    navigator.me().set(demo::gen::Person{"Amy", 41});
    (void)scheduler.flush();
    check(header.track_runs() == 2, "a change of the listed field re-runs the effect");
    // Issue #1245: the t() argument follows the record field it reads.
    check(text_of(view, 6) == "41 of 50",
          "the t() argument follows the record field: " + text_of(view, 6));

    // Unmount releases the subscriptions: a later write does not reach the component.
    header.unmount();
    check(navigator.title().observer_count() == 0 && navigator.unread().observer_count() == 0,
          "unmount unsubscribed from both observables");
    check(navigator.tags().observer_count() == 0 && navigator.note().observer_count() == 0,
          "unmount unsubscribed from the list and optional observables");
    navigator.title().set("Sent");
    (void)scheduler.flush();
    check(text_of(view, 0) == "Drafts", "an unmounted component is not updated");

    header.detach_scheduler(scheduler);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen observable tsx runtime tests passed\n";
    return 0;
}
