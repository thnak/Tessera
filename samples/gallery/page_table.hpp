// SPDX-License-Identifier: MIT
//
// The gallery's page table (issue #528, ADR-047 item 10).
//
// **Why a table and not an `if` chain.** A page used to be three places: a name in the `--page`
// validity check, an `if` branch that built it in `main.cpp`, and a `TESSERA_GALLERY_*_CSS`
// definition in `samples/gallery/CMakeLists.txt`. Every new page edited two shared files, so two
// people could not add two pages at once - which is exactly what the library component phases need
// to do. Adding a page now touches this file (one line) plus the page's own `.tsx`/`.css`.
//
// The same list answers `--page` validity and the build, so the help text, the diagnostic and the
// dispatch cannot disagree about which names exist.
#pragma once

#include "ChartMapsPage.hpp"
#include "ChartOptionsPage.hpp"
#include "ChartsPage.hpp"
#include "ChoicesPage.hpp"
#include "ContentPage.hpp"
#include "ControlsPage.hpp"
#include "DashPage.hpp"
#include "DataGridPage.hpp"
#include "DataViewsPage.hpp"
#include "DialogPage.hpp"
#include "DisplayPage.hpp"
#include "FeedbackPage.hpp"
#include "FieldsPage.hpp"
#include "FilesPage.hpp"
#include "FormPage.hpp"
#include "FormTagsPage.hpp"
#include "FoundationsPage.hpp"
#include "Gallery.hpp"
#include "HotkeysPage.hpp"
#include "IconsPage.hpp"
#include "InputsPage.hpp"
#include "InstrumentPage.hpp"
#include "LayoutPage.hpp"
#include "ListsPage.hpp"
#include "MarkdownPage.hpp"
#include "MarksPage.hpp"
#include "MaterialPage.hpp"
#include "NavigationPage.hpp"
#include "OverlaysPage.hpp"
#include "PickersPage.hpp"
#include "SafeAreaPage.hpp"
#include "SettingsPage.hpp"
#include "ShellPage.hpp"
#include "SortablePage.hpp"
#include "SwatchPage.hpp"
#include "TablesPage.hpp"
#include "TagsPage.hpp"
#include "WaveAPage.hpp"
#include "WaveCPage.hpp"
#include "WaveDPage.hpp"
#include "WaveEPage.hpp"
#include "WidgetsPage.hpp"
#include "tessera/appfw/overlay_service.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>
#include <type_traits>

