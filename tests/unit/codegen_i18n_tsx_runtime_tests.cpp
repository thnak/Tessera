// SPDX-License-Identifier: MIT
//
// `t()` from TSX, end to end (issue #1046, docs/specs/store-i18n-shims-v1.md section 4).
// `Greeter.g.hpp` is generated at build time from a component that reads three messages through the
// `react-i18next` shim (codegen_i18n_tsx_emit); this test mounts it against a real
// `tessera::appfw::LocaleService` and checks what the design promises: the first render shows the
// current locale's formatted text (interpolation and an ICU plural), a language change repaints
// every message once at the next flush, asking for the same language again schedules nothing, a key
// the catalog lacks shows its visible key, and an unmounted component is no longer notified.

#include "Greeter.hpp"
#include "tessera/appfw/i18n_catalog.hpp"
#include "tessera/appfw/i18n_locale.hpp"
#include "tessera/appfw/i18n_service.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace tessera::appfw;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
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

constexpr SupportedLocale kLocales[] = {{"en", TextDirection::LeftToRight},
                                        {"de", TextDirection::LeftToRight}};

// "missing" is deliberately absent so the visible-key contract is exercised by a real catalog.
constexpr MessageEntry kMessages[] = {
    {"greeting", "en", {"Hello, {name}!"}},
    {"greeting", "de", {"Hallo, {name}!"}},
    {"items", "en", {"{count, plural, =0 {No items} one {# item} other {# items}}"}},
    {"items", "de", {"{count, plural, one {# Eintrag} other {# Eintraege}}"}},
    {"title", "en", {"Title"}},
    {"title", "de", {"Titel"}},
};

template<class T, class E> T must(std::expected<T, E> value) {
    if (!value.has_value()) {
        std::cerr << "fixture failed\n";
        std::exit(1);
    }
    return std::move(*value);
}

} // namespace

int main() {
    tessera::ui::UpdateScheduler scheduler;
    LocaleTableConfig table_config;
    table_config.locales = kLocales;
    table_config.fallback_locale = "en";
    table_config.default_locale = "en";
    LocaleTable table = must(LocaleTable::create(table_config));
    MessageCatalogConfig catalog_config;
    catalog_config.messages = kMessages;
    catalog_config.default_locale = "en";
    catalog_config.diagnostic_capacity = 8;
    MessageCatalog catalog = must(MessageCatalog::create(catalog_config, table));
    LocaleService locale(I18nServiceConfig{std::move(table), std::move(catalog), {"en"}},
                         scheduler);

    ServiceContext services;
    check(services.provide<LocaleService>(locale).has_value(), "the LocaleService is provided");
    check(services.freeze().has_value(), "the registry freezes");

    demo::Greeter greeter;
    tessera::ui::Node root(900);
    greeter.build(root);
    greeter.attach_scheduler(scheduler);
    greeter.mount(services);
    greeter.update(); // the host's first render after mount
    const tessera::ui::Node& view = *root.children().front();
    check(text_of(view, 0) == "Hello, Ada!", "an argument is interpolated: " + text_of(view, 0));
    check(text_of(view, 1) == "3 items", "an ICU plural falls to other: " + text_of(view, 1));
    check(text_of(view, 2) == "Title", "a plain key reads the catalog: " + text_of(view, 2));
    check(locale.epoch_changed().observer_count() == 1, "mount subscribed once to the epoch");

    // A language change: one notification, every message repainted.
    (void)scheduler.flush();
    check(locale.change_language("de"), "the language changed");
    (void)scheduler.flush();
    check(text_of(view, 0) == "Hallo, Ada!", "the greeting repainted: " + text_of(view, 0));
    check(text_of(view, 1) == "3 Eintraege", "the plural repainted: " + text_of(view, 1));
    check(text_of(view, 2) == "Titel", "the plain key repainted: " + text_of(view, 2));

    // The same language again is a no-op: no epoch, no wake.
    check(!locale.change_language("de"), "the same language reports no change");
    const auto idle = scheduler.flush();
    check(idle.updated == 0 && !scheduler.pending(), "an unchanged locale runs no update");

    // The generated handler is the shim's service call: change_language through the cached slot.
    locale.change_language("en");
    (void)scheduler.flush();
    check(text_of(view, 0) == "Hello, Ada!", "switching back repaints: " + text_of(view, 0));

    // A key the catalog lacks shows its visible key, never empty text.
    check(LocaleService::message(&locale, "missing", {}) == "missing",
          "a missing key reads as the visible key");
    check(LocaleService::message(nullptr, "title", {}) == "title",
          "a read before attach reads as the visible key");

    greeter.unmount();
    check(locale.epoch_changed().observer_count() == 0, "unmount unsubscribed from the epoch");
    locale.change_language("de");
    (void)scheduler.flush();
    check(text_of(view, 2) == "Title", "an unmounted component is not updated");

    greeter.detach_scheduler(scheduler);
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "codegen i18n tsx runtime tests passed\n";
    return 0;
}
