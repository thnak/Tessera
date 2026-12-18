// SPDX-License-Identifier: MIT

#include "app_root.hpp"

#include "notes_locales.hpp"

#include <fstream>
#include <iterator>
#include <span>
#include <utility>

namespace notes {
namespace {

using namespace tessera::appfw;

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

RouteDef page(std::string id, std::string path) {
    return RouteDef{std::move(id),      std::move(path), {},
                    Presentation::Page, false,           DuplicatePolicy::Ignore};
}

} // namespace

std::expected<std::unique_ptr<AppRoot>, std::string>
AppRoot::create(tessera::ui::UpdateScheduler& scheduler, const AppRootConfig& config) {
    std::unique_ptr<AppRoot> root(new AppRoot());

    // The route table: one row per pattern a `<Route path>` of ui/App.tsx names.
    // The notebook routes carry typed params (id 0 is "All notes"); the nested pattern is the
    // layout's pattern plus `/note/:nid` (the router shim's rule: a table row per full pattern).
    RouteTableConfig routes;
    routes.routes.push_back(page("home", "/"));
    RouteDef notebook = page("notebook", "/notebook/:id");
    notebook.params = {ParamSpec{"id", ParamType::Int, {}}};
    routes.routes.push_back(std::move(notebook));
    RouteDef note = page("note", "/notebook/:id/note/:nid");
    note.params = {ParamSpec{"id", ParamType::Int, {}}, ParamSpec{"nid", ParamType::Int, {}}};
    routes.routes.push_back(std::move(note));
    routes.routes.push_back(page("trash", "/trash"));
    routes.routes.push_back(page("search", "/search"));
    routes.routes.push_back(page("settings", "/settings"));
    routes.routes.push_back(page("not_found", "/not-found"));
    routes.not_found_route = "not_found";
    routes.initial_route = "home";
    routes.max_path_segments = 32;
    routes.max_params = 16;
    auto table = RouteTable::create(std::move(routes));
    if (!table) {
        return std::unexpected("the route table is invalid");
    }
    root->table_ = std::make_unique<RouteTable>(std::move(*table));
    root->controller_ = std::make_unique<NavController>(*root->table_, scheduler);
    root->nav_router_ = std::make_unique<NavRouterService>(*root->controller_, scheduler);
    root->router_ = std::make_unique<CommittingRouter>(*root->controller_, *root->nav_router_);

    // Locales: the generated table from tessera.json `i18n.locales` (#1234) instead of a hand-kept
    // array, one catalog file per tag. `notes::gen::kSupportedLocales` is written by
    // tessera_codegen into the generated `notes_locales.hpp` on ${GENERATED_DIR}.
    const std::span<const SupportedLocale> locale_span(notes::gen::kSupportedLocales);
    for (const SupportedLocale& locale : locale_span) {
        const std::string path = config.locales_dir + "/" + std::string(locale.tag) + ".json";
        const std::string text = read_file(path);
        if (text.empty()) {
            return std::unexpected("cannot read the catalog " + path);
        }
        if (auto added = root->catalog_.add_json(locale.tag, text); !added) {
            return std::unexpected(path + ": " + added.error().message + " (offset " +
                                   std::to_string(added.error().offset) + ")");
        }
    }
    LocaleTableConfig table_config;
    table_config.locales = locale_span;
    table_config.fallback_locale = notes::gen::kFallbackLocale;
    table_config.default_locale = notes::gen::kDefaultLocale;
    auto locales = LocaleTable::create(table_config);
    if (!locales) {
        return std::unexpected("the locale table is invalid");
    }
    MessageCatalogConfig catalog_config;
    catalog_config.messages = root->catalog_.entries();
    catalog_config.default_locale = notes::gen::kDefaultLocale;
    auto catalog = MessageCatalog::create(catalog_config, *locales);
    if (!catalog) {
        return std::unexpected("the message catalog is invalid: " + catalog.error().subject);
    }
    root->locale_ = std::make_unique<LocaleService>(
        I18nServiceConfig{
            std::move(*locales), std::move(*catalog), {std::string(notes::gen::kFallbackLocale)}},
        scheduler);

    root->ui_ = std::make_unique<tessera::store::NotesUiStore>(scheduler);
    root->notes_ = std::make_unique<NotesService>(
        scheduler, *root->router_, config.now ? config.now : [] { return std::string(); });

    const bool provided =
        root->services_.provide<RouterService>(*root->router_).has_value() &&
        root->services_.provide<LocaleService>(*root->locale_).has_value() &&
        root->services_.provide<NotesService>(*root->notes_).has_value() &&
        root->services_.provide<tessera::store::NotesUiStore>(*root->ui_).has_value() &&
        root->services_.provide<tessera::appfw::OverlayService>(root->overlay_service_)
            .has_value() &&
        root->services_.freeze().has_value();
    if (!provided) {
        return std::unexpected("the service registry rejected a service");
    }
    return root;
}

} // namespace notes