namespace gallery {

// Every gallery page uses this root id, so the parity tooling, the goldens and this table agree on
// one number.
constexpr tessera::ui::NodeId kRootId = 900;

// Whether a page has overlay components (Dialog, Popover, Menu, ...): their generated bases resolve
// `appfw::OverlayService` at mount, so the page mounts only once the window's OverlayHost exists
// (`Scene::mount_overlays`). Every other page mounts in the scene's constructor as before.
template<typename Page>
inline constexpr bool kNeedsOverlays =
    std::is_same_v<Page, WaveCPage> || std::is_same_v<Page, WaveDPage> ||
    std::is_same_v<Page, DialogPage> || std::is_same_v<Page, ContentPage> ||
    std::is_same_v<Page, FieldsPage> || std::is_same_v<Page, NavigationPage> ||
    std::is_same_v<Page, OverlaysPage> || std::is_same_v<Page, FormTagsPage> ||
    std::is_same_v<Page, ChoicesPage> || std::is_same_v<Page, SettingsPage> ||
    std::is_same_v<Page, ShellPage>;

// One generated page in a scene root. `Page` is `gallery::Gallery`, `gallery::SafeAreaPage`, and so
// on. It exists so `run_capture` and `run_window` stay templates over "a page in a root" rather
// than knowing every page type.
template<typename Page> struct Scene {
    Scene() {
        page.build(root);
        if constexpr (!kNeedsOverlays<Page>) {
            page.mount();
        }
        page.attach_scheduler(scheduler);
    }

    ~Scene() {
        unmount_overlays();
    }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    // Mounts an overlay page over the window's host (`AppHost::overlays()`): provides the host as
    // the OverlayService, resolves it into the page's components, then renders once because the
    // first render ran in build() before any service existed. No-op for a page without overlays.
    // `window` is the window's own services: a page that ticks (`useNow`) then runs on the window's
    // timers. Without one (a capture, the web build, a test) its clock stands still.
    // The host must stay alive until `unmount_overlays()`, which a binding needs to close its
    // entry, so a driver calls it (or holds the `OverlayMount`) before the window dies.
    void mount_overlays(tessera::ui::OverlayHost& host,
                        const tessera::appfw::ServiceContext* window = nullptr) {
        if constexpr (kNeedsOverlays<Page>) {
            if (overlays_mounted_) {
                return;
            }
            overlay_service_.emplace(host);
            services_.emplace(std::size_t{2}, window);
            (void)services_->provide<tessera::appfw::OverlayService>(*overlay_service_);
            if (services_->find<tessera::appfw::TimerHost>() == nullptr) {
                (void)services_->provide<tessera::appfw::TimerHost>(still_timers_);
            }
            (void)services_->freeze();
            page.mount(*services_);
            page.update();
            overlays_mounted_ = true;
        } else {
            (void)host;
            (void)window;
        }
    }

    void unmount_overlays() {
        if constexpr (kNeedsOverlays<Page>) {
            if (overlays_mounted_) {
                page.unmount();
                overlays_mounted_ = false;
            }
        }
    }

    tessera::ui::Node root{kRootId};
    Page page;
    tessera::ui::UpdateScheduler scheduler;

private:
    tessera::runtime::ManualClock still_clock_;
    tessera::runtime::TimerQueue timer_queue_{8};
    tessera::appfw::TimerHost still_timers_{still_clock_, timer_queue_};
    std::optional<tessera::appfw::ServiceContext> services_;
    std::optional<tessera::appfw::HostOverlayService> overlay_service_;
    bool overlays_mounted_ = false;
};

// Scope guard for a driver: mounts an overlay page on `host` and unmounts it when the scope ends,
// declared after the window so it dies before the host its entries close on.
template<typename Page> class OverlayMount {
public:
    OverlayMount(Scene<Page>& scene, tessera::ui::OverlayHost& host,
                 const tessera::appfw::ServiceContext& window)
        : scene_(scene) {
        scene_.mount_overlays(host, &window);
    }
    ~OverlayMount() {
        scene_.unmount_overlays();
    }
    OverlayMount(const OverlayMount&) = delete;
    OverlayMount& operator=(const OverlayMount&) = delete;

private:
    Scene<Page>& scene_;
};

// The page names `--page` accepts, in the order the usage text lists them: `buttons` first because
// it is the default.
//
// **Why this is a separate array from the dispatch.** The usage text and the validity check need
// the names without a `Runner` to instantiate them with, so the names live here and the dispatch
// below is instantiated at the call site. `gallery_page_table_tests` walks both and fails if a name
// here has no branch there, or the reverse - which is the drift a second list would otherwise
// invite.
inline constexpr std::array<std::string_view, 42> kPageNames{
    "buttons",    "safe-area",     "form",        "dash",      "swatch",   "icons",
    "lists",      "controls",      "tables",      "tags",      "dialog",   "settings",
    "display",    "charts",        "foundations", "widgets",   "inputs",   "hotkeys",
    "wavea",      "chart-options", "wavec",       "waved",     "wavee",    "datagrid",
    "instrument", "chart-maps",    "content",     "layout",    "fields",   "navigation",
    "overlays",   "marks",         "markdown",    "form-tags", "material", "choices",
    "data-views", "pickers",       "sortable",    "shell",     "feedback", "files"};

// Whether `name` is a page. `--page`'s validation is this and nothing else, so an unknown page and
// a known one are answered by the same list.
[[nodiscard]] constexpr bool is_page(std::string_view name) noexcept {
    for (const std::string_view candidate : kPageNames) {
        if (candidate == name) {
            return true;
        }
    }
    return false;
}

// Whether `name`'s stylesheet is a CSS module (issue #463), which `--emit-module-css` needs: only
// the form page has one, and emitting it from any other page would write that page's classes under
// the form's names. False for a name that is not a page.
[[nodiscard]] constexpr bool page_has_module_css(std::string_view name) noexcept {
    return name == "form";
}

// Calls `visit(std::type_identity<Page>{})` for the page named `name` and returns true; false for a
// name that is not a page. This is the one place a name is mapped to a page type, so `run_page` and
// `make_scene` (and anything added later) cannot disagree about which names exist.
template<typename Visitor> [[nodiscard]] bool visit_page(std::string_view name, Visitor&& visit) {
    if (name == "buttons") {
        visit(std::type_identity<Gallery>{});
    } else if (name == "safe-area") {
        visit(std::type_identity<SafeAreaPage>{});
    } else if (name == "form") {
        visit(std::type_identity<FormPage>{});
    } else if (name == "dash") {
        visit(std::type_identity<DashPage>{});
    } else if (name == "material") {
        visit(std::type_identity<MaterialPage>{});
    } else if (name == "swatch") {
        visit(std::type_identity<SwatchPage>{});
    } else if (name == "icons") {
        visit(std::type_identity<IconsPage>{});
    } else if (name == "lists") {
        visit(std::type_identity<ListsPage>{});
    } else if (name == "controls") {
        visit(std::type_identity<ControlsPage>{});
    } else if (name == "instrument") {
        visit(std::type_identity<InstrumentPage>{});
    } else if (name == "tables") {
        visit(std::type_identity<TablesPage>{});
    } else if (name == "tags") {
        visit(std::type_identity<TagsPage>{});
    } else if (name == "dialog") {
        visit(std::type_identity<DialogPage>{});
    } else if (name == "settings") {
        visit(std::type_identity<SettingsPage>{});
    } else if (name == "wavea") {
        visit(std::type_identity<WaveAPage>{});
    } else if (name == "wavec") {
        visit(std::type_identity<WaveCPage>{});
    } else if (name == "waved") {
        visit(std::type_identity<WaveDPage>{});
    } else if (name == "wavee") {
        visit(std::type_identity<WaveEPage>{});
    } else if (name == "display") {
        visit(std::type_identity<DisplayPage>{});
    } else if (name == "charts") {
        visit(std::type_identity<ChartsPage>{});
    } else if (name == "foundations") {
        visit(std::type_identity<FoundationsPage>{});
    } else if (name == "widgets") {
        visit(std::type_identity<WidgetsPage>{});
    } else if (name == "inputs") {
        visit(std::type_identity<InputsPage>{});
    } else if (name == "hotkeys") {
        visit(std::type_identity<HotkeysPage>{});
    } else if (name == "datagrid") {
        visit(std::type_identity<DataGridPage>{});
    } else if (name == "chart-options") {
        visit(std::type_identity<ChartOptionsPage>{});
    } else if (name == "chart-maps") {
        visit(std::type_identity<ChartMapsPage>{});
    } else if (name == "markdown") {
        visit(std::type_identity<MarkdownPage>{});
    } else if (name == "content") {
        visit(std::type_identity<ContentPage>{});
    } else if (name == "layout") {
        visit(std::type_identity<LayoutPage>{});
    } else if (name == "fields") {
        visit(std::type_identity<FieldsPage>{});
    } else if (name == "navigation") {
        visit(std::type_identity<NavigationPage>{});
    } else if (name == "overlays") {
        visit(std::type_identity<OverlaysPage>{});
    } else if (name == "form-tags") {
        visit(std::type_identity<FormTagsPage>{});
    } else if (name == "pickers") {
        visit(std::type_identity<PickersPage>{});
    } else if (name == "choices") {
        visit(std::type_identity<ChoicesPage>{});
    } else if (name == "data-views") {
        visit(std::type_identity<DataViewsPage>{});
    } else if (name == "files") {
        visit(std::type_identity<FilesPage>{});
    } else if (name == "sortable") {
        visit(std::type_identity<SortablePage>{});
    } else if (name == "shell") {
        visit(std::type_identity<ShellPage>{});
    } else if (name == "feedback") {
        visit(std::type_identity<FeedbackPage>{});
    } else if (name == "marks") {
        visit(std::type_identity<MarksPage>{});
    } else {
        return false;
    }
    return true;
}

// Runs the named page through `runner`. `Runner` must be callable as `runner(Scene<Page>&)`: it is
// the capture-or-window lambda in `main.cpp`, which captures the parsed arguments by reference, so
// it is a template parameter rather than a `std::function`. The scene lives only for the call.
//
// A name that is not a page returns `std::nullopt`; the caller reports the diagnostic before it
// gets here, so this only has to not guess.
template<typename Runner>
[[nodiscard]] std::optional<int> run_page(std::string_view name, const Runner& runner) {
    std::optional<int> result;
    const bool known = visit_page(name, [&](auto page) {
        Scene<typename decltype(page)::type> scene;
        result = runner(scene);
    });
    return known ? result : std::nullopt;
}

// A scene that outlives the call, for a driver that does not own the loop (the web build: the
// browser calls back into the app long after `main` returned, issue #1023).
class AnyScene {
public:
    virtual ~AnyScene() = default;
    [[nodiscard]] virtual tessera::ui::Node& root() = 0;
    [[nodiscard]] virtual tessera::ui::UpdateScheduler& scheduler() = 0;
    // See `Scene::mount_overlays`: the window's host, once it exists; unmounted before it dies.
    virtual void mount_overlays(tessera::ui::OverlayHost& host) = 0;
    virtual void unmount_overlays() = 0;
};

template<typename Page> class PageScene final : public AnyScene {
public:
    [[nodiscard]] tessera::ui::Node& root() override {
        return scene_.root;
    }
    [[nodiscard]] tessera::ui::UpdateScheduler& scheduler() override {
        return scene_.scheduler;
    }
    void mount_overlays(tessera::ui::OverlayHost& host) override {
        scene_.mount_overlays(host);
    }
    void unmount_overlays() override {
        scene_.unmount_overlays();
    }

private:
    Scene<Page> scene_;
};

// The named page in a heap scene, or null for a name that is not a page.
[[nodiscard]] inline std::unique_ptr<AnyScene> make_scene(std::string_view name) {
    std::unique_ptr<AnyScene> scene;
    (void)visit_page(name, [&](auto page) {
        scene = std::make_unique<PageScene<typename decltype(page)::type>>();
    });
    return scene;
}

} // namespace gallery
